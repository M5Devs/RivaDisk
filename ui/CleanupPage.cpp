// RivaDisk - GPLv3 - see LICENSE

#include "ui/CleanupPage.hpp"

#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLabel>
#include <QDir>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>
#include <string>
#include <utility>

#include "core/Formatting.hpp"
#include "core/HistoryLog.hpp"
#include "core/ISystemUtils.hpp"

namespace rivadisk::ui {
namespace {

QFrame* makeCard() {
    auto* card = new QFrame();
    card->setObjectName(QStringLiteral("card"));
    return card;
}

QString qbytes(ByteCount bytes) {
    const std::string text = formatByteCount(bytes);
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

QString categoryName(CleanupCategory category) {
    switch (category) {
        case CleanupCategory::System: return QObject::tr("System");
        case CleanupCategory::Browser: return QObject::tr("Browsers");
        case CleanupCategory::Application: return QObject::tr("Applications");
        case CleanupCategory::Development: return QObject::tr("Development");
        case CleanupCategory::Ai: return QObject::tr("AI tools");
        case CleanupCategory::Container: return QObject::tr("Containers");
        case CleanupCategory::ProjectArtifacts: return QObject::tr("Project artifacts");
    }
    return QObject::tr("Other");
}

QString riskName(CleanupRisk risk) {
    switch (risk) {
        case CleanupRisk::Safe: return QObject::tr("Safe");
        case CleanupRisk::Recoverable: return QObject::tr("Recoverable");
        case CleanupRisk::HighImpact: return QObject::tr("High impact");
    }
    return {};
}

QString riskColor(CleanupRisk risk) {
    switch (risk) {
        case CleanupRisk::Safe: return QStringLiteral("#73d39b");
        case CleanupRisk::Recoverable: return QStringLiteral("#efc776");
        case CleanupRisk::HighImpact: return QStringLiteral("#ff8a8a");
    }
    return {};
}

QString stateName(CleanupItemState state) {
    switch (state) {
        case CleanupItemState::Ready: return QObject::tr("Ready");
        case CleanupItemState::RequiresElevation: return QObject::tr("Needs elevation");
        case CleanupItemState::RequiresAppClose: return QObject::tr("Close app first");
        case CleanupItemState::TrashUnavailable: return QObject::tr("Trash unavailable");
        case CleanupItemState::Unavailable: return QObject::tr("Unavailable");
    }
    return {};
}

QString lifecycleName(VerificationLifecycle lifecycle) {
    switch (lifecycle) {
        case VerificationLifecycle::Candidate: return QObject::tr("Candidate");
        case VerificationLifecycle::Verified: return QObject::tr("Verified");
        case VerificationLifecycle::Stable: return QObject::tr("Stable");
        case VerificationLifecycle::Deprecated: return QObject::tr("Deprecated");
        case VerificationLifecycle::Disabled: return QObject::tr("Disabled");
    }
    return {};
}

QString htmlEscape(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<int>(text.size())).toHtmlEscaped();
}

}  // namespace

CleanupPage::CleanupPage(ICleanupEngine* engine, ISystemUtils* systemUtils, QWidget* parent)
    : QWidget(parent), m_engine(engine), m_systemUtils(systemUtils) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 18);
    layout->setSpacing(10);

    auto* heading = new QLabel(tr("Deep Cleanup"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);

    auto* subtitle = new QLabel(
        tr("Declarative cache, log and build-artifact rules. Scan to measure, then move selected "
           "items to Trash or explicitly choose permanent deletion."));
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    subtitle->setWordWrap(true);
    layout->addWidget(subtitle);

    auto* statsCard = makeCard();
    auto* statsLayout = new QHBoxLayout(statsCard);
    statsLayout->setContentsMargins(16, 12, 16, 12);
    statsLayout->setSpacing(22);
    m_summary = new QLabel(tr("Not scanned"));
    m_summary->setObjectName(QStringLiteral("sectionTitle"));
    m_summary->setMinimumWidth(240);
    statsLayout->addWidget(m_summary);
    m_selectedSummary = new QLabel(tr("0 selected"));
    m_selectedSummary->setObjectName(QStringLiteral("muted"));
    m_selectedSummary->setMinimumWidth(150);
    statsLayout->addWidget(m_selectedSummary);
    statsLayout->addStretch(1);
    m_status = new QLabel(tr("Loading rules…"));
    m_status->setObjectName(QStringLiteral("muted"));
    m_status->setMinimumWidth(210);
    statsLayout->addWidget(m_status);
    layout->addWidget(statsCard);

    auto* toolbarCard = makeCard();
    auto* toolbar = new QHBoxLayout(toolbarCard);
    toolbar->setContentsMargins(12, 10, 12, 10);
    toolbar->setSpacing(8);
    m_filter = new QComboBox();
    m_filter->addItem(tr("All categories"), -1);
    for (const CleanupCategory category :
         {CleanupCategory::System, CleanupCategory::Browser, CleanupCategory::Application,
          CleanupCategory::Development, CleanupCategory::Ai, CleanupCategory::Container,
          CleanupCategory::ProjectArtifacts}) {
        m_filter->addItem(categoryName(category), static_cast<int>(category));
    }
    toolbar->addWidget(m_filter);
    m_scanButton = new QPushButton(tr("Scan rules"));
    m_scanButton->setObjectName(QStringLiteral("primaryButton"));
    toolbar->addWidget(m_scanButton);
    m_safeButton = new QPushButton(tr("Select safe"));
    m_safeButton->setObjectName(QStringLiteral("ghostButton"));
    toolbar->addWidget(m_safeButton);
    m_clearButton = new QPushButton(tr("Clear"));
    m_clearButton->setObjectName(QStringLiteral("ghostButton"));
    toolbar->addWidget(m_clearButton);
    toolbar->addStretch(1);
    m_cancelButton = new QPushButton(tr("Cancel"));
    m_cancelButton->setObjectName(QStringLiteral("ghostButton"));
    m_cancelButton->setVisible(false);
    toolbar->addWidget(m_cancelButton);
    layout->addWidget(toolbarCard);

    m_projectNote = new QLabel();
    m_projectNote->setObjectName(QStringLiteral("muted"));
    m_projectNote->setWordWrap(true);
    layout->addWidget(m_projectNote);

    auto* workspaceCard = makeCard();
    auto* workspaceLayout = new QHBoxLayout(workspaceCard);
    workspaceLayout->setContentsMargins(12, 8, 12, 8);
    workspaceLayout->setSpacing(8);
    workspaceLayout->addWidget(new QLabel(tr("Project workspace")));
    m_workspace = new QLineEdit(QDir::homePath());
    m_workspace->setPlaceholderText(tr("e.g. ~/projects"));
    workspaceLayout->addWidget(m_workspace, 1);
    m_workspaceButton = new QPushButton(tr("Browse…"));
    connect(m_workspaceButton, &QPushButton::clicked, this, &CleanupPage::browseWorkspace);
    workspaceLayout->addWidget(m_workspaceButton);
    m_projectScanButton = new QPushButton(tr("Scan project artifacts"));
    connect(m_projectScanButton, &QPushButton::clicked, this, &CleanupPage::startProjectScan);
    workspaceLayout->addWidget(m_projectScanButton);
    layout->addWidget(workspaceCard);

    auto* splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);

    auto* treeCard = makeCard();
    auto* treeLayout = new QVBoxLayout(treeCard);
    treeLayout->setContentsMargins(10, 10, 10, 10);
    m_tree = new QTreeWidget();
    m_tree->setColumnCount(4);
    m_tree->setHeaderLabels({tr("Rule / root"), tr("Reclaimable"), tr("Risk"), tr("Status")});
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tree->header()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tree->header()->setSectionResizeMode(3, QHeaderView::Fixed);
    m_tree->header()->resizeSection(1, 96);
    m_tree->header()->resizeSection(2, 96);
    m_tree->header()->resizeSection(3, 128);
    m_tree->setAlternatingRowColors(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setUniformRowHeights(true);
    treeLayout->addWidget(m_tree, 1);
    splitter->addWidget(treeCard);

    auto* detailsCard = makeCard();
    auto* detailsLayout = new QVBoxLayout(detailsCard);
    detailsLayout->setContentsMargins(16, 14, 16, 14);
    auto* detailsTitle = new QLabel(tr("Rule details"));
    detailsTitle->setObjectName(QStringLiteral("sectionTitle"));
    detailsLayout->addWidget(detailsTitle);
    m_details = new QLabel(tr("Select a measured root to see its verification evidence."));
    m_details->setObjectName(QStringLiteral("muted"));
    m_details->setWordWrap(true);
    m_details->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_details->setTextFormat(Qt::RichText);
    detailsLayout->addWidget(m_details, 1);
    m_aiButton = new QPushButton(tr("Explain with AI"));
    m_aiButton->setObjectName(QStringLiteral("ghostButton"));
    detailsLayout->addWidget(m_aiButton);
    splitter->addWidget(detailsCard);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter, 1);

    auto* actionCard = makeCard();
    auto* actions = new QHBoxLayout(actionCard);
    actions->setContentsMargins(12, 10, 12, 10);
    actions->setSpacing(8);
    m_dryRunButton = new QPushButton(tr("Dry run"));
    m_dryRunButton->setObjectName(QStringLiteral("ghostButton"));
    actions->addWidget(m_dryRunButton);
    actions->addStretch(1);
    m_trashButton = new QPushButton(tr("Move to Trash"));
    m_trashButton->setObjectName(QStringLiteral("primaryButton"));
    actions->addWidget(m_trashButton);
    m_deleteButton = new QPushButton(tr("Permanently delete…"));
    m_deleteButton->setObjectName(QStringLiteral("ghostButton"));
    m_deleteButton->setStyleSheet(QStringLiteral("color: #ff9a9a;"));
    actions->addWidget(m_deleteButton);
    layout->addWidget(actionCard);

    connect(m_scanButton, &QPushButton::clicked, this, &CleanupPage::startScan);
    connect(m_safeButton, &QPushButton::clicked, this, &CleanupPage::selectSafe);
    connect(m_clearButton, &QPushButton::clicked, this, &CleanupPage::clearSelection);
    connect(m_dryRunButton, &QPushButton::clicked, this, &CleanupPage::dryRun);
    connect(m_trashButton, &QPushButton::clicked, this, &CleanupPage::moveToTrash);
    connect(m_deleteButton, &QPushButton::clicked, this, &CleanupPage::deletePermanently);
    connect(m_cancelButton, &QPushButton::clicked, this, &CleanupPage::cancel);
    connect(m_aiButton, &QPushButton::clicked, this, &CleanupPage::explainCurrent);
    connect(m_filter, &QComboBox::currentIndexChanged, this, &CleanupPage::onFilterChanged);
    connect(m_tree, &QTreeWidget::itemChanged, this, &CleanupPage::onSelectionChanged);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &CleanupPage::onCurrentItemChanged);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem*, int) {
        openCurrentRoot();
    });
    connect(&m_scanWatcher, &QFutureWatcher<CleanupScanResult>::finished, this,
            &CleanupPage::onScanFinished);
    connect(&m_executeWatcher, &QFutureWatcher<CleanupOutcome>::finished, this,
            &CleanupPage::onExecuteFinished);
    connect(&m_projectWatcher, &QFutureWatcher<ProjectArtifactScanResult>::finished, this,
            &CleanupPage::onProjectFinished);

    loadRuleMetadata();
    rebuildActions();
}

CleanupPage::~CleanupPage() {
    if (m_engine != nullptr) m_engine->requestCancel();
    if (m_scanWatcher.isRunning()) m_scanWatcher.waitForFinished();
    if (m_executeWatcher.isRunning()) m_executeWatcher.waitForFinished();
    if (m_projectScanner != nullptr) m_projectScanner->requestCancel();
    if (m_projectWatcher.isRunning()) m_projectWatcher.waitForFinished();
}

void CleanupPage::loadRuleMetadata() {
    m_rules = m_engine->loadRules();
    m_projectArtifacts = m_engine->loadProjectArtifactRules();
    m_projectScanner = std::make_unique<ProjectArtifactScanner>(m_projectArtifacts);
    m_projectNote->setText(
        tr("%1 cleanup rules for this platform, plus %2 imported project-artifact rules. "
           "Scan a project workspace to detect disposable build/cache directories.")
            .arg(m_rules.size())
            .arg(m_projectArtifacts.size()));
    m_status->setText(tr("%1 rules loaded").arg(m_rules.size()));
    if (m_rules.empty()) {
        m_status->setText(tr("No cleanup rules found in the rules directory."));
    }
}

void CleanupPage::startScan() {
    if (m_busy) return;
    setBusy(true);
    m_scan = {};
    m_tree->clear();
    m_itemByRow.clear();
    m_details->setText(tr("Scanning rule roots without changing anything…"));
    m_status->setText(tr("Measuring %1 rules…").arg(m_rules.size()));
    m_scanWatcher.setFuture(QtConcurrent::run([this] {
        return m_engine->scanRules(m_rules);
    }));
}

void CleanupPage::browseWorkspace() {
    const QString directory = QFileDialog::getExistingDirectory(this, tr("Choose project workspace"),
                                                                m_workspace->text());
    if (!directory.isEmpty()) m_workspace->setText(directory);
}

void CleanupPage::startProjectScan() {
    if (m_projectBusy || m_projectScanner == nullptr) return;
    if (m_workspace->text().trimmed().isEmpty()) return;
    m_projectBusy = true;
    m_projectScanButton->setEnabled(false);
    m_workspaceButton->setEnabled(false);
    m_workspace->setEnabled(false);
    m_status->setText(tr("Scanning project workspace…"));
    ProjectScanOptions options;
    options.root = m_workspace->text().toStdString();
    options.maxDepth = 8;
    options.includeHidden = false;
    m_projectWatcher.setFuture(QtConcurrent::run([this, options] {
        return m_projectScanner->scan(options);
    }));
}

void CleanupPage::onProjectFinished() {
    const ProjectArtifactScanResult result = m_projectWatcher.result();
    m_projectBusy = false;
    m_projectScanButton->setEnabled(true);
    m_workspaceButton->setEnabled(true);
    m_workspace->setEnabled(true);
    if (!result.ok) {
        m_status->setText(tr("Project scan failed: %1")
                              .arg(QString::fromStdString(result.error.message)));
        return;
    }
    if (m_scan.items.empty()) m_scan = {};
    m_scan.ok = true;
    for (const auto& item : result.items) {
        m_scan.items.push_back(item);
        m_scan.totalBytes += item.bytes;
        m_scan.totalFiles += item.fileCount;
    }
    populateTree();
    updateStats();
    m_status->setText(tr("%1 projects · %2 artifact roots · %3")
                          .arg(result.projects.size())
                          .arg(result.items.size())
                          .arg(qbytes(result.totalBytes)));
    if (m_history != nullptr) {
        HistoryEntry entry;
        entry.action = HistoryAction::Scan;
        entry.title = "Project artifact scan";
        entry.detail = QStringLiteral("%1 projects, %2 artifact roots")
                           .arg(result.projects.size())
                           .arg(result.items.size())
                           .toStdString();
        entry.path = m_workspace->text().toStdString();
        entry.bytes = result.totalBytes;
        entry.files = result.totalFiles;
        entry.ok = result.ok;
        (void)m_history->append(entry);
    }
    emit scanFinished(true);
}

void CleanupPage::onScanFinished() {
    m_scan = m_scanWatcher.result();
    setBusy(false);
    populateTree();
    updateStats();
    m_status->setText(
        m_scan.ok
            ? tr("%1 measured roots · %2").arg(m_scan.items.size()).arg(qbytes(m_scan.totalBytes))
            : tr("Scan failed: %1").arg(QString::fromStdString(m_scan.error.message)));
    emit scanFinished(m_scan.ok);
}

void CleanupPage::populateTree() {
    const bool previous = m_tree->blockSignals(true);
    m_tree->clear();
    m_itemByRow.clear();

    QHash<int, QTreeWidgetItem*> groups;
    for (std::size_t index = 0; index < m_scan.items.size(); ++index) {
        const CleanupItem& item = m_scan.items[index];
        const int category = static_cast<int>(item.category);
        QTreeWidgetItem* group = groups.value(category, nullptr);
        if (group == nullptr) {
            group = new QTreeWidgetItem(m_tree);
            group->setFirstColumnSpanned(true);
            group->setFlags(Qt::ItemIsEnabled);
            group->setText(0, categoryName(item.category));
            group->setExpanded(true);
            groups.insert(category, group);
        }
        auto* row = new QTreeWidgetItem(group);
        row->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        row->setCheckState(0, item.selected ? Qt::Checked : Qt::Unchecked);
        row->setText(0, QString::fromStdString(item.rule.title));
        row->setToolTip(0, QString::fromStdString(item.root.string()));
        row->setText(1, qbytes(item.bytes));
        row->setText(2, riskName(item.risk));
        row->setForeground(2, QBrush(QColor(riskColor(item.risk))));
        row->setText(3, stateName(item.state));
        row->setData(0, Qt::UserRole, static_cast<qulonglong>(index));
        m_itemByRow.insert(row, index);
    }
    m_tree->blockSignals(previous);
    if (m_scan.items.empty()) {
        auto* empty = new QTreeWidgetItem(m_tree);
        empty->setFirstColumnSpanned(true);
        empty->setFlags(Qt::ItemIsEnabled);
        empty->setText(0, tr("No reclaimable content found. Run Scan after using the app or "
                             "building a project."));
    }
    m_tree->expandAll();
    onFilterChanged(m_filter->currentIndex());
    if (!m_scan.items.empty() && m_tree->topLevelItemCount() > 0 &&
        m_tree->topLevelItem(0)->childCount() > 0) {
        m_tree->setCurrentItem(m_tree->topLevelItem(0)->child(0));
    }
}

void CleanupPage::setBusy(bool busy) {
    m_busy = busy;
    m_scanButton->setEnabled(!busy);
    if (m_projectScanButton != nullptr) m_projectScanButton->setEnabled(!busy && !m_projectBusy);
    if (m_workspaceButton != nullptr) m_workspaceButton->setEnabled(!busy && !m_projectBusy);
    if (m_workspace != nullptr) m_workspace->setEnabled(!busy && !m_projectBusy);
    m_filter->setEnabled(!busy);
    if (m_aiButton != nullptr) m_aiButton->setEnabled(!busy && m_tree->currentItem() != nullptr);
    m_safeButton->setEnabled(!busy);
    m_clearButton->setEnabled(!busy);
    m_cancelButton->setVisible(busy);
    m_cancelButton->setEnabled(busy);
    m_tree->setEnabled(!busy);
    rebuildActions();
}

void CleanupPage::rebuildActions() {
    const auto selected = selectedItems();
    const bool hasSelection = !selected.empty();
    m_dryRunButton->setEnabled(hasSelection && !m_busy);
    m_trashButton->setEnabled(hasSelection && !m_busy);
    m_deleteButton->setEnabled(hasSelection && !m_busy);
    if (hasSelection) {
        ByteCount bytes = 0;
        for (const auto& item : selected) bytes += item.bytes;
        m_selectedSummary->setText(
            tr("%1 selected · %2").arg(selected.size()).arg(qbytes(bytes)));
    } else {
        m_selectedSummary->setText(tr("0 selected"));
    }
}

void CleanupPage::updateStats() {
    ByteCount selectedBytes = 0;
    for (const auto& item : selectedItems()) selectedBytes += item.bytes;
    m_summary->setText(tr("%1 reclaimable · %2 candidates")
                           .arg(qbytes(m_scan.totalBytes))
                           .arg(m_scan.items.size()));
    m_selectedSummary->setText(
        tr("%1 selected · %2").arg(selectedItems().size()).arg(qbytes(selectedBytes)));
    rebuildActions();
}

void CleanupPage::onSelectionChanged() {
    if (m_busy) return;
    updateStats();
}

void CleanupPage::selectSafe() {
    for (QTreeWidgetItem* row : itemRows()) {
        const auto index = m_itemByRow.value(row);
        if (index < m_scan.items.size() && m_scan.items[index].risk == CleanupRisk::Safe) {
            row->setCheckState(0, Qt::Checked);
        }
    }
    updateStats();
}

void CleanupPage::clearSelection() {
    for (QTreeWidgetItem* row : itemRows()) {
        row->setCheckState(0, Qt::Unchecked);
    }
    updateStats();
}

void CleanupPage::onFilterChanged(int index) {
    const int category = m_filter->itemData(index).toInt();
    for (int groupIndex = 0; groupIndex < m_tree->topLevelItemCount(); ++groupIndex) {
        QTreeWidgetItem* group = m_tree->topLevelItem(groupIndex);
        bool visible = category < 0;
        for (int child = 0; child < group->childCount(); ++child) {
            const auto it = m_itemByRow.constFind(group->child(child));
            if (it != m_itemByRow.constEnd() && it.value() < m_scan.items.size()) {
                const bool childVisible =
                    category < 0 || static_cast<int>(m_scan.items[it.value()].category) == category;
                group->child(child)->setHidden(!childVisible);
                visible = visible || childVisible;
            }
        }
        group->setHidden(!visible);
    }
}

void CleanupPage::onCurrentItemChanged() {
    QTreeWidgetItem* row = m_tree->currentItem();
    if (row == nullptr) {
        showDetails(nullptr);
        if (m_aiButton != nullptr) m_aiButton->setEnabled(false);
        return;
    }
    const auto index = m_itemByRow.constFind(row);
    if (index == m_itemByRow.constEnd() || index.value() >= m_scan.items.size()) {
        showDetails(nullptr);
        if (m_aiButton != nullptr) m_aiButton->setEnabled(false);
        return;
    }
    if (m_aiButton != nullptr) m_aiButton->setEnabled(!m_busy);
    showDetails(&m_scan.items[index.value()]);
}

void CleanupPage::showDetails(const CleanupItem* item) {
    if (item == nullptr) {
        m_details->setText(tr("Select a measured root to see its verification evidence."));
        return;
    }
    const CleanupRule& rule = item->rule;
    QString references;
    for (const std::string& reference : rule.verification.references) {
        references += QStringLiteral("<br/><a href=\"%1\">%1</a>")
                          .arg(htmlEscape(reference));
    }
    if (references.isEmpty()) references = tr("<br/>No external reference.");
    m_details->setText(
        QStringLiteral("<b>%1</b><br/><span style=\"color:#8b95a7\">%2</span><br/><br/>"
                       "<b>Root</b><br/>%3<br/><br/>"
                       "<b>Size</b> %4 · %5 files<br/>"
                       "<b>Category</b> %6 · <b>Risk</b> %7<br/>"
                       "<b>Action</b> %8<br/><br/>"
                       "<b>Verification</b> %9 · %10<br/>%11%12")
            .arg(htmlEscape(rule.title), htmlEscape(rule.id), htmlEscape(item->root.string()),
                 qbytes(item->bytes))
            .arg(item->fileCount)
            .arg(categoryName(item->category), riskName(item->risk),
                 item->wholeRoot ? tr("Delete whole root") : tr("Delete matched contents"),
                 lifecycleName(rule.verification.lifecycle),
                 htmlEscape(rule.verification.verifiedAt),
                 htmlEscape(rule.verification.evidence), references));
}

std::vector<CleanupItem> CleanupPage::selectedItems() const {
    std::vector<CleanupItem> selected;
    for (QTreeWidgetItem* row : itemRows()) {
        if (row->checkState(0) != Qt::Checked) continue;
        const auto index = m_itemByRow.constFind(row);
        if (index != m_itemByRow.constEnd() && index.value() < m_scan.items.size()) {
            CleanupItem item = m_scan.items[index.value()];
            item.selected = true;
            selected.push_back(std::move(item));
        }
    }
    return selected;
}

std::vector<QTreeWidgetItem*> CleanupPage::itemRows() const {
    std::vector<QTreeWidgetItem*> rows;
    for (int group = 0; group < m_tree->topLevelItemCount(); ++group) {
        QTreeWidgetItem* groupItem = m_tree->topLevelItem(group);
        for (int child = 0; child < groupItem->childCount(); ++child) {
            rows.push_back(groupItem->child(child));
        }
    }
    return rows;
}

void CleanupPage::dryRun() {
    if (m_busy) return;
    const auto selected = selectedItems();
    if (selected.empty()) return;
    CleanupRequest request;
    request.items = selected;
    request.dryRun = true;
    setBusy(true);
    m_status->setText(tr("Preparing dry-run result…"));
    m_executeWatcher.setFuture(QtConcurrent::run([this, request] {
        return m_engine->executeCleanup(request);
    }));
}

void CleanupPage::moveToTrash() {
    if (m_busy) return;
    const auto selected = selectedItems();
    if (selected.empty()) return;
    const auto answer = QMessageBox::question(
        this, tr("Move to Trash"),
        tr("Move %1 selected root(s) to the system Trash? Nothing is deleted permanently.")
            .arg(selected.size()),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes) return;
    CleanupRequest request;
    request.items = selected;
    request.dryRun = false;
    request.permanent = false;
    setBusy(true);
    m_status->setText(tr("Moving selected content to Trash…"));
    m_executeWatcher.setFuture(QtConcurrent::run([this, request] {
        return m_engine->executeCleanup(request);
    }));
}

void CleanupPage::deletePermanently() {
    if (m_busy) return;
    const auto selected = selectedItems();
    if (selected.empty()) return;
    bool accepted = false;
    const QString confirmation = QInputDialog::getText(
        this, tr("Permanent deletion"),
        tr("This bypasses Trash and cannot be undone. Type DELETE to confirm removing %1 root(s).")
            .arg(selected.size()),
        QLineEdit::Normal, {}, &accepted);
    if (!accepted || confirmation != QStringLiteral("DELETE")) return;
    CleanupRequest request;
    request.items = selected;
    request.dryRun = false;
    request.permanent = true;
    setBusy(true);
    m_status->setText(tr("Deleting selected content permanently…"));
    m_executeWatcher.setFuture(QtConcurrent::run([this, request] {
        return m_engine->executeCleanup(request);
    }));
}

void CleanupPage::onExecuteFinished() {
    const CleanupOutcome outcome = m_executeWatcher.result();
    setBusy(false);
    if (m_history != nullptr) {
        HistoryEntry entry;
        entry.action = HistoryAction::Cleanup;
        entry.title = outcome.dryRun ? "Deep cleanup dry run" : "Deep cleanup";
        entry.detail = QStringLiteral("%1 files, %2 directories%3")
                           .arg(outcome.removedFiles)
                           .arg(outcome.removedDirectories)
                           .arg(outcome.ok ? QString() : QStringLiteral(", with failures"))
                           .toStdString();
        entry.bytes = outcome.releasedBytes;
        entry.files = outcome.removedFiles;
        entry.ok = outcome.ok;
        entry.dryRun = outcome.dryRun;
        (void)m_history->append(entry);
    }
    showOutcome(outcome);
    if (!outcome.dryRun) startScan();
}

void CleanupPage::showOutcome(const CleanupOutcome& outcome) {
    QString text;
    if (outcome.dryRun) {
        text = tr("Dry run: %1 would be released from %2 file(s). Nothing was changed.")
                   .arg(qbytes(outcome.releasedBytes))
                   .arg(outcome.removedFiles);
    } else {
        text = tr("%1 from %2 file(s); %3 directories removed. %4")
                   .arg(qbytes(outcome.releasedBytes))
                   .arg(outcome.removedFiles)
                   .arg(outcome.removedDirectories)
                   .arg(outcome.verified ? tr("Post-cleanup verification passed.")
                                          : tr("Verification could not prove every target is gone."));
        if (!outcome.cancelled) {
            text += tr(" Free space: %1 → %2.")
                        .arg(qbytes(outcome.freeBytesBefore), qbytes(outcome.freeBytesAfter));
        }
    }
    if (!outcome.failures.empty()) {
        text += tr("\n\n%1 failure(s):").arg(outcome.failures.size());
        const std::size_t shown = std::min<std::size_t>(outcome.failures.size(), 5);
        for (std::size_t i = 0; i < shown; ++i) {
            text += QStringLiteral("\n• %1 (%2): %3")
                        .arg(QString::fromStdString(outcome.failures[i].path.string()),
                             QString::fromStdString(outcome.failures[i].stage),
                             QString::fromStdString(outcome.failures[i].reason));
        }
    }
    if (outcome.error) {
        text += QStringLiteral("\n\n%1").arg(QString::fromStdString(outcome.error.message));
    }
    QMessageBox box(outcome.ok || outcome.dryRun ? QMessageBox::Information
                                                 : QMessageBox::Warning,
                    outcome.dryRun ? tr("Dry run") : tr("Cleanup result"), text,
                    QMessageBox::Ok, this);
    box.exec();
}

void CleanupPage::openCurrentRoot() {
    QTreeWidgetItem* row = m_tree->currentItem();
    if (row == nullptr || m_systemUtils == nullptr) return;
    const auto index = m_itemByRow.constFind(row);
    if (index == m_itemByRow.constEnd() || index.value() >= m_scan.items.size()) return;
    m_systemUtils->openInFileManager(m_scan.items[index.value()].root);
}

void CleanupPage::cancel() {
    if (m_engine != nullptr) m_engine->requestCancel();
}

void CleanupPage::explainCurrent() {
    QTreeWidgetItem* row = m_tree->currentItem();
    if (row == nullptr) return;
    const auto index = m_itemByRow.constFind(row);
    if (index == m_itemByRow.constEnd() || index.value() >= m_scan.items.size()) return;
    const CleanupItem& item = m_scan.items[index.value()];
    AiExplainContext context;
    context.path = QString::fromStdString(item.root.string());
    context.name = QFileInfo(context.path).fileName();
    context.directory = true;
    context.bytes = item.bytes;
    context.files = item.fileCount;
    context.ruleId = QString::fromStdString(item.rule.id);
    context.category = categoryName(item.category);
    context.risk = riskName(item.risk);
    context.source = QStringLiteral("cleanup-rule");
    emit explainRequested(context);
}

}  // namespace rivadisk::ui
