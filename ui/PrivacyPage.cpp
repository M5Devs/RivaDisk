// RivaDisk - GPLv3 - see LICENSE

#include "ui/PrivacyPage.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <string>
#include <vector>

#include "core/Formatting.hpp"

#include "core/IPrivacyCleaner.hpp"
namespace rivadisk::ui {
namespace {

QString categoryName(PrivacyCategory category) {
    switch (category) {
        case PrivacyCategory::BrowserCache: return QObject::tr("Browser cache");
        case PrivacyCategory::BrowserHistory: return QObject::tr("History");
        case PrivacyCategory::Cookies: return QObject::tr("Cookies");
        case PrivacyCategory::RecentFiles: return QObject::tr("Recent files");
    }
    return {};
}

QString qbytes(ByteCount bytes) {
    const std::string text = formatByteCount(bytes);
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

QFrame* card() {
    auto* frame = new QFrame();
    frame->setObjectName(QStringLiteral("card"));
    return frame;
}

}  // namespace

PrivacyPage::PrivacyPage(IPrivacyCleaner* cleaner, QWidget* parent)
    : QWidget(parent), m_cleaner(cleaner) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 20);
    layout->setSpacing(12);
    auto* heading = new QLabel(tr("Privacy Cleanup"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);
    auto* subtitle = new QLabel(tr("Known browser profiles and recent-file records. History and "
                                   "cookies require the browser to be closed first."));
    subtitle->setWordWrap(true);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    layout->addWidget(subtitle);

    auto* categoriesCard = card();
    auto* categoriesLayout = new QHBoxLayout(categoriesCard);
    categoriesLayout->setContentsMargins(12, 8, 12, 8);
    m_cache = new QCheckBox(tr("Caches"));
    m_cache->setChecked(true);
    categoriesLayout->addWidget(m_cache);
    m_history = new QCheckBox(tr("History"));
    categoriesLayout->addWidget(m_history);
    m_cookies = new QCheckBox(tr("Cookies"));
    categoriesLayout->addWidget(m_cookies);
    m_recent = new QCheckBox(tr("Recent files"));
    m_recent->setChecked(true);
    categoriesLayout->addWidget(m_recent);
    categoriesLayout->addStretch(1);
    m_scan = new QPushButton(tr("Scan"));
    m_scan->setObjectName(QStringLiteral("primaryButton"));
    connect(m_scan, &QPushButton::clicked, this, &PrivacyPage::startScan);
    categoriesLayout->addWidget(m_scan);
    layout->addWidget(categoriesCard);

    auto* summaryCard = card();
    auto* summaryLayout = new QHBoxLayout(summaryCard);
    summaryLayout->setContentsMargins(12, 8, 12, 8);
    m_summary = new QLabel(tr("No privacy scan yet"));
    summaryLayout->addWidget(m_summary, 1);
    m_status = new QLabel(tr("Ready"));
    summaryLayout->addWidget(m_status);
    layout->addWidget(summaryCard);

    m_tree = new QTreeWidget();
    m_tree->setHeaderLabels({tr("Category"), tr("Browser / owner"), tr("Size"), tr("Path")});
    m_tree->setRootIsDecorated(false);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->header()->setStretchLastSection(true);
    m_tree->setColumnWidth(0, 150);
    m_tree->setColumnWidth(1, 160);
    m_tree->setColumnWidth(2, 100);
    layout->addWidget(m_tree, 1);

    auto* actions = card();
    auto* actionsLayout = new QHBoxLayout(actions);
    actionsLayout->setContentsMargins(12, 8, 12, 8);
    m_permanent = new QCheckBox(tr("Permanently delete (otherwise Trash)"));
    actionsLayout->addWidget(m_permanent);
    actionsLayout->addStretch(1);
    m_clean = new QPushButton(tr("Clean selected"));
    m_clean->setObjectName(QStringLiteral("primaryButton"));
    connect(m_clean, &QPushButton::clicked, this, &PrivacyPage::cleanSelected);
    actionsLayout->addWidget(m_clean);
    layout->addWidget(actions);

    connect(&m_scanWatcher, &QFutureWatcher<PrivacyScanResult>::finished, this,
            &PrivacyPage::onScanFinished);
    connect(&m_cleanWatcher, &QFutureWatcher<PrivacyCleanResult>::finished, this,
            &PrivacyPage::onCleanFinished);
    if (m_cleaner == nullptr) {
        m_status->setText(tr("Privacy cleanup is unavailable on this platform."));
        m_scan->setEnabled(false);
        m_clean->setEnabled(false);
    }
    updateSummary();
}

PrivacyPage::~PrivacyPage() {
    if (m_cleaner != nullptr) m_cleaner->requestCancel();
    if (m_scanWatcher.isRunning()) m_scanWatcher.waitForFinished();
    if (m_cleanWatcher.isRunning()) m_cleanWatcher.waitForFinished();
}

std::uint32_t PrivacyPage::categories() const {
    std::uint32_t mask = 0;
    if (m_cache->isChecked()) mask |= 1U << static_cast<unsigned>(PrivacyCategory::BrowserCache);
    if (m_history->isChecked()) mask |= 1U << static_cast<unsigned>(PrivacyCategory::BrowserHistory);
    if (m_cookies->isChecked()) mask |= 1U << static_cast<unsigned>(PrivacyCategory::Cookies);
    if (m_recent->isChecked()) mask |= 1U << static_cast<unsigned>(PrivacyCategory::RecentFiles);
    return mask;
}

void PrivacyPage::startScan() {
    if (m_busy || m_cleaner == nullptr) return;
    PrivacyScanOptions options;
    options.categories = categories();
    m_busy = true;
    m_scan->setEnabled(false);
    m_status->setText(tr("Scanning known profiles…"));
    m_scanWatcher.setFuture(QtConcurrent::run([this, options] {
        return m_cleaner->scan(options);
    }));
}

void PrivacyPage::onScanFinished() {
    m_result = m_scanWatcher.result();
    m_busy = false;
    m_scan->setEnabled(true);
    populate();
    m_status->setText(m_result.ok ? tr("Scan complete") : tr("Scan failed"));
    emit privacyScanFinished(m_result.ok);
}

void PrivacyPage::populate() {
    m_tree->clear();
    for (const auto& item : m_result.items) {
        auto* row = new QTreeWidgetItem(m_tree);
        row->setText(0, categoryName(item.category));
        row->setText(1, QString::fromStdString(item.browser));
        row->setText(2, qbytes(item.bytes));
        row->setText(3, QString::fromStdString(item.path.string()));
        row->setFlags(row->flags() | Qt::ItemIsUserCheckable);
        row->setCheckState(0, item.selected ? Qt::Checked : Qt::Unchecked);
        if (item.requiresBrowserClosed) row->setToolTip(0, tr("Close the browser before cleaning"));
    }
    updateSummary();
}

void PrivacyPage::updateSummary() {
    m_summary->setText(tr("%1 items · %2 · %3 selected")
                           .arg(m_result.items.size())
                           .arg(qbytes(m_result.totalBytes))
                           .arg(selectedItems().size()));
    m_clean->setEnabled(!m_busy && !selectedItems().empty());
}

std::vector<PrivacyItem> PrivacyPage::selectedItems() const {
    std::vector<PrivacyItem> selected;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        if (m_tree->topLevelItem(i)->checkState(0) == Qt::Checked && i >= 0 &&
            static_cast<std::size_t>(i) < m_result.items.size()) {
            selected.push_back(m_result.items[static_cast<std::size_t>(i)]);
        }
    }
    return selected;
}

void PrivacyPage::cleanSelected() {
    if (m_busy || m_cleaner == nullptr) return;
    const auto selected = selectedItems();
    if (selected.empty()) return;
    bool needsClosed = false;
    for (const auto& item : selected) needsClosed = needsClosed || item.requiresBrowserClosed;
    if (needsClosed && QMessageBox::warning(
                          this, tr("Close browser first"),
                          tr("History and cookies can be damaged if the browser is running. "
                             "Close all selected browsers before continuing.\n\nContinue?"),
                          QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    if (QMessageBox::question(this, tr("Clean privacy items"),
                              tr("%1 selected items. %2")
                                  .arg(selected.size())
                                  .arg(m_permanent->isChecked() ? tr("Permanent deletion is enabled.")
                                                                : tr("Items move to Trash."))) !=
        QMessageBox::Yes) {
        return;
    }
    m_busy = true;
    m_clean->setEnabled(false);
    m_status->setText(tr("Cleaning…"));
    const bool permanent = m_permanent->isChecked();
    m_cleanWatcher.setFuture(QtConcurrent::run([this, selected, permanent] {
        return m_cleaner->clean(selected, permanent, false);
    }));
}

void PrivacyPage::onCleanFinished() {
    const PrivacyCleanResult result = m_cleanWatcher.result();
    m_busy = false;
    m_status->setText(result.ok ? tr("Cleanup complete") : tr("Cleanup had failures"));
    QMessageBox::information(this, tr("Privacy cleanup"),
                             tr("%1 items removed, %2 bytes; %3 failures.")
                                 .arg(result.removedItems)
                                 .arg(qbytes(result.releasedBytes))
                                 .arg(result.failures.size()));
    startScan();
}

}  // namespace rivadisk::ui
