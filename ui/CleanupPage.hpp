// RivaDisk - GPLv3 - see LICENSE
// Deep Cleanup page: category-grouped rule tree, measured selection, dry-run,
// trash-first execution and an explicitly confirmed permanent-delete path.

#pragma once

#include <QFutureWatcher>
#include <QHash>
#include <QWidget>

#include <vector>

#include "core/CleanupTypes.hpp"
#include "core/ICleanupEngine.hpp"

class QComboBox;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace rivadisk {
class ISystemUtils;
}

namespace rivadisk::ui {

class CleanupPage final : public QWidget {
    Q_OBJECT

public:
    CleanupPage(ICleanupEngine* engine, ISystemUtils* systemUtils, QWidget* parent = nullptr);
    ~CleanupPage() override;

public slots:
    void startScan();
    void selectSafe();
    void clearSelection();
    void dryRun();
    void moveToTrash();
    void deletePermanently();
    void cancel();

signals:
    void scanFinished(bool ok);

private slots:
    void onScanFinished();
    void onSelectionChanged();
    void onCurrentItemChanged();
    void onFilterChanged(int index);
    void onExecuteFinished();
    void openCurrentRoot();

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

    QComboBox* m_filter = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_selectedSummary = nullptr;
    QLabel* m_status = nullptr;
    QLabel* m_details = nullptr;
    QLabel* m_projectNote = nullptr;
    QTreeWidget* m_tree = nullptr;
    QPushButton* m_scanButton = nullptr;
    QPushButton* m_safeButton = nullptr;
    QPushButton* m_clearButton = nullptr;
    QPushButton* m_dryRunButton = nullptr;
    QPushButton* m_trashButton = nullptr;
    QPushButton* m_deleteButton = nullptr;
    QPushButton* m_cancelButton = nullptr;

    std::vector<CleanupRule> m_rules;
    std::vector<ProjectArtifactRule> m_projectArtifacts;
    CleanupScanResult m_scan;
    QHash<QTreeWidgetItem*, std::size_t> m_itemByRow;
    QFutureWatcher<CleanupScanResult> m_scanWatcher;
    QFutureWatcher<CleanupOutcome> m_executeWatcher;
    bool m_busy = false;
};

}  // namespace rivadisk::ui
