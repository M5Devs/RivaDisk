// RivaDisk - GPLv3 - see LICENSE

#include "ui/DuplicatesPage.hpp"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/DuplicateFinder.hpp"
#include "core/Formatting.hpp"
#include "core/ISystemUtils.hpp"
#include "core/ITrashService.hpp"

namespace rivadisk::ui {
namespace {

QString qbytes(ByteCount bytes) {
    const std::string text = formatByteCount(bytes);
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

QString timestamp(std::int64_t unixNs) {
    if (unixNs <= 0) return QStringLiteral("-");
    return QDateTime::fromMSecsSinceEpoch(unixNs / 1000000)
        .toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}

QFrame* card() {
    auto* frame = new QFrame();
    frame->setObjectName(QStringLiteral("card"));
    return frame;
}

}  // namespace

DuplicatesPage::DuplicatesPage(IDuplicateFinder* finder, ISystemUtils* systemUtils,
                               ITrashService* trash, QWidget* parent)
    : QWidget(parent), m_finder(finder), m_systemUtils(systemUtils), m_trash(trash) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 20);
    layout->setSpacing(12);

    auto* heading = new QLabel(tr("Duplicate Files"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);
    auto* subtitle = new QLabel(
        tr("Size filter first, an 8 KiB partial hash second, full content hash only for "
           "collisions. One copy in every group is always kept."));
    subtitle->setWordWrap(true);
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    layout->addWidget(subtitle);

    auto* controls = card();
    auto* controlLayout = new QHBoxLayout(controls);
    controlLayout->setContentsMargins(12, 10, 12, 10);
    controlLayout->setSpacing(8);
    m_path = new QLineEdit(QDir::homePath());
    m_path->setPlaceholderText(tr("Folder to scan"));
    controlLayout->addWidget(m_path, 1);
    auto* browse = new QPushButton(tr("Browse…"));
    connect(browse, &QPushButton::clicked, this, &DuplicatesPage::browse);
    controlLayout->addWidget(browse);
    controlLayout->addWidget(new QLabel(tr("Min size")));
    m_minimumSize = new QSpinBox();
    m_minimumSize->setRange(0, 1024 * 1024);
    m_minimumSize->setValue(1);
    m_minimumSize->setSuffix(tr(" MiB"));
    controlLayout->addWidget(m_minimumSize);
    m_scanButton = new QPushButton(tr("Scan"));
    m_scanButton->setObjectName(QStringLiteral("primaryButton"));
    connect(m_scanButton, &QPushButton::clicked, this, &DuplicatesPage::startScan);
    controlLayout->addWidget(m_scanButton);
    m_cancelButton = new QPushButton(tr("Cancel"));
    m_cancelButton->setEnabled(false);
    connect(m_cancelButton, &QPushButton::clicked, this, &DuplicatesPage::cancel);
    controlLayout->addWidget(m_cancelButton);
    layout->addWidget(controls);

    auto* summaryCard = card();
    auto* summaryLayout = new QHBoxLayout(summaryCard);
    summaryLayout->setContentsMargins(12, 8, 12, 8);
    m_summary = new QLabel(tr("No scan yet"));
    m_summary->setObjectName(QStringLiteral("metricValue"));
    summaryLayout->addWidget(m_summary, 1);
    m_status = new QLabel(tr("Ready"));
    summaryLayout->addWidget(m_status);
    layout->addWidget(summaryCard);

    auto* actionCard = card();
    auto* actionLayout = new QHBoxLayout(actionCard);
    actionLayout->setContentsMargins(12, 8, 12, 8);
    actionLayout->setSpacing(8);
    actionLayout->addWidget(new QLabel(tr("Keep")));
    m_strategy = new QComboBox();
    m_strategy->addItem(tr("Newest"), static_cast<int>(DuplicateKeepStrategy::Newest));
    m_strategy->addItem(tr("Oldest"), static_cast<int>(DuplicateKeepStrategy::Oldest));
    m_strategy->addItem(tr("Shortest path"), static_cast<int>(DuplicateKeepStrategy::ShortestPath));
    actionLayout->addWidget(m_strategy);
    auto* smart = new QPushButton(tr("Select others"));
    connect(smart, &QPushButton::clicked, this, &DuplicatesPage::applySmartSelection);
    actionLayout->addWidget(smart);
    m_openButton = new QPushButton(tr("Open in File Manager"));
    connect(m_openButton, &QPushButton::clicked, this, &DuplicatesPage::openSelected);
    actionLayout->addWidget(m_openButton);
    actionLayout->addStretch(1);
    m_trashButton = new QPushButton(tr("Move selected to Trash"));
    m_trashButton->setObjectName(QStringLiteral("primaryButton"));
    connect(m_trashButton, &QPushButton::clicked, this, &DuplicatesPage::moveSelectedToTrash);
    actionLayout->addWidget(m_trashButton);
    layout->addWidget(actionCard);

    m_tree = new QTreeWidget();
    m_tree->setHeaderLabels({tr("File"), tr("Size"), tr("Modified"), tr("Folder")});
    m_tree->setRootIsDecorated(true);
    m_tree->setAlternatingRowColors(false);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setColumnWidth(0, 280);
    m_tree->setColumnWidth(1, 90);
    m_tree->setColumnWidth(2, 140);
    m_tree->header()->setStretchLastSection(true);
    layout->addWidget(m_tree, 1);

    connect(&m_watcher, &QFutureWatcher<DuplicateScanResult>::finished, this,
            &DuplicatesPage::onScanFinished);
    m_scanButton->setEnabled(m_finder != nullptr);
    if (m_finder == nullptr) m_status->setText(tr("Duplicate scanning is unavailable."));
    connect(m_tree, &QTreeWidget::itemChanged, this, &DuplicatesPage::onSelectionChanged);
    updateSummary();
}

DuplicatesPage::~DuplicatesPage() {
    if (m_finder != nullptr) m_finder->requestCancel();
    if (m_watcher.isRunning()) m_watcher.waitForFinished();
}

void DuplicatesPage::setBusy(bool busy) {
    m_busy = busy;
    m_scanButton->setEnabled(!busy);
    m_cancelButton->setEnabled(busy);
    m_path->setEnabled(!busy);
    m_minimumSize->setEnabled(!busy);
    m_tree->setEnabled(!busy);
}

void DuplicatesPage::browse() {
    const QString directory = QFileDialog::getExistingDirectory(this, tr("Choose folder"),
                                                                m_path->text());
    if (!directory.isEmpty()) m_path->setText(directory);
}

void DuplicatesPage::startScan() {
    if (m_busy || m_finder == nullptr) return;
    if (m_path->text().trimmed().isEmpty()) return;
    DuplicateScanOptions options;
    options.locations.push_back({m_path->text().toStdString(), ScanLocationMode::Include});
    options.minimumFileSize = static_cast<ByteCount>(m_minimumSize->value()) * 1024 * 1024;
    if (options.minimumFileSize == 0) options.minimumFileSize = 1;
    m_result = {};
    m_tree->clear();
    setBusy(true);
    m_status->setText(tr("Scanning…"));
    m_watcher.setFuture(QtConcurrent::run([this, options] {
        return m_finder->scan(options);
    }));
}

void DuplicatesPage::cancel() {
    if (m_finder != nullptr) m_finder->requestCancel();
    m_status->setText(tr("Cancelling…"));
}

void DuplicatesPage::onScanFinished() {
    m_result = m_watcher.result();
    setBusy(false);
    if (!m_result.ok) {
        m_status->setText(tr("Scan failed"));
        if (!m_result.error.empty()) m_summary->setText(QString::fromStdString(m_result.error.message));
        return;
    }
    m_status->setText(m_result.cancelled ? tr("Cancelled") : tr("Complete"));
    populate();
    emit scanFinished(m_result.ok);
}

void DuplicatesPage::populate() {
    m_tree->blockSignals(true);
    m_tree->clear();
    for (const auto& group : m_result.groups) {
        auto* header = new QTreeWidgetItem(m_tree);
        header->setText(0, tr("%1 duplicate files — %2 each")
                               .arg(group.fileCount)
                               .arg(qbytes(group.bytesPerFile)));
        header->setText(1, qbytes(group.reclaimableBytes));
        header->setText(2, tr("reclaimable"));
        header->setFirstColumnSpanned(false);
        for (const auto& entry : group.entries) {
            auto* row = new QTreeWidgetItem(header);
            row->setText(0, QString::fromStdString(entry.name));
            row->setText(1, qbytes(entry.bytes));
            row->setText(2, timestamp(entry.modifiedAtUnixNs));
            row->setText(3, QString::fromStdString(entry.path.parent_path().string()));
            row->setData(0, Qt::UserRole, QString::fromStdString(entry.path.string()));
            row->setData(0, Qt::UserRole + 1, entry.keepRecommended);
            row->setData(0, Qt::UserRole + 2, static_cast<qulonglong>(entry.bytes));
            Qt::ItemFlags flags = row->flags() | Qt::ItemIsUserCheckable;
            if (entry.keepRecommended) {
                flags &= ~Qt::ItemIsUserCheckable;
                row->setCheckState(0, Qt::Unchecked);
            } else {
                row->setCheckState(0, Qt::Checked);
            }
            row->setFlags(flags);
        }
        header->setExpanded(true);
    }
    m_tree->blockSignals(false);
    updateSummary();
}

void DuplicatesPage::applySmartSelection() {
    const auto strategy = static_cast<DuplicateKeepStrategy>(m_strategy->currentData().toInt());
    for (auto& group : m_result.groups) rivadisk::applySmartSelection(group, strategy);
    populate();
}

void DuplicatesPage::onSelectionChanged() {
    updateSummary();
}

void DuplicatesPage::updateSummary() {
    std::size_t selected = 0;
    ByteCount bytes = 0;
    for (QTreeWidgetItem* item : deletableRows()) {
        if (item->checkState(0) == Qt::Checked) {
            ++selected;
            bytes += static_cast<ByteCount>(item->data(0, Qt::UserRole + 2).toULongLong());
        }
    }
    m_summary->setText(tr("%1 groups · %2 selected · %3 reclaimable")
                           .arg(m_result.groups.size())
                           .arg(selected)
                           .arg(qbytes(bytes)));
    m_trashButton->setEnabled(selected > 0 && !m_busy);
}
std::vector<QTreeWidgetItem*> DuplicatesPage::deletableRows() const {
    std::vector<QTreeWidgetItem*> rows;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* group = m_tree->topLevelItem(i);
        for (int j = 0; j < group->childCount(); ++j) {
            if (!group->child(j)->data(0, Qt::UserRole + 1).toBool()) {
                rows.push_back(group->child(j));
            }
        }
    }
    return rows;
}

void DuplicatesPage::moveSelectedToTrash() {
    if (m_trash == nullptr) {
        QMessageBox::warning(this, tr("Trash unavailable"),
                             tr("This platform has no usable Trash service. Nothing was moved."));
        return;
    }
    std::vector<std::filesystem::path> selected;
    for (QTreeWidgetItem* row : deletableRows()) {
        if (row->checkState(0) == Qt::Checked) {
            selected.emplace_back(row->data(0, Qt::UserRole).toString().toStdString());
        }
    }
    if (selected.empty()) return;
    for (const auto& group : m_result.groups) {
        std::vector<std::filesystem::path> inGroup;
        for (const auto& entry : group.entries) {
            if (std::find(selected.begin(), selected.end(), entry.path) != selected.end()) {
                inGroup.push_back(entry.path);
            }
        }
        if (!inGroup.empty() && !hasRemainingCopy(group, selected)) {
            QMessageBox::warning(this, tr("Keep one copy"),
                                 tr("RivaDisk will not remove every copy in a duplicate group."));
            return;
        }
    }
    if (QMessageBox::question(this, tr("Move to Trash"),
                              tr("Move %1 selected files to Trash?").arg(selected.size())) !=
        QMessageBox::Yes) {
        return;
    }
    std::size_t moved = 0;
    std::vector<std::string> failures;
    for (const auto& path : selected) {
        std::string error;
        if (m_trash->moveToTrash(path, &error)) {
            ++moved;
        } else {
            failures.push_back(path.string() + ": " + error);
        }
    }
    QMessageBox::information(this, tr("Move to Trash"),
                             tr("%1 files moved. %2 failures.").arg(moved).arg(failures.size()));
    startScan();
}

void DuplicatesPage::openSelected() {
    QTreeWidgetItem* item = m_tree->currentItem();
    if (item == nullptr) return;
    QString path = item->data(0, Qt::UserRole).toString();
    if (path.isEmpty()) path = item->text(3);
    if (path.isEmpty() || m_systemUtils == nullptr) return;
    m_systemUtils->openInFileManager(path.toStdString());
}

}  // namespace rivadisk::ui
