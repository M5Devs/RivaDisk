// RivaDisk - GPLv3 - see LICENSE
// Duplicate files page: 3-stage scan, grouped review, smart keep-one selection,
// Trash-first deletion and explicit confirmation.

#pragma once
#include <vector>

#include <QFutureWatcher>
#include <QHash>
#include <QWidget>

#include "core/DuplicateTypes.hpp"

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;

namespace rivadisk {
class IDuplicateFinder;
class ISystemUtils;
class ITrashService;
}

namespace rivadisk::ui {

class DuplicatesPage final : public QWidget {
    Q_OBJECT

public:
    DuplicatesPage(IDuplicateFinder* finder, ISystemUtils* systemUtils, ITrashService* trash,
                   QWidget* parent = nullptr);
    ~DuplicatesPage() override;

public slots:
    void startScan();
    void cancel();
    void browse();
    void applySmartSelection();
    void moveSelectedToTrash();
    void openSelected();

signals:
    void scanFinished(bool ok);

private slots:
    void onScanFinished();
    void onSelectionChanged();

private:
    void populate();
    void updateSummary();
    void setBusy(bool busy);
    [[nodiscard]] std::vector<QTreeWidgetItem*> deletableRows() const;

    IDuplicateFinder* m_finder = nullptr;
    ISystemUtils* m_systemUtils = nullptr;
    ITrashService* m_trash = nullptr;
    QLineEdit* m_path = nullptr;
    QSpinBox* m_minimumSize = nullptr;
    QComboBox* m_strategy = nullptr;
    QTreeWidget* m_tree = nullptr;
    QLabel* m_summary = nullptr;
    QLabel* m_status = nullptr;
    QPushButton* m_scanButton = nullptr;
    QPushButton* m_cancelButton = nullptr;
    QPushButton* m_trashButton = nullptr;
    QPushButton* m_openButton = nullptr;
    QFutureWatcher<DuplicateScanResult> m_watcher;
    DuplicateScanResult m_result;
    bool m_busy = false;
};

}  // namespace rivadisk::ui
