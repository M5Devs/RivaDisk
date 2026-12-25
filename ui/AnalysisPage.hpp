// RivaDisk - GPLv3 - see LICENSE
// Space analysis page: scope selection, scan trigger, ranked folder list and a
// treemap canvas. The backend contract is blocking, so M2 moves the call to a
// QThreadPool worker; M1 keeps the wiring visible and shows the stub's answer.

#pragma once

#include <QWidget>

#include <cstddef>

#include "core/IDiskScanner.hpp"
#include "core/ISystemUtils.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStandardItem;
class QStandardItemModel;
class QTreeView;

namespace rivadisk::ui {

class TreemapView;

class AnalysisPage final : public QWidget {
    Q_OBJECT

public:
    AnalysisPage(IDiskScanner* scanner, ISystemUtils* systemUtils, QWidget* parent = nullptr);

public slots:
    void refreshVolumes();
    void startScan();

signals:
    void scanStarted();
    void scanFinished(bool ok);

private:
    void cancelScan();
    void populateTree();
    void appendNode(const FileNode& node, QStandardItem* parentRow);
    void showMessage(const QString& text);
    void hideMessage();

    IDiskScanner* m_scanner = nullptr;
    ISystemUtils* m_systemUtils = nullptr;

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
    TreemapView* m_treemap = nullptr;

    ScanResult m_result;
    std::size_t m_treeRows = 0;
};

}  // namespace rivadisk::ui
