// RivaDisk - GPLv3 - see LICENSE
// Space analysis page: scope selection, background scan, live progress, cancel,
// ranked folder list and treemap. The scanner runs on a QtConcurrent worker so
// the GUI thread never blocks.

#pragma once

#include <QElapsedTimer>
#include <QFuture>
#include <QObject>
#include <QWidget>

#include <cstddef>
#include <memory>

#include "core/IDiskScanner.hpp"
#include "core/ISystemUtils.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStandardItem;
class QStandardItemModel;
class QTimer;
class QTreeView;

namespace rivadisk::ui {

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
    AnalysisPage(IDiskScanner* scanner, ISystemUtils* systemUtils, QWidget* parent = nullptr);
    ~AnalysisPage() override;

public slots:
    void refreshVolumes();
    void startScan();

signals:
    void scanStarted();
    void scanFinished(bool ok);

private slots:
    void onProgress();
    void onFinished();

private:
    void cancelScan();
    void updateLiveSummary();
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

    QTimer* m_uiTimer = nullptr;
    QElapsedTimer m_scanClock;
    QFuture<void> m_scanFuture;
    std::shared_ptr<ScanBridge> m_bridge;
    std::shared_ptr<const ScanResult> m_result;
    std::size_t m_treeRows = 0;
};

}  // namespace rivadisk::ui
