// RivaDisk - GPLv3 - see LICENSE

#include "ui/AnalysisPage.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTime>
#include <QTimer>
#include <QTreeView>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

#include "core/Formatting.hpp"
#include "core/HistoryLog.hpp"
#include "core/ScanExport.hpp"
#include "ui/PathConversions.hpp"
#include "ui/ScanStore.hpp"
#include "ui/SunburstView.hpp"
#include "ui/TreemapView.hpp"

namespace rivadisk::ui {
namespace {

constexpr int kMaxTreeRows = 20000;
constexpr int kMaxHistory = 8;

QString bytesText(ByteCount bytes) {
    return QString::fromStdString(formatByteCount(bytes));
}

QString shortPath(const std::filesystem::path& path) {
    const QString text = fromPath(path);
    if (text.size() <= 84) {
        return text;
    }
    return QStringLiteral("…") + text.right(83);
}

QString volumeLabel(const VolumeInfo& volume) {
    const QString mount = fromPath(volume.mountPoint);
    const QString name = volume.label.empty() ? mount : QString::fromStdString(volume.label);
    const QString scope = name == mount ? mount : QStringLiteral("%1 — %2").arg(name, mount);
    QString label = QStringLiteral("%1 · %2 free of %3")
                        .arg(scope, bytesText(volume.freeBytes), bytesText(volume.totalBytes));
    if (!volume.fileSystem.empty()) {
        label += QStringLiteral(" · %1").arg(QString::fromStdString(volume.fileSystem));
    }
    return label;
}

QFrame* makeCard() {
    auto* card = new QFrame();
    card->setObjectName(QStringLiteral("card"));
    return card;
}

}  // namespace

void ScanBridge::publishProgress(const ScanProgress& progress) {
    m_progress = progress;
    emit progressChanged();
}

void ScanBridge::publishResult(std::shared_ptr<const ScanResult> result) {
    m_result = std::move(result);
    emit finished();
}

AnalysisPage::AnalysisPage(IDiskScanner* scanner, ISystemUtils* systemUtils, ScanStore* store,
                           QWidget* parent)
    : QWidget(parent), m_scanner(scanner), m_systemUtils(systemUtils), m_store(store) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 20);
    layout->setSpacing(12);

    auto* heading = new QLabel(tr("Space Analysis"));
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading);

    auto* subtitle = new QLabel(
        tr("Find out what fills the disk. Pick a scope, scan, then drill into the largest folders."));
    subtitle->setObjectName(QStringLiteral("pageSubtitle"));
    subtitle->setWordWrap(true);
    layout->addWidget(subtitle);

    auto* toolbar = makeCard();
    auto* toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(14, 12, 14, 12);
    toolbarLayout->setSpacing(10);

    toolbarLayout->addWidget(new QLabel(tr("Scope")));

    m_volumeCombo = new QComboBox();
    m_volumeCombo->setMinimumWidth(280);
    m_volumeCombo->setMaximumWidth(430);
    m_volumeCombo->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    toolbarLayout->addWidget(m_volumeCombo);

    m_pathEdit = new QLineEdit();
    m_pathEdit->setPlaceholderText(tr("/path/to/analyze"));
    m_pathEdit->setMinimumWidth(150);
    toolbarLayout->addWidget(m_pathEdit, 1);

    m_sameFileSystem = new QCheckBox(tr("Same filesystem"));
    m_sameFileSystem->setChecked(true);
    toolbarLayout->addWidget(m_sameFileSystem);

    m_cancelButton = new QPushButton(tr("Cancel"));
    m_cancelButton->setObjectName(QStringLiteral("ghostButton"));
    m_cancelButton->setEnabled(false);
    toolbarLayout->addWidget(m_cancelButton);

    m_explainButton = new QPushButton(tr("Explain with AI"));
    m_explainButton->setObjectName(QStringLiteral("ghostButton"));
    m_explainButton->setEnabled(false);
    toolbarLayout->addWidget(m_explainButton);

    m_scanButton = new QPushButton(tr("Scan"));
    m_scanButton->setObjectName(QStringLiteral("primaryButton"));
    m_scanButton->setDefault(true);
    toolbarLayout->addWidget(m_scanButton);

    layout->addWidget(toolbar);

    auto* historyBar = makeCard();
    auto* historyLayout = new QHBoxLayout(historyBar);
    historyLayout->setContentsMargins(14, 8, 14, 8);
    historyLayout->setSpacing(8);
    historyLayout->addWidget(new QLabel(tr("History")));
    m_historyCombo = new QComboBox();
    m_historyCombo->setMinimumWidth(280);
    m_historyCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_historyCombo->addItem(tr("No scans yet"), -1);
    historyLayout->addWidget(m_historyCombo, 1);

    m_exportJson = new QPushButton(tr("Export JSON"));
    m_exportJson->setObjectName(QStringLiteral("ghostButton"));
    m_exportJson->setEnabled(false);
    historyLayout->addWidget(m_exportJson);

    m_exportMarkdown = new QPushButton(tr("Export Markdown"));
    m_exportMarkdown->setObjectName(QStringLiteral("ghostButton"));
    m_exportMarkdown->setEnabled(false);
    historyLayout->addWidget(m_exportMarkdown);
    layout->addWidget(historyBar);

    m_message = new QLabel();
    m_message->setObjectName(QStringLiteral("messageBar"));
    m_message->setWordWrap(true);
    m_message->hide();
    layout->addWidget(m_message);

    auto* splitter = new QSplitter(Qt::Horizontal);
    splitter->setChildrenCollapsible(false);

    auto* listCard = makeCard();
    auto* listLayout = new QVBoxLayout(listCard);
    listLayout->setContentsMargins(12, 12, 12, 12);
    listLayout->setSpacing(8);
    auto* listTitle = new QLabel(tr("Largest folders"));
    listTitle->setObjectName(QStringLiteral("sectionTitle"));
    listLayout->addWidget(listTitle);

    m_tree = new QTreeView();
    m_model = new QStandardItemModel(this);
    m_model->setHorizontalHeaderLabels({tr("Name"), tr("Size"), tr("Files"), tr("Type")});
    m_tree->setModel(m_model);
    m_tree->setAlternatingRowColors(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    m_tree->header()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tree->header()->resizeSection(1, 74);
    m_tree->header()->resizeSection(2, 60);
    m_tree->setColumnHidden(3, true);
    listLayout->addWidget(m_tree, 1);

    auto* visualCard = makeCard();
    auto* visualLayout = new QVBoxLayout(visualCard);
    visualLayout->setContentsMargins(12, 12, 12, 12);
    visualLayout->setSpacing(8);

    auto* visualHeader = new QHBoxLayout();
    auto* visualTitle = new QLabel(tr("Disk map"));
    visualTitle->setObjectName(QStringLiteral("sectionTitle"));
    visualHeader->addWidget(visualTitle);
    visualHeader->addStretch(1);
    visualHeader->addWidget(new QLabel(tr("View")));
    m_viewCombo = new QComboBox();
    m_viewCombo->addItem(tr("Treemap"));
    m_viewCombo->addItem(tr("Sunburst"));
    visualHeader->addWidget(m_viewCombo);
    visualLayout->addLayout(visualHeader);

    auto* crumbRow = new QHBoxLayout();
    crumbRow->setSpacing(6);
    m_upButton = new QPushButton(tr("Up"));
    m_upButton->setObjectName(QStringLiteral("ghostButton"));
    m_upButton->setEnabled(false);
    crumbRow->addWidget(m_upButton);
    m_breadcrumb = new QLabel(tr("No scan"));
    m_breadcrumb->setObjectName(QStringLiteral("muted"));
    m_breadcrumb->setTextFormat(Qt::RichText);
    m_breadcrumb->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    m_breadcrumb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    crumbRow->addWidget(m_breadcrumb, 1);
    m_resetButton = new QPushButton(tr("Reset"));
    m_resetButton->setObjectName(QStringLiteral("ghostButton"));
    m_resetButton->setEnabled(false);
    crumbRow->addWidget(m_resetButton);
    visualLayout->addLayout(crumbRow);

    m_chartStack = new QStackedWidget();
    m_treemap = new TreemapView(m_systemUtils, m_chartStack);
    m_sunburst = new SunburstView(m_systemUtils, m_chartStack);
    m_chartStack->addWidget(m_treemap);
    m_chartStack->addWidget(m_sunburst);
    visualLayout->addWidget(m_chartStack, 1);

    m_coverage = new QLabel(tr("Coverage information appears after a scan."));
    m_coverage->setObjectName(QStringLiteral("muted"));
    m_coverage->setWordWrap(true);
    visualLayout->addWidget(m_coverage);

    splitter->addWidget(listCard);
    splitter->addWidget(visualCard);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 4);
    layout->addWidget(splitter, 1);

    m_summary = new QLabel(tr("Ready. Backend: %1")
                               .arg(QString::fromUtf8(m_scanner->backendName().data(),
                                                      static_cast<int>(m_scanner->backendName().size()))));
    m_summary->setObjectName(QStringLiteral("muted"));
    layout->addWidget(m_summary);

    m_uiTimer = new QTimer(this);
    m_uiTimer->setInterval(200);
    connect(m_uiTimer, &QTimer::timeout, this, &AnalysisPage::updateLiveSummary);

    connect(m_volumeCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        const QString mount = m_volumeCombo->itemData(index).toString();
        if (!mount.isEmpty()) {
            m_pathEdit->setText(mount);
        }
    });
    connect(m_scanButton, &QPushButton::clicked, this, &AnalysisPage::startScan);
    connect(m_cancelButton, &QPushButton::clicked, this, &AnalysisPage::cancelScan);
    connect(m_pathEdit, &QLineEdit::returnPressed, this, &AnalysisPage::startScan);
    connect(m_pathEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        m_scanButton->setEnabled(!text.trimmed().isEmpty() && !m_scanFuture.isRunning());
    });

    connect(m_tree->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex&, const QModelIndex&) { onTreeSelectionChanged(); });
    connect(m_treemap, &TreemapView::nodeSelected, this, &AnalysisPage::onChartSelection);
    connect(m_sunburst, &SunburstView::nodeSelected, this, &AnalysisPage::onChartSelection);
    connect(m_treemap, &TreemapView::zoomChanged, this, &AnalysisPage::onZoomChanged);
    connect(m_sunburst, &SunburstView::zoomChanged, this, &AnalysisPage::onZoomChanged);
    connect(m_viewCombo, &QComboBox::currentIndexChanged, this, &AnalysisPage::onViewChanged);
    connect(m_upButton, &QPushButton::clicked, this, &AnalysisPage::zoomUp);
    connect(m_resetButton, &QPushButton::clicked, this, &AnalysisPage::resetZoom);
    connect(m_breadcrumb, &QLabel::linkActivated, this, &AnalysisPage::onBreadcrumbActivated);
    connect(m_historyCombo, &QComboBox::currentIndexChanged, this, &AnalysisPage::onHistoryChanged);
    connect(m_explainButton, &QPushButton::clicked, this, &AnalysisPage::explainSelected);
    connect(m_exportJson, &QPushButton::clicked, this, &AnalysisPage::exportJson);
    connect(m_exportMarkdown, &QPushButton::clicked, this, &AnalysisPage::exportMarkdown);

    refreshVolumes();
}

AnalysisPage::~AnalysisPage() {
    if (m_scanFuture.isRunning()) {
        if (m_scanner != nullptr) {
            m_scanner->requestCancel();
        }
        m_scanFuture.waitForFinished();
    }
}

void AnalysisPage::refreshVolumes() {
    m_volumeCombo->blockSignals(true);
    m_volumeCombo->clear();

    const std::vector<VolumeInfo> volumes = m_systemUtils->volumes();
    for (const VolumeInfo& volume : volumes) {
        m_volumeCombo->addItem(volumeLabel(volume), fromPath(volume.mountPoint));
    }

    if (volumes.empty()) {
        m_volumeCombo->addItem(tr("Home"), fromPath(m_systemUtils->homeDirectory()));
    }

    const auto rootIndex = [&volumes]() {
        for (std::size_t i = 0; i < volumes.size(); ++i) {
            if (volumes[i].isRootVolume) {
                return static_cast<int>(i);
            }
        }
        return 0;
    }();
    m_volumeCombo->setCurrentIndex(rootIndex);
    m_volumeCombo->blockSignals(false);

    if (m_pathEdit->text().isEmpty()) {
        m_pathEdit->setText(m_volumeCombo->itemData(rootIndex).toString());
    }
}

void AnalysisPage::startScan() {
    if (m_scanFuture.isRunning()) {
        return;
    }
    const QString scope = m_pathEdit->text().trimmed();
    if (scope.isEmpty()) {
        showMessage(tr("Choose a folder or volume to analyze first."));
        return;
    }

    hideMessage();
    emit scanStarted();

    ScanOptions options;
    options.root = toPath(scope);
    options.stayOnOneFileSystem = m_sameFileSystem->isChecked();

    m_scanButton->setEnabled(false);
    m_cancelButton->setEnabled(true);
    m_treeRows = 0;
    m_model->removeRows(0, m_model->rowCount());
    m_itemByNode.clear();
    m_parentByNode.clear();
    m_crumbNodes.clear();
    m_result.reset();
    m_treemap->setRoot(nullptr);
    m_sunburst->setRoot(nullptr);
    m_breadcrumb->setText(tr("Scanning…"));
    m_upButton->setEnabled(false);
    m_resetButton->setEnabled(false);
    updateExportButtons();
    m_coverage->setText(tr("Coverage information appears after a scan."));

    m_bridge = std::make_shared<ScanBridge>();
    connect(m_bridge.get(), &ScanBridge::progressChanged, this, &AnalysisPage::onProgress);
    connect(m_bridge.get(), &ScanBridge::finished, this, &AnalysisPage::onFinished);

    m_scanClock.start();
    m_uiTimer->start();
    updateLiveSummary();
    m_summary->setText(tr("Scanning %1 …").arg(scope));

    IDiskScanner* scanner = m_scanner;
    std::shared_ptr<ScanBridge> bridge = m_bridge;
    m_scanFuture = QtConcurrent::run([scanner, bridge, options] {
        auto result = std::make_shared<ScanResult>(scanner->scan(
            options, [bridge](const ScanProgress& progress) {
                QMetaObject::invokeMethod(
                    bridge.get(),
                    [bridge, progress] { bridge->publishProgress(progress); },
                    Qt::QueuedConnection);
            }, {}));
        std::shared_ptr<const ScanResult> immutable = std::move(result);
        QMetaObject::invokeMethod(
            bridge.get(),
            [bridge, immutable] { bridge->publishResult(immutable); },
            Qt::QueuedConnection);
    });
}

void AnalysisPage::updateLiveSummary() {
    if (!m_bridge) {
        return;
    }
    const ScanProgress& progress = m_bridge->progress();
    QString text = tr("%1 · %2 entries · %3 · %4 ms")
                       .arg(QString::fromUtf8(scanPhaseName(progress.phase).data(),
                                              static_cast<int>(scanPhaseName(progress.phase).size())),
                            QString::number(progress.entriesVisited), bytesText(progress.bytesDiscovered),
                            QString::number(m_scanClock.elapsed()));
    if (!progress.currentPath.empty()) {
        text += QStringLiteral(" · ") + shortPath(progress.currentPath);
    }
    m_summary->setText(text);
}

void AnalysisPage::onProgress() {
    updateLiveSummary();
}

void AnalysisPage::onFinished() {
    m_uiTimer->stop();
    m_cancelButton->setEnabled(false);
    m_scanButton->setEnabled(!m_pathEdit->text().trimmed().isEmpty());
    const std::shared_ptr<const ScanResult> result = m_bridge ? m_bridge->result() : nullptr;

    if (!result) {
        showMessage(tr("The scanner returned no result."));
        emit scanFinished(false);
        return;
    }

    m_result = result;
    if (!result->error.empty()) {
        showMessage(tr("%1: %2")
                        .arg(QString::fromStdString(result->error.code),
                             QString::fromStdString(result->error.message)));
        m_summary->setText(result->cancelled ? tr("Scan cancelled.") : tr("Scan did not complete."));
        m_treemap->setRoot(nullptr);
        m_sunburst->setRoot(nullptr);
        m_coverage->setText(tr("No measurements to show."));
        m_breadcrumb->setText(tr("No scan"));
        updateExportButtons();
        if (m_store) {
            m_store->setResult(result);
        }
        if (m_historyLog != nullptr) {
            rivadisk::HistoryEntry entry;
            entry.action = HistoryAction::Scan;
            entry.title = "Space analysis";
            entry.detail = result->error.code + ": " + result->error.message;
            entry.path = result->root;
            entry.bytes = result->tree.allocatedSize;
            entry.files = result->tree.fileCount;
            entry.ok = false;
            (void)m_historyLog->append(entry);
        }
        emit scanFinished(false);
        return;
    }

    displayResult(result);
    if (m_historyLog != nullptr) {
        rivadisk::HistoryEntry entry;
        entry.action = HistoryAction::Scan;
        entry.title = "Space analysis";
        entry.detail = result->cancelled ? "Scan cancelled" : "Scan completed";
        entry.path = result->root;
        entry.bytes = result->tree.allocatedSize;
        entry.files = result->tree.fileCount;
        entry.ok = result->ok && !result->cancelled;
        (void)m_historyLog->append(entry);
    }
    if (result->tree.fileCount > 0 || !result->tree.children.empty()) {
        addHistoryEntry(result);
    }
    emit scanFinished(result->ok && !result->cancelled);
}

void AnalysisPage::displayResult(const std::shared_ptr<const ScanResult>& result) {
    m_result = result;
    if (!result) {
        m_model->removeRows(0, m_model->rowCount());
        m_itemByNode.clear();
        m_parentByNode.clear();
        m_crumbNodes.clear();
        m_treemap->setRoot(nullptr);
        m_sunburst->setRoot(nullptr);
        m_breadcrumb->setText(tr("No scan"));
        m_upButton->setEnabled(false);
        m_resetButton->setEnabled(false);
        updateExportButtons();
        return;
    }

    m_treeRows = 0;
    m_model->removeRows(0, m_model->rowCount());
    m_itemByNode.clear();
    m_parentByNode.clear();
    populateTree();

    const FileNode* root = &result->tree;
    m_treemap->setRoot(root);
    m_sunburst->setRoot(root);
    updateBreadcrumb(root);
    updateExportButtons();

    if (m_store) {
        m_store->setResult(result);
    }

    if (!result->error.empty()) {
        showMessage(tr("%1: %2")
                        .arg(QString::fromStdString(result->error.code),
                             QString::fromStdString(result->error.message)));
        m_summary->setText(tr("Scan did not complete."));
        m_coverage->setText(tr("No measurements to show."));
        return;
    }

    if (result->cancelled) {
        m_summary->setText(tr("Scan cancelled after %1 ms · %2 entries · %3")
                               .arg(QString::number(result->elapsed.count()),
                                    QString::number(result->entriesVisited),
                                    bytesText(result->tree.allocatedSize)));
        const ScanCoverage& coverage = result->coverage;
        m_coverage->setText(
            tr("Partial coverage: %1 items omitted (permission denied %2, read errors %3, "
               "excluded %4, links/mounts %5, other %6).")
                .arg(QString::number(coverage.omitted()), QString::number(coverage.permissionDenied),
                     QString::number(coverage.readErrors), QString::number(coverage.excluded),
                     QString::number(coverage.linksAndMounts), QString::number(coverage.other)));
        hideMessage();
        return;
    }

    m_summary->setText(tr("%1 on disk · %2 files · %3 folders · %4 ms")
                           .arg(bytesText(result->tree.allocatedSize),
                                QString::number(result->tree.fileCount),
                                QString::number(result->directoriesVisited),
                                QString::number(result->elapsed.count())));

    const ScanCoverage& coverage = result->coverage;
    if (coverage.omitted() == 0) {
        m_coverage->setText(tr("Coverage: complete. %1 entries in %2 ms.")
                                .arg(QString::number(result->entriesVisited),
                                     QString::number(result->elapsed.count())));
    } else {
        m_coverage->setText(
            tr("Coverage: %1 items omitted (permission denied %2, read errors %3, excluded %4, "
               "links/mounts %5, other %6). %7 entries in %8 ms.")
                .arg(QString::number(coverage.omitted()), QString::number(coverage.permissionDenied),
                     QString::number(coverage.readErrors), QString::number(coverage.excluded),
                     QString::number(coverage.linksAndMounts), QString::number(coverage.other),
                     QString::number(result->entriesVisited),
                     QString::number(result->elapsed.count())));
    }
    hideMessage();
}

void AnalysisPage::cancelScan() {
    if (m_scanner != nullptr && m_scanFuture.isRunning()) {
        m_scanner->requestCancel();
        m_cancelButton->setEnabled(false);
        m_summary->setText(tr("Cancelling…"));
    }
}

void AnalysisPage::populateTree() {
    if (!m_result) {
        return;
    }
    appendNode(m_result->tree, m_model->invisibleRootItem(), nullptr);
    m_tree->expandToDepth(0);
}

void AnalysisPage::appendNode(const FileNode& node, QStandardItem* parentRow,
                              const FileNode* parentNode) {
    if (m_treeRows >= static_cast<std::size_t>(kMaxTreeRows)) {
        return;
    }
    ++m_treeRows;

    auto* nameItem = new QStandardItem(QString::fromStdString(node.name));
    nameItem->setEditable(false);
    nameItem->setToolTip(fromPath(node.path));
    nameItem->setData(QVariant::fromValue<quintptr>(reinterpret_cast<quintptr>(&node)),
                      Qt::UserRole);

    auto* sizeItem = new QStandardItem(bytesText(node.allocatedSize));
    sizeItem->setEditable(false);
    sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);

    auto* filesItem = new QStandardItem(QString::number(node.fileCount));
    filesItem->setEditable(false);
    filesItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);

    auto* kindItem = new QStandardItem(QString::fromUtf8(fileKindName(node.kind).data(),
                                                         static_cast<int>(fileKindName(node.kind).size())));
    kindItem->setEditable(false);

    parentRow->appendRow({nameItem, sizeItem, filesItem, kindItem});
    m_itemByNode.insert(&node, nameItem);
    if (parentNode != nullptr) {
        m_parentByNode.insert(&node, parentNode);
    }

    for (const FileNode& child : node.children) {
        if (child.isDirectory()) {
            appendNode(child, nameItem, &node);
        }
    }
}

std::vector<const FileNode*> AnalysisPage::pathTo(const FileNode* node) const {
    std::vector<const FileNode*> path;
    if (!m_result || node == nullptr) {
        return path;
    }
    const FileNode* cursor = node;
    while (cursor != nullptr) {
        path.push_back(cursor);
        if (cursor == &m_result->tree) {
            break;
        }
        cursor = m_parentByNode.value(cursor, nullptr);
    }
    if (path.empty() || path.back() != &m_result->tree) {
        return {&m_result->tree};
    }
    std::reverse(path.begin(), path.end());
    return path;
}

const FileNode* AnalysisPage::parentOf(const FileNode* node) const {
    if (!m_result || node == nullptr || node == &m_result->tree) {
        return nullptr;
    }
    return m_parentByNode.value(node, nullptr);
}

void AnalysisPage::updateBreadcrumb(const FileNode* root) {
    m_crumbNodes = pathTo(root);
    if (m_crumbNodes.empty()) {
        m_breadcrumb->setText(tr("No scan"));
        m_upButton->setEnabled(false);
        m_resetButton->setEnabled(false);
        return;
    }

    QString html;
    for (std::size_t i = 0; i < m_crumbNodes.size(); ++i) {
        if (i > 0) {
            html += QStringLiteral(" <span style=\"color:#5c6678\">›</span> ");
        }
        QString name = QString::fromStdString(m_crumbNodes[i]->name);
        if (name.isEmpty()) {
            name = QStringLiteral("/");
        }
        html += QStringLiteral("<a href=\"%1\" style=\"color:#cbd5e1;text-decoration:none\">%2</a>")
                    .arg(QString::number(i), name.toHtmlEscaped());
    }
    m_breadcrumb->setText(html);
    const bool canGoUp = m_crumbNodes.size() > 1;
    m_upButton->setEnabled(canGoUp);
    m_resetButton->setEnabled(canGoUp);
}

void AnalysisPage::onBreadcrumbActivated(const QString& link) {
    bool ok = false;
    const int index = link.toInt(&ok);
    if (!ok || index < 0 || static_cast<std::size_t>(index) >= m_crumbNodes.size()) {
        return;
    }
    setZoomBoth(m_crumbNodes[static_cast<std::size_t>(index)]);
}

void AnalysisPage::setZoomBoth(const FileNode* root) {
    if (root == nullptr) {
        return;
    }
    m_treemap->setZoomRoot(root);
    m_sunburst->setZoomRoot(root);
    updateBreadcrumb(root);
    selectTreeItem(root);
}

void AnalysisPage::zoomUp() {
    if (!m_result) {
        return;
    }
    const FileNode* current = m_viewCombo->currentIndex() == 0 ? m_treemap->currentRoot()
                                                               : m_sunburst->currentRoot();
    if (const FileNode* parent = parentOf(current); parent != nullptr) {
        setZoomBoth(parent);
    }
}

void AnalysisPage::resetZoom() {
    if (m_result) {
        setZoomBoth(&m_result->tree);
    }
}

void AnalysisPage::onZoomChanged(const FileNode* node) {
    if (node == nullptr) {
        return;
    }
    m_treemap->setZoomRoot(node);
    m_sunburst->setZoomRoot(node);
    updateBreadcrumb(node);
    selectTreeItem(node);
}

void AnalysisPage::explainSelected() {
    if (m_selectedNode == nullptr) return;
    AiExplainContext context;
    context.path = fromPath(m_selectedNode->path);
    context.name = QString::fromStdString(m_selectedNode->name);
    context.directory = m_selectedNode->isDirectory();
    context.bytes = m_selectedNode->allocatedSize;
    context.files = m_selectedNode->fileCount;
    context.source = QStringLiteral("space-analysis");
    emit explainRequested(context);
}

void AnalysisPage::onViewChanged(int index) {
    if (m_chartStack != nullptr) {
        m_chartStack->setCurrentIndex(index == 1 ? 1 : 0);
    }
}

void AnalysisPage::onTreeSelectionChanged() {
    if (m_syncingSelection || !m_result) {
        return;
    }
    const QModelIndex current = m_tree->currentIndex();
    if (!current.isValid()) {
        m_selectedNode = nullptr;
        if (m_explainButton != nullptr) m_explainButton->setEnabled(false);
        m_treemap->selectNode(nullptr);
        m_sunburst->selectNode(nullptr);
        return;
    }
    const QStandardItem* item = m_model->itemFromIndex(current.siblingAtColumn(0));
    if (item == nullptr) {
        return;
    }
    const quintptr raw = item->data(Qt::UserRole).value<quintptr>();
    const auto* node = reinterpret_cast<const FileNode*>(raw);
    m_selectedNode = node;
    if (m_explainButton != nullptr) m_explainButton->setEnabled(node != nullptr);
    m_treemap->selectNode(node);
    m_sunburst->selectNode(node);
}

void AnalysisPage::onChartSelection(const FileNode* node) {
    m_selectedNode = node;
    if (m_explainButton != nullptr) m_explainButton->setEnabled(node != nullptr);
    m_treemap->selectNode(node);
    m_sunburst->selectNode(node);
    if (node != nullptr && node->isDirectory()) {
        selectTreeItem(node);
    } else {
        m_syncingSelection = true;
        m_tree->clearSelection();
        m_tree->setCurrentIndex(QModelIndex());
        m_syncingSelection = false;
    }
}

void AnalysisPage::selectTreeItem(const FileNode* node) {
    m_selectedNode = node;
    if (m_explainButton != nullptr) m_explainButton->setEnabled(node != nullptr);
    const auto it = m_itemByNode.constFind(node);
    if (it == m_itemByNode.constEnd()) {
        return;
    }
    m_syncingSelection = true;
    m_tree->setCurrentIndex(it.value()->index());
    m_tree->scrollTo(it.value()->index(), QAbstractItemView::EnsureVisible);
    m_syncingSelection = false;
}

void AnalysisPage::onHistoryChanged(int index) {
    if (m_loadingHistory) {
        return;
    }
    const int historyIndex = m_historyCombo->itemData(index).toInt();
    if (historyIndex < 0 || static_cast<std::size_t>(historyIndex) >= m_history.size()) {
        return;
    }
    displayResult(m_history[static_cast<std::size_t>(historyIndex)].result);
}

void AnalysisPage::addHistoryEntry(const std::shared_ptr<const ScanResult>& result) {
    if (!result) {
        return;
    }
    HistoryEntry entry;
    entry.result = result;
    entry.label = tr("%1 · %2 · %3")
                      .arg(shortPath(result->root), bytesText(result->tree.allocatedSize),
                           QTime::currentTime().toString(QStringLiteral("HH:mm:ss")));
    if (result->cancelled) {
        entry.label.prepend(tr("Partial · "));
    }
    m_history.insert(m_history.begin(), std::move(entry));
    if (m_history.size() > static_cast<std::size_t>(kMaxHistory)) {
        m_history.resize(static_cast<std::size_t>(kMaxHistory));
    }
    rebuildHistoryCombo();
}

void AnalysisPage::rebuildHistoryCombo() {
    m_loadingHistory = true;
    const QSignalBlocker blocker(m_historyCombo);
    m_historyCombo->clear();
    if (m_history.empty()) {
        m_historyCombo->addItem(tr("No scans yet"), -1);
    } else {
        for (std::size_t i = 0; i < m_history.size(); ++i) {
            m_historyCombo->addItem(m_history[i].label, static_cast<int>(i));
        }
        m_historyCombo->setCurrentIndex(0);
    }
    m_loadingHistory = false;
}

void AnalysisPage::updateExportButtons() {
    const bool hasResult = m_result != nullptr;
    m_exportJson->setEnabled(hasResult);
    m_exportMarkdown->setEnabled(hasResult);
}

void AnalysisPage::exportJson() {
    if (!m_result) {
        return;
    }
    QString suggested = QStringLiteral("rivadisk-scan.json");
    if (!m_result->root.empty()) {
        const QString name = fromPath(m_result->root.filename());
        if (!name.isEmpty()) {
            suggested = QStringLiteral("rivadisk-%1.json").arg(name);
        }
    }
    QString path = QFileDialog::getSaveFileName(
        this, tr("Export scan as JSON"), QDir::home().filePath(suggested),
        tr("JSON files (*.json);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    if (QFileInfo(path).suffix().isEmpty()) {
        path += QStringLiteral(".json");
    }
    ScanExportOptions options;
    options.topDirectories = 20;
    options.largeFiles = 100;
    options.largeFileMinSize = 1;
    const ScanExportResult exported = exportScanJson(*m_result, toPath(path), options);
    if (!exported.ok) {
        showMessage(tr("Export failed: %1").arg(QString::fromStdString(exported.error)));
    } else {
        showMessage(tr("Exported JSON to %1").arg(fromPath(toPath(path))));
    }
}

void AnalysisPage::exportMarkdown() {
    if (!m_result) {
        return;
    }
    QString suggested = QStringLiteral("rivadisk-scan.md");
    if (!m_result->root.empty()) {
        const QString name = fromPath(m_result->root.filename());
        if (!name.isEmpty()) {
            suggested = QStringLiteral("rivadisk-%1.md").arg(name);
        }
    }
    QString path = QFileDialog::getSaveFileName(
        this, tr("Export scan as Markdown"), QDir::home().filePath(suggested),
        tr("Markdown files (*.md);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    if (QFileInfo(path).suffix().isEmpty()) {
        path += QStringLiteral(".md");
    }
    ScanExportOptions options;
    options.topDirectories = 20;
    options.largeFiles = 100;
    options.largeFileMinSize = 1;
    const ScanExportResult exported = exportScanMarkdown(*m_result, toPath(path), options);
    if (!exported.ok) {
        showMessage(tr("Export failed: %1").arg(QString::fromStdString(exported.error)));
    } else {
        showMessage(tr("Exported Markdown to %1").arg(fromPath(toPath(path))));
    }
}

void AnalysisPage::showMessage(const QString& text) {
    m_message->setText(text);
    m_message->show();
}

void AnalysisPage::hideMessage() {
    m_message->clear();
    m_message->hide();
}

}  // namespace rivadisk::ui
