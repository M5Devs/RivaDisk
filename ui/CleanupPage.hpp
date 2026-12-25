// RivaDisk - GPLv3 - see LICENSE
// Deep Cleanup page: category-grouped rule tree, measured selection, dry-run,
// trash-first execution and an explicitly confirmed permanent-delete path.

#pragma once

#include <QFutureWatcher>
#include <QHash>
#include <QWidget>

#include <memory>
#include <vector>

#include "core/ProjectArtifactScanner.hpp"

#include "core/CleanupTypes.hpp"
#include "core/ICleanupEngine.hpp"
#include "ui/AiExplainer.hpp"

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace rivadisk {
class HistoryLog;
class ISystemUtils;
}

namespace rivadisk::ui {

class CleanupPage final : public QWidget {
    Q_OBJECT

public:
    CleanupPage(ICleanupEngine* engine, ISystemUtils* systemUtils, QWidget* parent = nullptr);
    ~CleanupPage() override;

    void setHistoryLog(rivadisk::HistoryLog* history) { m_history = history; }

public slots:
    void startScan();
    void startProjectScan();
    void browseWorkspace();
    void selectSafe();
    void clearSelection();
    void dryRun();
    void moveToTrash();
    void deletePermanently();
    void cancel();

signals:
    void scanFinished(bool ok);
    void explainRequested(const rivadisk::ui::AiExplainContext& context);

private slots:
    void onScanFinished();
    void onSelectionChanged();
    void onCurrentItemChanged();
    void onFilterChanged(int index);
    void onExecuteFinished();
    void onProjectFinished();
    void openCurrentRoot();
    void explainCurrent();

private:
    void loadRuleMetadata();
    void populateTree();
    void rebuildActions();
    void updateStats();
    void showDetails(const CleanupItem* item);
    void showOutcome(const CleanupOutcome& outcome);
    [[nodiscard]] std::vector<CleanupItem> selectedItems() const;
    [[nodiscard]] std::vector<QTreeWidgetItem*> itemRows() const;
    void setBusy(bool busy);
    [[nodiscard]] CleanupCategory categoryForFilter(int index) const;

    ICleanupEngine* m_engine = nullptr;
    ISystemUtils* m_systemUtils = nullptr;
    rivadisk::HistoryLog* m_history = nullptr;

    QComboBox* m_filter = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_selectedSummary = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_details = nullptr;
    QLabel* m_projectNote = nullptr;
    QLineEdit* m_workspace = nullptr;
    QPushButton* m_workspaceButton = nullptr;
    QPushButton* m_projectScanButton = nullptr;
    QTreeWidget* m_tree = nullptr;
    QPushButton* m_scanButton = nullptr;
    QPushButton* m_safeButton = nullptr;
    QPushButton* m_clearButton = nullptr;
    QPushButton* m_dryRunButton = nullptr;
    QPushButton* m_trashButton = nullptr;
    QPushButton* m_deleteButton = nullptr;
    QPushButton* m_cancelButton = nullptr;
    QPushButton* m_aiButton = nullptr;

    std::vector<CleanupRule> m_rules;
    std::vector<ProjectArtifactRule> m_projectArtifacts;
    CleanupScanResult m_scan;
    QHash<QTreeWidgetItem*, std::size_t> m_itemByRow;
    QFutureWatcher<CleanupScanResult> m_scanWatcher;
    QFutureWatcher<CleanupOutcome> m_executeWatcher;
    QFutureWatcher<ProjectArtifactScanResult> m_projectWatcher;
    std::unique_ptr<ProjectArtifactScanner> m_projectScanner;
    bool m_busy = false;
    bool m_projectBusy = false;
};

}  // namespace rivadisk::ui
