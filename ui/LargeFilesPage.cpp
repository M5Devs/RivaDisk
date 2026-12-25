// RivaDisk - GPLv3 - see LICENSE

#include "ui/LargeFilesPage.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

#include "core/FileCategories.hpp"
#include "core/Formatting.hpp"
#include "core/ISystemUtils.hpp"
#include "core/LargeFiles.hpp"
#include "ui/FileColors.hpp"
#include "ui/PathConversions.hpp"
#include "ui/ScanStore.hpp"

namespace rivadisk::ui {
namespace {

QFrame* makeCard() {
    auto* card = new QFrame();
    card->setObjectName(QStringLiteral("card"));
    return card;
}

class ByteCountItem final : public QTableWidgetItem {
public:
    ByteCountItem(const QString& text, quint64 value) : QTableWidgetItem(text) {
        setData(Qt::UserRole, value);
    }
    bool operator<(const QTableWidgetItem& other) const override {
        return data(Qt::UserRole).toULongLong() < other.data(Qt::UserRole).toULongLong();
    }
};

class TimestampItem final : public QTableWidgetItem {
public:
    TimestampItem(const QString& text, qint64 value) : QTableWidgetItem(text) {
        setData(Qt::UserRole, value);
    }
    bool operator<(const QTableWidgetItem& other) const override {
        return data(Qt::UserRole).toLongLong() < other.data(Qt::UserRole).toLongLong();
    }
};

QString formatTimestamp(std::int64_t unixNs) {
    if (unixNs <= 0) {
        return QStringLiteral("-");
    }
    return QDateTime::fromMSecsSinceEpoch(unixNs / 1000000)
        .toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

}  // namespace

LargeFilesPage::LargeFilesPage(ISystemUtils* systemUtils, ScanStore* store, QWidget* parent)
    : QWidget(parent), m_systemUtils(systemUtils), m_store(store) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 20);
    layout->setSpacing(12);

    auto* heading = new QLabel(tr("Large Files"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);

    auto* subtitle = new QLabel(
        tr("The biggest files from the latest scan, ranked by logical size. Filter, sort and "
           "open them in your file manager."));
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    subtitle->setWordWrap(true);
    layout->addWidget(subtitle);

    auto* filterCard = makeCard();
    auto* filterLayout = new QHBoxLayout(filterCard);
    filterLayout->setContentsMargins(14, 10, 14, 10);
    filterLayout->setSpacing(8);
    m_search = new QLineEdit();
    m_search->setPlaceholderText(tr("Filter by name or path…"));
    m_search->setClearButtonEnabled(true);
    filterLayout->addWidget(m_search, 1);

    m_category = new QComboBox();
    m_category->addItem(tr("All categories"), static_cast<uint>(kAllFileCategories));
    for (const FileCategory category :
         {FileCategory::Archive, FileCategory::Video, FileCategory::DiskImage,
          FileCategory::AiModel, FileCategory::Executable, FileCategory::Other}) {
        m_category->addItem(QString::fromUtf8(fileCategoryName(category).data(),
                                              static_cast<int>(fileCategoryName(category).size())),
                            static_cast<uint>(fileCategoryMask(category)));
    }
    filterLayout->addWidget(m_category);

    m_minSize = new QComboBox();
    m_minSize->addItem(tr("Any size"), static_cast<qulonglong>(0));
    m_minSize->addItem(tr("≥ 1 MiB"), static_cast<qulonglong>(1ULL << 20));
    m_minSize->addItem(tr("≥ 10 MiB"), static_cast<qulonglong>(10ULL << 20));
    m_minSize->addItem(tr("≥ 100 MiB"), static_cast<qulonglong>(100ULL << 20));
    m_minSize->addItem(tr("≥ 1 GiB"), static_cast<qulonglong>(1ULL << 30));
    m_minSize->setCurrentIndex(1);
    filterLayout->addWidget(m_minSize);

    m_scanNow = new QPushButton(tr("Scan now"));
    m_scanNow->setObjectName(QStringLiteral("ghostButton"));
    filterLayout->addWidget(m_scanNow);
    m_explain = new QPushButton(tr("Explain with AI"));
    m_explain->setObjectName(QStringLiteral("ghostButton"));
    m_explain->setEnabled(false);
    filterLayout->addWidget(m_explain);
    layout->addWidget(filterCard);

    m_status = new QLabel(tr("No scan yet. Run Space Analysis, or scan now."));
    m_status->setObjectName(QStringLiteral("muted"));
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    auto* tableCard = makeCard();
    auto* tableLayout = new QVBoxLayout(tableCard);
    tableLayout->setContentsMargins(12, 12, 12, 12);
    m_table = new QTableWidget(0, 5);
    m_table->setHorizontalHeaderLabels(
        {tr("Name"), tr("Category"), tr("Size"), tr("Modified"), tr("Path")});
    m_table->setAlternatingRowColors(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(false);
    m_table->setSortingEnabled(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_table->horizontalHeader()->resizeSection(1, 110);
    m_table->horizontalHeader()->resizeSection(2, 92);
    m_table->horizontalHeader()->resizeSection(3, 148);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    tableLayout->addWidget(m_table, 1);
    layout->addWidget(tableCard, 1);

    if (m_store != nullptr) {
        connect(m_store, &ScanStore::resultChanged, this, &LargeFilesPage::rebuild);
    }
    connect(m_search, &QLineEdit::textChanged, this, &LargeFilesPage::rebuild);
    connect(m_category, &QComboBox::currentIndexChanged, this, &LargeFilesPage::rebuild);
    connect(m_minSize, &QComboBox::currentIndexChanged, this, &LargeFilesPage::rebuild);
    connect(m_scanNow, &QPushButton::clicked, this, &LargeFilesPage::scanRequested);
    connect(m_table, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { openSelected(); });
    connect(m_table, &QTableWidget::customContextMenuRequested, this,
            &LargeFilesPage::showContextMenu);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        if (m_explain != nullptr) m_explain->setEnabled(m_table->currentRow() >= 0);
    });
    connect(m_explain, &QPushButton::clicked, this, &LargeFilesPage::explainSelected);

    rebuild();
}

void LargeFilesPage::rebuild() {
    if (!m_store) {
        return;
    }
    const auto& result = m_store->result();
    if (!result) {
        m_table->setRowCount(0);
        if (m_explain != nullptr) m_explain->setEnabled(false);
        m_status->setText(tr("No scan yet. Run Space Analysis, or scan now."));
        return;
    }
    if (!result->error.empty()) {
        m_table->setRowCount(0);
        if (m_explain != nullptr) m_explain->setEnabled(false);
        m_status->setText(tr("Latest scan failed: %1 — %2")
                              .arg(QString::fromStdString(result->error.code),
                                   QString::fromStdString(result->error.message)));
        return;
    }

    LargeFileOptions options;
    options.maxResults = 1000;
    options.minSize = m_minSize->currentData().toULongLong();
    options.categories = m_category->currentData().toUInt();
    const std::vector<LargeFileEntry> files = findLargestFiles(result->tree, options);

    const QString needle = m_search->text().trimmed().toCaseFolded();
    ByteCount displayedTotal = 0;
    m_table->setSortingEnabled(false);
    m_table->setRowCount(0);
    for (const LargeFileEntry& entry : files) {
        const QString path = fromPath(entry.path);
        const QString name = QString::fromStdString(entry.name);
        if (!needle.isEmpty() && !name.toCaseFolded().contains(needle) &&
            !path.toCaseFolded().contains(needle)) {
            continue;
        }
        displayedTotal += entry.size;
        const int row = m_table->rowCount();
        m_table->insertRow(row);

        auto* nameItem = new QTableWidgetItem(name);
        nameItem->setToolTip(path);
        nameItem->setData(Qt::UserRole, path);
        m_table->setItem(row, 0, nameItem);

        auto* categoryItem = new QTableWidgetItem(
            QString::fromUtf8(fileCategoryName(entry.category).data(),
                              static_cast<int>(fileCategoryName(entry.category).size())));
        categoryItem->setForeground(categoryColor(entry.category));
        m_table->setItem(row, 1, categoryItem);

        auto* sizeItem = new ByteCountItem(QString::fromStdString(formatByteCount(entry.size)),
                                           static_cast<quint64>(entry.size));
        sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_table->setItem(row, 2, sizeItem);

        auto* modifiedItem =
            new TimestampItem(formatTimestamp(entry.modifiedAtUnixNs),
                              static_cast<qint64>(entry.modifiedAtUnixNs));
        m_table->setItem(row, 3, modifiedItem);

        auto* pathItem = new QTableWidgetItem(path);
        pathItem->setToolTip(path);
        m_table->setItem(row, 4, pathItem);
    }
    m_table->setSortingEnabled(true);
    m_table->sortItems(2, Qt::DescendingOrder);
    if (m_explain != nullptr) m_explain->setEnabled(m_table->currentRow() >= 0);
    m_table->horizontalHeader()->setSortIndicator(2, Qt::DescendingOrder);

    const QString scope = fromPath(result->root);
    const QString partial = result->cancelled ? tr("partial · ") : QString();
    if (m_table->rowCount() == 0) {
        m_status->setText(tr("No files match the current filters."));
    } else {
        m_status->setText(tr("%1 files · %2 · %3latest scan of %4")
                              .arg(QString::number(m_table->rowCount()),
                                   QString::fromStdString(formatByteCount(displayedTotal)), partial,
                                   scope));
    }
}

QString LargeFilesPage::selectedPath() const {
    const int row = m_table->currentRow();
    if (row < 0) {
        return {};
    }
    const QTableWidgetItem* item = m_table->item(row, 0);
    return item != nullptr ? item->data(Qt::UserRole).toString() : QString();
}

bool LargeFilesPage::openPath(const QString& path) {
    if (path.isEmpty()) {
        return false;
    }
    if (m_systemUtils == nullptr || !m_systemUtils->openInFileManager(toPath(path))) {
        QMessageBox::warning(this, tr("Open in File Manager"),
                             tr("Could not start a file manager for:\n%1").arg(path));
        return false;
    }
    return true;
}

void LargeFilesPage::openSelected() {
    (void)openPath(selectedPath());
}

void LargeFilesPage::copySelectedPath() {
    const QString path = selectedPath();
    if (!path.isEmpty()) {
        QApplication::clipboard()->setText(path);
    }
}

void LargeFilesPage::showContextMenu(const QPoint& position) {
    const int row = m_table->rowAt(position.y());
    if (row < 0) {
        return;
    }
    m_table->selectRow(row);
    QMenu menu(this);
    QAction* openAction = menu.addAction(tr("Open in File Manager"));
    QAction* copyAction = menu.addAction(tr("Copy Path"));
    QAction* explainAction = menu.addAction(tr("Explain with AI"));
    QAction* chosen = menu.exec(m_table->viewport()->mapToGlobal(position));
    if (chosen == openAction) {
        openSelected();
    } else if (chosen == copyAction) {
        copySelectedPath();
    } else if (chosen == explainAction) {
        explainSelected();
    }
}

void LargeFilesPage::explainSelected() {
    const int row = m_table->currentRow();
    if (row < 0) return;
    const QString path = selectedPath();
    if (path.isEmpty()) return;
    AiExplainContext context;
    context.path = path;
    context.name = QFileInfo(path).fileName();
    context.directory = false;
    if (const QTableWidgetItem* size = m_table->item(row, 2); size != nullptr) {
        context.bytes = size->data(Qt::UserRole).toULongLong();
    }
    context.files = 1;
    if (const QTableWidgetItem* category = m_table->item(row, 1); category != nullptr) {
        context.category = category->text();
    }
    context.source = QStringLiteral("large-files");
    emit explainRequested(context);
}

}  // namespace rivadisk::ui
