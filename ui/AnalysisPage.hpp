// RivaDisk - GPLv3 - see LICENSE
// Space analysis page: scope selection, background scan, live progress, cancel,
// folder tree, treemap/sunburst drill-down, scan history and exports.

#pragma once

#include <QElapsedTimer>
#include <QFuture>
#include <QHash>
#include <QObject>
#include <QWidget>

#include <cstddef>
#include <memory>
#include <vector>

#include "core/IDiskScanner.hpp"
#include "core/ISystemUtils.hpp"
#include "ui/AiExplainer.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QStandardItem;
class QStandardItemModel;
class QTimer;
class QTreeView;

namespace rivadisk {
class HistoryLog;
}

namespace rivadisk::ui {

class ScanStore;
class SunburstView;
class TreemapView;

/// Lives in the GUI thread; the worker publishes into it through queued
/// lambdas so no ScanResult is ever copied across threads.
class ScanBridge final : public QObject {
    Q_OBJECT

public:
    void publishProgress(const ScanProgress& progress);
    void publishResult(std::shared_ptr<const ScanResult> result);

    [[nodiscard]] const ScanProgress& progress() const { return m_progress; }
    [[nodiscard]] const std::shared_ptr<const ScanResult>& result() const { return m_result; }

signals:
    void progressChanged();
    void finished();

private:
    ScanProgress m_progress;
    std::shared_ptr<const ScanResult> m_result;
};

class AnalysisPage final : public QWidget {
    Q_OBJECT

public:
    AnalysisPage(IDiskScanner* scanner, ISystemUtils* systemUtils, ScanStore* store = nullptr,
                 QWidget* parent = nullptr);
    ~AnalysisPage() override;

    void setHistoryLog(rivadisk::HistoryLog* history) { m_historyLog = history; }

public slots:
    void refreshVolumes();
    void startScan();

signals:
    void scanStarted();
    void scanFinished(bool ok);
    void explainRequested(const rivadisk::ui::AiExplainContext& context);

private slots:
    void onProgress();
    void onFinished();
    void onTreeSelectionChanged();
    void onChartSelection(const rivadisk::FileNode* node);
    void onZoomChanged(const rivadisk::FileNode* node);
    void onViewChanged(int index);
    void onHistoryChanged(int index);
    void onBreadcrumbActivated(const QString& link);
    void zoomUp();
    void resetZoom();
    void exportJson();
    void exportMarkdown();
    void explainSelected();

private:
    struct HistoryEntry {
        std::shared_ptr<const ScanResult> result;
        QString label;
    };

    void cancelScan();
    void updateLiveSummary();
    void displayResult(const std::shared_ptr<const ScanResult>& result);
    void populateTree();
    void appendNode(const FileNode& node, QStandardItem* parentRow, const FileNode* parentNode);
    void updateBreadcrumb(const FileNode* root);
    void setZoomBoth(const FileNode* root);
    void selectTreeItem(const FileNode* node);
    void updateExportButtons();
    void rebuildHistoryCombo();
    void addHistoryEntry(const std::shared_ptr<const ScanResult>& result);
    [[nodiscard]] std::vector<const FileNode*> pathTo(const FileNode* node) const;
    [[nodiscard]] const FileNode* parentOf(const FileNode* node) const;
    void showMessage(const QString& text);
    void hideMessage();

    IDiskScanner* m_scanner = nullptr;
    ISystemUtils* m_systemUtils = nullptr;
    rivadisk::HistoryLog* m_historyLog = nullptr;
    ScanStore* m_store = nullptr;

    QComboBox* m_volumeCombo = nullptr;
    QLineEdit* m_pathEdit = nullptr;
    QCheckBox* m_sameFileSystem = nullptr;
    QPushButton* m_scanButton = nullptr;
    QPushButton* m_cancelButton = nullptr;
    QLabel* m_message = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_coverage = nullptr;
    QTreeView* m_tree = nullptr;
    QStandardItemModel* m_model = nullptr;

    QComboBox* m_viewCombo = nullptr;
    QStackedWidget* m_chartStack = nullptr;
    TreemapView* m_treemap = nullptr;
    SunburstView* m_sunburst = nullptr;
    QLabel* m_breadcrumb = nullptr;
    QPushButton* m_upButton = nullptr;
    QPushButton* m_resetButton = nullptr;
    QPushButton* m_explainButton = nullptr;

    QComboBox* m_historyCombo = nullptr;
    QPushButton* m_exportJson = nullptr;
    QPushButton* m_exportMarkdown = nullptr;

    QTimer* m_uiTimer = nullptr;
    QElapsedTimer m_scanClock;
    QFuture<void> m_scanFuture;
    std::shared_ptr<ScanBridge> m_bridge;
    std::shared_ptr<const ScanResult> m_result;
    std::size_t m_treeRows = 0;

    QHash<const FileNode*, QStandardItem*> m_itemByNode;
    QHash<const FileNode*, const FileNode*> m_parentByNode;
    std::vector<const FileNode*> m_crumbNodes;
    const FileNode* m_selectedNode = nullptr;
    std::vector<HistoryEntry> m_history;
    bool m_syncingSelection = false;
    bool m_loadingHistory = false;
};

}  // namespace rivadisk::ui
