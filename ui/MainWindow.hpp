// RivaDisk - GPLv3 - see LICENSE
// Application shell: sidebar + stacked pages + backend status. Owns the
// platform objects created by the factory and hands non-owning pointers to the
// pages.

#pragma once

#include <QHash>
#include <QMainWindow>
#include <memory>

#include "core/IPlatformFactory.hpp"
#include "ui/AiExplainer.hpp"

class QLabel;
class QStackedWidget;

namespace rivadisk {
class HistoryLog;
}

namespace rivadisk::ui {

class AiExplainer;
class AnalysisPage;
class CleanupPage;
class DuplicatesPage;
class LargeFilesPage;
class HistoryPage;
class MaintenancePage;
class PrivacyPage;
class StartupPage;
class UninstallerPage;
class ScanStore;
class Sidebar;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(std::unique_ptr<IPlatformFactory> factory, QWidget* parent = nullptr);
    ~MainWindow() override;

private:
    void buildPages();
    void showPage(const QString& pageId);
    void showExplanation(const AiExplainContext& context);

    // Declared first so the factory outlives everything it created.
    std::unique_ptr<IPlatformFactory> m_factory;
    std::unique_ptr<IDiskScanner> m_scanner;
    std::unique_ptr<ICleanupEngine> m_cleanup;
    std::unique_ptr<IDuplicateFinder> m_duplicates;
    std::unique_ptr<ISystemUtils> m_systemUtils;
    std::unique_ptr<ITrashService> m_trash;
    std::unique_ptr<IAppManager> m_appManager;
    std::unique_ptr<IStartupManager> m_startupManager;
    std::unique_ptr<IPrivacyCleaner> m_privacyCleaner;
    std::unique_ptr<AiExplainer> m_aiExplainer;
    std::unique_ptr<HistoryLog> m_historyLog;

    Sidebar* m_sidebar = nullptr;
    QStackedWidget* m_stack = nullptr;
    QHash<QString, int> m_pageIndex;
    ScanStore* m_scanStore = nullptr;
    AnalysisPage* m_analysisPage = nullptr;
    CleanupPage* m_cleanupPage = nullptr;
    DuplicatesPage* m_duplicatesPage = nullptr;
    UninstallerPage* m_uninstallerPage = nullptr;
    StartupPage* m_startupPage = nullptr;
    PrivacyPage* m_privacyPage = nullptr;
    HistoryPage* m_historyPage = nullptr;
    MaintenancePage* m_maintenancePage = nullptr;
    QLabel* m_statusBackend = nullptr;
    QLabel* m_statusScope = nullptr;
};

}  // namespace rivadisk::ui
