// RivaDisk - GPLv3 - see LICENSE
// Native Win32 shell for Windows 7+: sidebar navigation, threaded scans and
// SysListView32 views over the shared Qt-free core.

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <commctrl.h>

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/AppTypes.hpp"
#include "core/CleanupTypes.hpp"
#include "core/DuplicateTypes.hpp"
#include "core/IDiskScanner.hpp"
#include "core/IPlatformFactory.hpp"
#include "core/LargeFiles.hpp"
#include "core/StartupTypes.hpp"
#include "win32/Win32Treemap.hpp"

namespace rivadisk::win32 {

class Win32App final {
public:
    explicit Win32App(HINSTANCE instance);
    ~Win32App();

    Win32App(const Win32App&) = delete;
    Win32App& operator=(const Win32App&) = delete;

    bool create(int showCommand);
    int run();

private:
    enum class Page : int {
        Analysis = 0,
        LargeFiles = 1,
        Cleanup = 2,
        Duplicates = 3,
        AppsStartup = 4,
    };

    enum ControlId : int {
        IdSidebar = 1000,
        IdStatus = 1001,
        IdVolume = 1100,
        IdPath,
        IdScan,
        IdCancel,
        IdUp,
        IdReset,
        IdTreemap,
        IdSpaceList,
        IdSpaceSummary,
        IdLargeList = 1200,
        IdLargeScan,
        IdCleanupScan = 1300,
        IdCleanupList,
        IdCleanupTrash,
        IdCleanupDelete,
        IdCleanupStatus,
        IdCleanupProjectPath,
        IdCleanupProjectScan,
        IdDupPath = 1400,
        IdDupScan,
        IdDupList,
        IdDupSmart,
        IdDupTrash,
        IdDupStatus,
        IdAppsList = 1500,
        IdAppsRefresh,
        IdStartupList,
        IdStartupRefresh,
        IdStartupToggle,
        IdStartupStatus,
    };

    struct DuplicateRow {
        std::size_t group = 0;
        std::size_t entry = 0;
    };

    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

    void onCreate();
    void createControls();
    void createSidebar();
    void createSpaceControls();
    void createLargeControls();
    void createCleanupControls();
    void createDuplicateControls();
    void createAppsControls();
    void applyFont();
    void recreateFont();
    void layout();
    void showPage(Page page);
    void setStatus(const std::wstring& text);
    void setSpaceStatus(const std::wstring& text);
    void setCleanupStatus(const std::wstring& text);
    void setDuplicateStatus(const std::wstring& text);
    void setStartupStatus(const std::wstring& text);
    void populateVolumes();

    void startSpaceScan();
    void cancelSpaceScan();
    void finishSpaceScan(std::unique_ptr<ScanResult> result);
    void updateSpaceSummary();
    void populateSpaceList(const FileNode* node);
    void selectSpaceRow(const FileNode* node);
    void onTreemapSelection(const FileNode* node);
    void onTreemapZoom(const FileNode* node);
    void rebuildLargeFiles();
    void populateLargeFiles();
    void showSpaceListMenu(POINT screenPoint);
    void showLargeListMenu(POINT screenPoint);

    void startCleanupScan();
    void startProjectScan();
    void runCleanup(bool permanent);
    void populateCleanup();
    void onCleanupItemChanged();
    std::vector<CleanupItem> checkedCleanupItems() const;

    void startDuplicateScan();
    void populateDuplicates();
    void smartSelectDuplicates();
    void trashSelectedDuplicates();
    void onDuplicateItemChanged();

    void refreshApps();
    void populateApps();
    void refreshStartup();
    void populateStartup();
    void toggleStartup();

    void shutdownWorkers();
    void onCommand(int id, int notification);
    void onNotify(LPARAM lParam);
    void onListColumnClick(HWND list, int column);
    void onSpaceListDoubleClick();
    void onLargeListDoubleClick();
    static int CALLBACK compareLargeFiles(LPARAM first, LPARAM second, LPARAM context);
    void openPathInExplorer(const std::filesystem::path& path);
    void copyPath(const std::filesystem::path& path);
    [[nodiscard]] std::wstring editText(HWND edit) const;
    [[nodiscard]] UINT dpi() const;
    [[nodiscard]] int scale(int value) const;

    HINSTANCE m_instance = nullptr;
    HWND m_hwnd = nullptr;
    HWND m_sidebar = nullptr;
    HWND m_statusBar = nullptr;
    HTREEITEM m_treeItems[5] = {};
    HFONT m_font = nullptr;
    UINT m_dpi = 96;
    Page m_page = Page::Analysis;

    std::unique_ptr<IPlatformFactory> m_factory;
    std::unique_ptr<IDiskScanner> m_scanner;
    std::unique_ptr<ICleanupEngine> m_cleanup;
    std::unique_ptr<IDuplicateFinder> m_duplicates;
    std::unique_ptr<ISystemUtils> m_systemUtils;
    std::unique_ptr<ITrashService> m_trash;
    std::unique_ptr<IAppManager> m_apps;
    std::unique_ptr<IStartupManager> m_startup;

    std::vector<VolumeInfo> m_volumes;
    std::vector<HWND> m_spaceControls;
    std::vector<HWND> m_largeControls;
    std::vector<HWND> m_cleanupControls;
    std::vector<HWND> m_duplicateControls;
    std::vector<HWND> m_appsControls;
    std::vector<HWND> m_allControls;

    HWND m_volumeCombo = nullptr;
    HWND m_pathEdit = nullptr;
    HWND m_scanButton = nullptr;
    HWND m_cancelButton = nullptr;
    HWND m_upButton = nullptr;
    HWND m_resetButton = nullptr;
    HWND m_spaceList = nullptr;
    HWND m_spaceSummary = nullptr;
    std::unique_ptr<Win32Treemap> m_treemap;
    std::unique_ptr<ScanResult> m_scanResult;
    const FileNode* m_listRoot = nullptr;
    std::vector<const FileNode*> m_spaceNodes;
    std::vector<LargeFileEntry> m_largeFiles;
    int m_largeSortColumn = 2;
    bool m_largeSortAscending = false;

    std::thread m_scanThread;
    std::atomic_bool m_scanRunning{false};
    std::mutex m_progressMutex;
    ScanProgress m_progress;

    HWND m_largeList = nullptr;

    HWND m_cleanupList = nullptr;
    HWND m_cleanupStatus = nullptr;
    std::vector<CleanupRule> m_cleanupRules;
    std::vector<ProjectArtifactRule> m_projectRules;
    std::unique_ptr<CleanupScanResult> m_cleanupScan;
    std::thread m_cleanupThread;
    std::atomic_bool m_cleanupRunning{false};
    HWND m_projectPathEdit = nullptr;
    HWND m_projectScanButton = nullptr;
    std::thread m_projectThread;
    std::atomic_bool m_projectRunning{false};
    bool m_populatingCleanup = false;

    HWND m_dupPathEdit = nullptr;
    HWND m_dupList = nullptr;
    HWND m_dupStatus = nullptr;
    std::unique_ptr<DuplicateScanResult> m_duplicateResult;
    std::vector<DuplicateRow> m_duplicateRows;
    std::thread m_duplicateThread;
    std::atomic_bool m_duplicateRunning{false};
    bool m_populatingDuplicates = false;

    HWND m_appsList = nullptr;
    HWND m_startupList = nullptr;
    HWND m_startupStatus = nullptr;
    std::vector<InstalledApp> m_installedApps;
    std::vector<StartupEntry> m_startupEntries;
};

}  // namespace rivadisk::win32
