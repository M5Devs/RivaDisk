// RivaDisk - GPLv3 - see LICENSE

#include "ui/AnalysisPage.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSplitter>
#include <QStandardItemModel>
#include <QTreeView>
#include <QVBoxLayout>

#include <utility>

#include "core/Formatting.hpp"
#include "ui/PathConversions.hpp"
#include "ui/TreemapView.hpp"

namespace rivadisk::ui {
namespace {

constexpr int kMaxTreeRows = 20000;

QString bytesText(ByteCount bytes) {
    return QString::fromStdString(formatByteCount(bytes));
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

AnalysisPage::AnalysisPage(IDiskScanner* scanner, ISystemUtils* systemUtils, QWidget* parent)
    : QWidget(parent), m_scanner(scanner), m_systemUtils(systemUtils) {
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
    m_volumeCombo->setMinimumWidth(300);
    m_volumeCombo->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    toolbarLayout->addWidget(m_volumeCombo);

    m_pathEdit = new QLineEdit();
    m_pathEdit->setPlaceholderText(tr("/path/to/analyze"));
    toolbarLayout->addWidget(m_pathEdit, 1);

    m_sameFileSystem = new QCheckBox(tr("Same filesystem"));
    m_sameFileSystem->setChecked(true);
    toolbarLayout->addWidget(m_sameFileSystem);

    m_cancelButton = new QPushButton(tr("Cancel"));
    m_cancelButton->setObjectName(QStringLiteral("ghostButton"));
    m_cancelButton->setEnabled(false);
    toolbarLayout->addWidget(m_cancelButton);

    m_scanButton = new QPushButton(tr("Scan"));
    m_scanButton->setObjectName(QStringLiteral("primaryButton"));
    m_scanButton->setDefault(true);
    toolbarLayout->addWidget(m_scanButton);

    layout->addWidget(toolbar);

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
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    listLayout->addWidget(m_tree, 1);

    auto* visualCard = makeCard();
    auto* visualLayout = new QVBoxLayout(visualCard);
    visualLayout->setContentsMargins(12, 12, 12, 12);
    visualLayout->setSpacing(8);
    auto* visualTitle = new QLabel(tr("Treemap"));
    visualTitle->setObjectName(QStringLiteral("sectionTitle"));
    visualLayout->addWidget(visualTitle);

    m_treemap = new TreemapView();
    visualLayout->addWidget(m_treemap, 1);

    m_coverage = new QLabel(tr("Coverage information appears after a scan."));
    m_coverage->setObjectName(QStringLiteral("muted"));
    m_coverage->setWordWrap(true);
    visualLayout->addWidget(m_coverage);

    splitter->addWidget(listCard);
    splitter->addWidget(visualCard);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 4);
    layout->addWidget(splitter, 1);

    m_summary = new QLabel(tr("Ready. Backend: %1")
                               .arg(QString::fromUtf8(m_scanner->backendName().data(),
                                                      static_cast<int>(m_scanner->backendName().size()))));
    m_summary->setObjectName(QStringLiteral("muted"));
    layout->addWidget(m_summary);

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
        m_scanButton->setEnabled(!text.trimmed().isEmpty());
    });

    refreshVolumes();
}

void AnalysisPage::refreshVolumes() {
    m_volumeCombo->blockSignals(true);
    m_volumeCombo->clear();

    const std::vector<VolumeInfo> volumes = m_systemUtils->volumes();
    for (const VolumeInfo& volume : volumes) {
        m_volumeCombo->addItem(volumeLabel(volume), fromPath(volume.mountPoint));
    }

    if (volumes.empty()) {
        // No mount table (containers, unusual kernels): fall back to the user's
        // home so the page is still usable.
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
    const QString scope = m_pathEdit->text().trimmed();
    if (scope.isEmpty()) {
        showMessage(tr("Choose a folder or volume to analyze first."));
        return;
    }

    hideMessage();
    emit scanStarted();

    m_scanButton->setEnabled(false);
    m_cancelButton->setEnabled(true);
    m_summary->setText(tr("Scanning %1 …").arg(scope));

    ScanOptions options;
    options.root = toPath(scope);
    options.stayOnOneFileSystem = m_sameFileSystem->isChecked();

    const auto progress = [this](const ScanProgress& event) {
        QString text = tr("%1 · %2 entries · %3")
                           .arg(QString::fromUtf8(scanPhaseName(event.phase).data(),
                                                 static_cast<int>(scanPhaseName(event.phase).size())),
                                QString::number(event.entriesVisited), bytesText(event.bytesDiscovered));
        if (!event.currentPath.empty()) {
            text += QStringLiteral(" · ") + fromPath(event.currentPath);
        }
        m_summary->setText(text);
    };

    // TODO(M2): run on QThreadPool; the contract already supports cancellation
    // and progress from a non-GUI thread.
    m_result = m_scanner->scan(options, progress);

    m_cancelButton->setEnabled(false);
    m_scanButton->setEnabled(true);

    if (!m_result.error.empty()) {
        showMessage(tr("%1: %2")
                        .arg(QString::fromStdString(m_result.error.code),
                             QString::fromStdString(m_result.error.message)));
        m_summary->setText(m_result.cancelled ? tr("Scan cancelled.") : tr("Scan did not complete."));
        m_treemap->setRoot(nullptr);
        m_coverage->setText(tr("No measurements to show."));
        emit scanFinished(false);
        return;
    }

    populateTree();
    m_treemap->setRoot(&m_result.tree);

    const QString elapsed = QString::number(m_result.elapsed.count());
    m_summary->setText(tr("%1 in %2 files · %3 folders · %4 ms")
                           .arg(bytesText(m_result.tree.allocatedSize),
                                QString::number(m_result.tree.fileCount),
                                QString::number(m_result.tree.nodeCount() - 1), elapsed));

    const ScanCoverage& coverage = m_result.coverage;
    if (coverage.omitted() == 0) {
        m_coverage->setText(tr("Coverage: complete."));
    } else {
        m_coverage->setText(
            tr("Coverage: %1 items omitted (permission denied %2, read errors %3, excluded %4, "
               "links/mounts %5, other %6).")
                .arg(QString::number(coverage.omitted()), QString::number(coverage.permissionDenied),
                     QString::number(coverage.readErrors), QString::number(coverage.excluded),
                     QString::number(coverage.linksAndMounts), QString::number(coverage.other)));
    }

    emit scanFinished(true);
}

void AnalysisPage::cancelScan() {
    if (m_scanner != nullptr) {
        m_scanner->requestCancel();
        m_summary->setText(tr("Cancelling…"));
    }
}

void AnalysisPage::populateTree() {
    m_model->removeRows(0, m_model->rowCount());
    m_treeRows = 0;
    appendNode(m_result.tree, m_model->invisibleRootItem());
    m_tree->expandToDepth(0);
}

void AnalysisPage::appendNode(const FileNode& node, QStandardItem* parentRow) {
    if (m_treeRows >= static_cast<std::size_t>(kMaxTreeRows)) {
        return;
    }
    ++m_treeRows;

    auto* nameItem = new QStandardItem(QString::fromStdString(node.name));
    nameItem->setEditable(false);
    nameItem->setToolTip(fromPath(node.path));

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

    for (const FileNode& child : node.children) {
        if (child.isDirectory()) {
            appendNode(child, nameItem);
        }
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
