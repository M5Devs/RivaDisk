// RivaDisk - GPLv3 - see LICENSE

#include "win32/Win32App.hpp"

#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cwchar>
#include <exception>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <shellapi.h>

#include "core/FileCategories.hpp"
#include "core/Formatting.hpp"
#include "core/LargeFiles.hpp"
#include "core/ProjectArtifactScanner.hpp"
#include "win32/Win32Util.hpp"

namespace rivadisk::win32 {
namespace {

constexpr UINT kScanProgressMessage = WM_APP + 10;
constexpr UINT kScanDoneMessage = WM_APP + 11;
constexpr UINT kCleanupScanMessage = WM_APP + 12;
constexpr UINT kCleanupDoneMessage = WM_APP + 13;
constexpr UINT kDuplicateDoneMessage = WM_APP + 14;
constexpr UINT kProjectDoneMessage = WM_APP + 15;

std::wstring windowText(HWND hwnd) {
    if (hwnd == nullptr) return {};
    const int length = ::GetWindowTextLengthW(hwnd);
    if (length <= 0) return {};
    std::wstring text(static_cast<std::size_t>(length), L'\0');
    ::GetWindowTextW(hwnd, text.data(), length + 1);
    return text;
}

HWND makeButton(HWND parent, const wchar_t* text, int id) {
    return ::CreateWindowExW(0, WC_BUTTONW, text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
                             0, 0, 0, 0, parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
}

HWND makeStatic(HWND parent, int id) {
    return ::CreateWindowExW(0, WC_STATICW, L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 0,
                             0, 0, 0, parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
}

HWND makeEdit(HWND parent, int id) {
    return ::CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                             0, 0, 0, 0, parent,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
}

HWND makeList(HWND parent, int id, bool checkboxes = false) {
    const DWORD style = WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL |
                        WS_TABSTOP | WS_EX_CLIENTEDGE;
    HWND list = ::CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"", style, 0, 0, 0, 0, parent,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr,
                                  nullptr);
    if (list != nullptr) {
        DWORD extended = LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_HEADERDRAGDROP;
        if (checkboxes) extended |= LVS_EX_CHECKBOXES;
        ListView_SetExtendedListViewStyle(list, extended);
    }
    return list;
}

void addColumn(HWND list, int index, const wchar_t* title, int width) {
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    column.pszText = const_cast<LPWSTR>(title);
    column.cx = width;
    column.iSubItem = index;
    ListView_InsertColumn(list, index, &column);
}

void setRow(HWND list, int row, int column, const std::wstring& text) {
    ListView_SetItemText(list, row, column, const_cast<LPWSTR>(text.c_str()));
}

std::wstring riskName(CleanupRisk risk) {
    switch (risk) {
        case CleanupRisk::Safe:
            return L"Safe";
        case CleanupRisk::Recoverable:
            return L"Recoverable";
        case CleanupRisk::HighImpact:
            return L"High impact";
    }
    return L"Unknown";
}

std::wstring cleanupStateName(CleanupItemState state) {
    switch (state) {
        case CleanupItemState::Ready:
            return L"Ready";
        case CleanupItemState::RequiresElevation:
            return L"Needs elevation";
        case CleanupItemState::RequiresAppClose:
            return L"Close app first";
        case CleanupItemState::TrashUnavailable:
            return L"Trash unavailable";
        case CleanupItemState::Unavailable:
            return L"Unavailable";
    }
    return L"Unknown";
}

std::wstring startupKindName(StartupKind kind) {
    switch (kind) {
        case StartupKind::XdgAutostart:
            return L"XDG autostart";
        case StartupKind::SystemdUser:
            return L"systemd user";
        case StartupKind::RegistryRun:
            return L"Registry Run";
        case StartupKind::StartupFolder:
            return L"Startup folder";
        case StartupKind::LaunchAgent:
            return L"Launch agent";
    }
    return L"Other";
}

std::wstring startupScopeName(StartupScope scope) {
    return scope == StartupScope::User ? L"User" : L"System";
}

std::wstring appSourceName(AppSource source) {
    switch (source) {
        case AppSource::Desktop:
            return L"Desktop";
        case AppSource::Flatpak:
            return L"Flatpak";
        case AppSource::Snap:
            return L"Snap";
        case AppSource::Package:
            return L"Package";
        case AppSource::AppImage:
            return L"AppImage";
        case AppSource::MacBundle:
            return L"App bundle";
        case AppSource::Registry:
            return L"Registry";
        case AppSource::Other:
            return L"Other";
    }
    return L"Other";
}

std::wstring progressText(const ScanProgress& progress) {
    std::wstring text = widen(scanPhaseName(progress.phase));
    text += L" · ";
    text += std::to_wstring(progress.entriesVisited);
    text += L" entries · ";
    text += bytesText(progress.bytesDiscovered);
    return text;
}


}  // namespace

Win32App::Win32App(HINSTANCE instance) : m_instance(instance) {
    m_factory = createPlatformFactory();
    if (!m_factory) return;
    m_scanner = m_factory->createDiskScanner();
    m_cleanup = m_factory->createCleanupEngine();
    m_duplicates = m_factory->createDuplicateFinder();
    m_systemUtils = m_factory->createSystemUtils();
    m_trash = m_factory->createTrashService();
    m_apps = m_factory->createAppManager();
    m_startup = m_factory->createStartupManager();
    if (m_cleanup) {
        m_cleanupRules = m_cleanup->loadRules();
        m_projectRules = m_cleanup->loadProjectArtifactRules();
    }
}

Win32App::~Win32App() {
    shutdownWorkers();
    if (m_font != nullptr) {
        ::DeleteObject(m_font);
        m_font = nullptr;
    }
    m_treemap.reset();
    if (m_hwnd != nullptr && ::IsWindow(m_hwnd)) ::DestroyWindow(m_hwnd);
}

bool Win32App::create(int showCommand) {
    if (!m_factory || !m_scanner || !m_cleanup || !m_duplicates || !m_systemUtils) {
        ::MessageBoxW(nullptr, L"The Windows platform backend could not be initialized.",
                      L"RivaDisk", MB_OK | MB_ICONERROR);
        return false;
    }
    if (!Win32Treemap::registerClass(m_instance)) {
        showError(nullptr, L"RivaDisk", ::GetLastError());
        return false;
    }

    WNDCLASSEXW cls{};
    cls.cbSize = sizeof(cls);
    cls.style = CS_HREDRAW | CS_VREDRAW;
    cls.lpfnWndProc = &Win32App::windowProc;
    cls.hInstance = m_instance;
    cls.hIcon = ::LoadIconW(nullptr, IDI_APPLICATION);
    cls.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    cls.lpszClassName = L"RivaDiskWin32Main";
    cls.hIconSm = cls.hIcon;
    if (::RegisterClassExW(&cls) == 0 && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        showError(nullptr, L"RivaDisk", ::GetLastError());
        return false;
    }

    m_hwnd = ::CreateWindowExW(WS_EX_CONTROLPARENT, L"RivaDiskWin32Main",
                               L"RivaDisk — Native Disk Analyzer",
                               WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                               CW_USEDEFAULT, CW_USEDEFAULT, 1280, 820, nullptr, nullptr,
                               m_instance, this);
    if (m_hwnd == nullptr) {
        showError(nullptr, L"RivaDisk", ::GetLastError());
        return false;
    }
    ::ShowWindow(m_hwnd, showCommand);
    ::UpdateWindow(m_hwnd);
    return true;
}

int Win32App::run() {
    MSG message{};
    while (::GetMessageW(&message, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&message);
        ::DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

LRESULT CALLBACK Win32App::windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        auto* self = reinterpret_cast<Win32App*>(create->lpCreateParams);
        if (self != nullptr) {
            self->m_hwnd = hwnd;
            ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
    }
    auto* self = reinterpret_cast<Win32App*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr) return self->handleMessage(hwnd, message, wParam, lParam);
    return ::DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT Win32App::handleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE:
            onCreate();
            return 0;
        case WM_SIZE:
            ::SendMessageW(m_statusBar, WM_SIZE, 0, 0);
            layout();
            return 0;
        case WM_DPICHANGED: {
            m_dpi = HIWORD(wParam) != 0 ? HIWORD(wParam) : m_dpi;
            recreateFont();
            if (m_treemap) {
                ::SendMessageW(m_treemap->hwnd(), WM_DPICHANGED, wParam, 0);
            }
            const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested != nullptr) {
                ::SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                               suggested->right - suggested->left,
                               suggested->bottom - suggested->top,
                               SWP_NOZORDER | SWP_NOACTIVATE);
            }
            layout();
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = scale(820);
            info->ptMinTrackSize.y = scale(560);
            return 0;
        }
        case WM_COMMAND:
            onCommand(LOWORD(wParam), HIWORD(wParam));
            return 0;
        case WM_NOTIFY:
            onNotify(lParam);
            return 0;
        case kTreemapSelectMessage: {
            const auto* node = reinterpret_cast<const FileNode*>(lParam);
            if (node == nullptr) {
                if (m_treemap) onTreemapZoom(m_treemap->zoomRoot());
            } else {
                onTreemapSelection(node);
            }
            return 0;
        }
        case kTreemapZoomMessage: {
            onTreemapZoom(reinterpret_cast<const FileNode*>(lParam));
            return 0;
        }
        case kScanProgressMessage: {
            std::lock_guard<std::mutex> lock(m_progressMutex);
            setStatus(L"Scanning · " + progressText(m_progress));
            return 0;
        }
        case kScanDoneMessage: {
            std::unique_ptr<ScanResult> result(reinterpret_cast<ScanResult*>(lParam));
            finishSpaceScan(std::move(result));
            return 0;
        }
        case kCleanupScanMessage: {
            std::unique_ptr<CleanupScanResult> result(reinterpret_cast<CleanupScanResult*>(lParam));
            if (m_cleanupThread.joinable()) m_cleanupThread.join();
            m_cleanupRunning.store(false);
            m_cleanupScan = std::move(result);
            populateCleanup();
            if (m_cleanupScan && !m_cleanupScan->ok) {
                setCleanupStatus(L"Cleanup scan failed: " + widen(m_cleanupScan->error.message));
            } else if (m_cleanupScan) {
                setCleanupStatus(L"Measured " + std::to_wstring(m_cleanupScan->items.size()) +
                                 L" item(s), " + bytesText(m_cleanupScan->totalBytes) +
                                 L" reclaimable; " + std::to_wstring(m_cleanupScan->totalFiles) +
                                 L" files.");
            }
            return 0;
        }
        case kCleanupDoneMessage: {
            std::unique_ptr<CleanupOutcome> outcome(reinterpret_cast<CleanupOutcome*>(lParam));
            if (m_cleanupThread.joinable()) m_cleanupThread.join();
            m_cleanupRunning.store(false);
            if (m_cleanupControls.size() > 2) {
                ::EnableWindow(m_cleanupControls[0], TRUE);
                ::EnableWindow(m_cleanupControls[1], TRUE);
                ::EnableWindow(m_cleanupControls[2], TRUE);
            }
            if (outcome) {
                std::wstring text = outcome->ok ? L"Cleanup completed. Released " : L"Cleanup failed: ";
                text += bytesText(outcome->releasedBytes);
                if (!outcome->failures.empty()) {
                    text += L"\n\n" + std::to_wstring(outcome->failures.size()) +
                            L" item(s) could not be processed. See the cleanup status for details.";
                }
                ::MessageBoxW(m_hwnd, text.c_str(), L"RivaDisk cleanup",
                              MB_OK | (outcome->ok ? MB_ICONINFORMATION : MB_ICONWARNING));
                setCleanupStatus(text);
            }
            startCleanupScan();
            return 0;
        }
        case kProjectDoneMessage: {
            std::unique_ptr<ProjectArtifactScanResult> result(
                reinterpret_cast<ProjectArtifactScanResult*>(lParam));
            if (m_projectThread.joinable()) m_projectThread.join();
            m_projectRunning.store(false);
            if (m_projectScanButton != nullptr) ::EnableWindow(m_projectScanButton, TRUE);
            if (!m_cleanupScan) m_cleanupScan = std::make_unique<CleanupScanResult>();
            if (result && m_cleanupScan) {
                m_cleanupScan->items.insert(m_cleanupScan->items.end(), result->items.begin(),
                                            result->items.end());
                m_cleanupScan->totalBytes += result->totalBytes;
                m_cleanupScan->totalFiles += result->totalFiles;
                populateCleanup();
                setCleanupStatus(L"Project scan: " + std::to_wstring(result->projects.size()) +
                                 L" project(s), " + std::to_wstring(result->items.size()) +
                                 L" artifact item(s), " + bytesText(result->totalBytes));
            }
            return 0;
        }
        case kDuplicateDoneMessage: {
            std::unique_ptr<DuplicateScanResult> result(
                reinterpret_cast<DuplicateScanResult*>(lParam));
            if (m_duplicateThread.joinable()) m_duplicateThread.join();
            m_duplicateRunning.store(false);
            m_duplicateResult = std::move(result);
            populateDuplicates();
            if (m_duplicateResult) {
                setDuplicateStatus(L"Scanned " + std::to_wstring(m_duplicateResult->scannedFiles) +
                                   L" files; " + std::to_wstring(m_duplicateResult->groups.size()) +
                                   L" duplicate group(s), " +
                                   bytesText(m_duplicateResult->reclaimableBytes) +
                                   L" reclaimable.");
            }
            return 0;
        }
        case WM_CLOSE:
            shutdownWorkers();
            ::DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            shutdownWorkers();
            ::PostQuitMessage(0);
            return 0;
        case WM_NCDESTROY:
            ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            m_hwnd = nullptr;
            break;
        default:
            break;
    }
    return ::DefWindowProcW(hwnd, message, wParam, lParam);
}

void Win32App::onCreate() {
    createSidebar();
    m_statusBar = ::CreateWindowExW(0, STATUSCLASSNAMEW, nullptr,
                                    WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, m_hwnd,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(IdStatus)),
                                    m_instance, nullptr);
    m_dpi = dpiForWindow(m_hwnd);
    recreateFont();
    createControls();
    populateVolumes();
    if (m_systemUtils) {
        const auto home = m_systemUtils->homeDirectory();
        if (!home.empty()) {
            ::SetWindowTextW(m_pathEdit, home.wstring().c_str());
            ::SetWindowTextW(m_dupPathEdit, home.wstring().c_str());
            ::SetWindowTextW(m_projectPathEdit, home.wstring().c_str());
        }
    }
    refreshApps();
    refreshStartup();
    showPage(Page::Analysis);
    if (m_factory) {
        setStatus(L"Backend: " + widen(m_factory->displayName()) + L" · " +
                  widen(m_factory->backendId()));
    }
}


void Win32App::createSidebar() {
    m_sidebar = ::CreateWindowExW(WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
                                  WS_CHILD | WS_VISIBLE | TVS_HASBUTTONS | TVS_HASLINES |
                                      TVS_LINESATROOT | TVS_SHOWSELALWAYS | WS_TABSTOP,
                                  0, 0, 0, 0, m_hwnd,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(IdSidebar)),
                                  m_instance, nullptr);
    if (m_sidebar == nullptr) return;
    const wchar_t* titles[] = {L"Space Analysis", L"Large Files", L"Deep Cleanup",
                               L"Duplicate Files", L"Apps & Startup"};
    for (int index = 0; index < 5; ++index) {
        TVINSERTSTRUCTW item{};
        item.hParent = TVI_ROOT;
        item.hInsertAfter = TVI_LAST;
        item.item.mask = TVIF_TEXT | TVIF_PARAM;
        item.item.pszText = const_cast<LPWSTR>(titles[index]);
        item.item.lParam = index;
        const HTREEITEM handle = TreeView_InsertItem(m_sidebar, &item);
        m_treeItems[index] = handle;
        if (index == 0) TreeView_SelectItem(m_sidebar, handle);
    }
    TreeView_SetItemHeight(m_sidebar, 28);
}

void Win32App::createControls() {
    createSpaceControls();
    createLargeControls();
    createCleanupControls();
    createDuplicateControls();
    createAppsControls();
    applyFont();
}

void Win32App::createSpaceControls() {
    auto add = [this](HWND control) {
        m_spaceControls.push_back(control);
        m_allControls.push_back(control);
        return control;
    };
    m_volumeCombo = add(::CreateWindowExW(WS_EX_CLIENTEDGE, WC_COMBOBOXW, L"",
                                          WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL |
                                              WS_TABSTOP,
                                          0, 0, 0, 0, m_hwnd,
                                          reinterpret_cast<HMENU>(static_cast<INT_PTR>(IdVolume)),
                                          m_instance, nullptr));
    m_pathEdit = add(makeEdit(m_hwnd, IdPath));
    m_scanButton = add(makeButton(m_hwnd, L"Scan", IdScan));
    m_cancelButton = add(makeButton(m_hwnd, L"Cancel", IdCancel));
    m_upButton = add(makeButton(m_hwnd, L"Up", IdUp));
    m_resetButton = add(makeButton(m_hwnd, L"Reset", IdReset));
    m_spaceSummary = add(makeStatic(m_hwnd, IdSpaceSummary));
    m_spaceList = add(makeList(m_hwnd, IdSpaceList));
    if (m_spaceList != nullptr) {
        addColumn(m_spaceList, 0, L"Name", 280);
        addColumn(m_spaceList, 1, L"Size", 110);
        addColumn(m_spaceList, 2, L"Files", 80);
        addColumn(m_spaceList, 3, L"Type", 90);
    }
    m_treemap = std::make_unique<Win32Treemap>(m_hwnd, IdTreemap, m_instance);
    if (m_treemap && m_treemap->hwnd() != nullptr) {
        m_spaceControls.push_back(m_treemap->hwnd());
        m_allControls.push_back(m_treemap->hwnd());
    }
    ::SendMessageW(m_cancelButton, BM_SETSTATE, FALSE, 0);
}

void Win32App::createLargeControls() {
    auto add = [this](HWND control) {
        m_largeControls.push_back(control);
        m_allControls.push_back(control);
        return control;
    };
    add(makeButton(m_hwnd, L"Scan current folder", IdLargeScan));
    m_largeList = add(makeList(m_hwnd, IdLargeList));
    if (m_largeList != nullptr) {
        addColumn(m_largeList, 0, L"Name", 260);
        addColumn(m_largeList, 1, L"Category", 110);
        addColumn(m_largeList, 2, L"Size", 110);
        addColumn(m_largeList, 3, L"Modified", 150);
        addColumn(m_largeList, 4, L"Path", 420);
    }
}

void Win32App::createCleanupControls() {
    auto add = [this](HWND control) {
        m_cleanupControls.push_back(control);
        m_allControls.push_back(control);
        return control;
    };
    add(makeButton(m_hwnd, L"Scan rules", IdCleanupScan));
    add(makeButton(m_hwnd, L"Move to Recycle Bin", IdCleanupTrash));
    add(makeButton(m_hwnd, L"Permanently delete…", IdCleanupDelete));
    m_cleanupStatus = add(makeStatic(m_hwnd, IdCleanupStatus));
    m_cleanupList = add(makeList(m_hwnd, IdCleanupList, true));
    if (m_cleanupList != nullptr) {
        addColumn(m_cleanupList, 0, L"Rule", 390);
        addColumn(m_cleanupList, 1, L"Reclaimable", 110);
        addColumn(m_cleanupList, 2, L"Risk", 110);
        addColumn(m_cleanupList, 3, L"State", 150);
        addColumn(m_cleanupList, 4, L"Path", 380);
    }
    m_projectPathEdit = add(makeEdit(m_hwnd, IdCleanupProjectPath));
    m_projectScanButton = add(makeButton(m_hwnd, L"Scan project artifacts", IdCleanupProjectScan));
}

void Win32App::createDuplicateControls() {
    auto add = [this](HWND control) {
        m_duplicateControls.push_back(control);
        m_allControls.push_back(control);
        return control;
    };
    m_dupPathEdit = add(makeEdit(m_hwnd, IdDupPath));
    add(makeButton(m_hwnd, L"Scan for duplicates", IdDupScan));
    add(makeButton(m_hwnd, L"Smart select", IdDupSmart));
    add(makeButton(m_hwnd, L"Move selected to Recycle Bin", IdDupTrash));
    m_dupStatus = add(makeStatic(m_hwnd, IdDupStatus));
    m_dupList = add(makeList(m_hwnd, IdDupList, true));
    if (m_dupList != nullptr) {
        addColumn(m_dupList, 0, L"Group", 70);
        addColumn(m_dupList, 1, L"File", 320);
        addColumn(m_dupList, 2, L"Size", 110);
        addColumn(m_dupList, 3, L"Keep", 70);
        addColumn(m_dupList, 4, L"Path", 430);
    }
}

void Win32App::createAppsControls() {
    auto add = [this](HWND control) {
        m_appsControls.push_back(control);
        m_allControls.push_back(control);
        return control;
    };
    add(makeButton(m_hwnd, L"Refresh apps", IdAppsRefresh));
    add(makeButton(m_hwnd, L"Refresh startup", IdStartupRefresh));
    add(makeButton(m_hwnd, L"Enable / disable startup", IdStartupToggle));
    add(makeStatic(m_hwnd, IdStartupStatus));
    m_startupStatus = m_appsControls.back();
    m_appsList = add(makeList(m_hwnd, IdAppsList));
    if (m_appsList != nullptr) {
        addColumn(m_appsList, 0, L"Application", 260);
        addColumn(m_appsList, 1, L"Version", 100);
        addColumn(m_appsList, 2, L"Publisher", 180);
        addColumn(m_appsList, 3, L"Source", 100);
        addColumn(m_appsList, 4, L"Install path", 400);
    }
    m_startupList = add(makeList(m_hwnd, IdStartupList));
    if (m_startupList != nullptr) {
        addColumn(m_startupList, 0, L"Startup item", 260);
        addColumn(m_startupList, 1, L"Kind", 120);
        addColumn(m_startupList, 2, L"Scope", 80);
        addColumn(m_startupList, 3, L"Enabled", 80);
        addColumn(m_startupList, 4, L"Command", 400);
    }
}

void Win32App::applyFont() {
    if (m_font == nullptr) return;
    for (HWND control : m_allControls) setFont(control, m_font);
    setFont(m_sidebar, m_font);
    setFont(m_statusBar, m_font);
}

void Win32App::recreateFont() {
    if (m_font != nullptr) {
        ::DeleteObject(m_font);
        m_font = nullptr;
    }
    m_dpi = dpiForWindow(m_hwnd);
    if (m_dpi == 0) m_dpi = 96;
    m_font = ::CreateFontW(-::MulDiv(9, static_cast<int>(m_dpi), 96), 0, 0, 0, FW_NORMAL, FALSE,
                           FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    applyFont();
}

UINT Win32App::dpi() const {
    return m_dpi == 0 ? 96 : m_dpi;
}

int Win32App::scale(int value) const {
    return ::MulDiv(value, static_cast<int>(dpi()), 96);
}

void Win32App::setStatus(const std::wstring& text) {
    if (m_statusBar != nullptr) ::SendMessageW(m_statusBar, SB_SETTEXTW, 0,
                                               reinterpret_cast<LPARAM>(text.c_str()));
}

void Win32App::setSpaceStatus(const std::wstring& text) {
    if (m_spaceSummary != nullptr) ::SetWindowTextW(m_spaceSummary, text.c_str());
}

void Win32App::setCleanupStatus(const std::wstring& text) {
    if (m_cleanupStatus != nullptr) ::SetWindowTextW(m_cleanupStatus, text.c_str());
}

void Win32App::setDuplicateStatus(const std::wstring& text) {
    if (m_dupStatus != nullptr) ::SetWindowTextW(m_dupStatus, text.c_str());
}

void Win32App::setStartupStatus(const std::wstring& text) {
    if (m_startupStatus != nullptr) ::SetWindowTextW(m_startupStatus, text.c_str());
}

void Win32App::populateVolumes() {
    if (m_volumeCombo == nullptr || !m_systemUtils) return;
    ComboBox_ResetContent(m_volumeCombo);
    m_volumes = m_systemUtils->volumes();
    for (const VolumeInfo& volume : m_volumes) {
        std::wstring label = volume.mountPoint.wstring();
        if (!volume.label.empty()) {
            label += L"  ";
            label += widen(volume.label);
        }
        if (volume.totalBytes != 0) {
            label += L"  (";
            label += bytesText(volume.totalBytes);
            label += L")";
        }
        ComboBox_AddString(m_volumeCombo, label.c_str());
    }
    if (!m_volumes.empty()) ComboBox_SetCurSel(m_volumeCombo, 0);
}

void Win32App::layout() {
    if (m_hwnd == nullptr) return;
    RECT client{};
    ::GetClientRect(m_hwnd, &client);
    int statusHeight = 0;
    if (m_statusBar != nullptr) {
        RECT status{};
        ::GetWindowRect(m_statusBar, &status);
        statusHeight = status.bottom - status.top;
    }
    const int sidebarWidth = scale(218);
    const int contentLeft = sidebarWidth + scale(10);
    const int top = scale(8);
    const int right = std::max(contentLeft + scale(200), static_cast<int>(client.right) - scale(10));
    const int bottom = std::max(top + scale(120), static_cast<int>(client.bottom) - statusHeight - scale(8));
    if (m_sidebar != nullptr) {
        ::MoveWindow(m_sidebar, 0, 0, sidebarWidth, std::max(0, static_cast<int>(client.bottom) - statusHeight), TRUE);
    }

    auto move = [](HWND control, int x, int y, int width, int height) {
        if (control != nullptr) {
            ::MoveWindow(control, x, y, std::max(1, width), std::max(1, height), TRUE);
        }
    };
    const int row = scale(26);
    const int gap = scale(6);
    const int button = scale(82);

    switch (m_page) {
        case Page::Analysis: {
            int x = contentLeft;
            move(m_volumeCombo, x, top, scale(190), scale(220));
            x += scale(198);
            const int pathWidth = std::max(scale(120), right - x - button * 4 - gap * 4);
            move(m_pathEdit, x, top, pathWidth, row);
            x += pathWidth + gap;
            move(m_scanButton, x, top, button, row);
            x += button + gap;
            move(m_cancelButton, x, top, button, row);
            x += button + gap;
            move(m_upButton, x, top, button, row);
            x += button + gap;
            move(m_resetButton, x, top, std::max(scale(40), right - x), row);
            move(m_spaceSummary, contentLeft, top + row + gap, right - contentLeft, scale(22));
            const int treemapTop = top + row + gap + scale(24) + gap;
            const int treemapHeight = std::max(scale(100), bottom - treemapTop - scale(150));
            move(m_treemap ? m_treemap->hwnd() : nullptr, contentLeft, treemapTop,
                 right - contentLeft, treemapHeight);
            const int listTop = treemapTop + treemapHeight + gap;
            move(m_spaceList, contentLeft, listTop, right - contentLeft,
                 std::max(scale(80), bottom - listTop));
            break;
        }
        case Page::LargeFiles:
            move(m_largeControls.empty() ? nullptr : m_largeControls.front(), contentLeft, top,
                 scale(190), row);
            move(m_largeList, contentLeft, top + row + gap, right - contentLeft,
                 std::max(scale(100), bottom - top - row - gap));
            break;
        case Page::Cleanup: {
            int x = contentLeft;
            for (std::size_t i = 0; i < 3 && i < m_cleanupControls.size(); ++i) {
                move(m_cleanupControls[i], x, top, i == 0 ? button + scale(20) : button + scale(95),
                     row);
                x += (i == 0 ? button + scale(20) : button + scale(95)) + gap;
            }
            const int projectTop = top + row + gap;
            const int projectWidth = std::max(scale(180), right - contentLeft - button - scale(120));
            move(m_projectPathEdit, contentLeft, projectTop, projectWidth, row);
            move(m_projectScanButton, contentLeft + projectWidth + gap, projectTop,
                 button + scale(120), row);
            const int statusTop = bottom - scale(22);
            move(m_cleanupStatus, contentLeft, statusTop, right - contentLeft, scale(20));
            move(m_cleanupList, contentLeft, projectTop + row + gap, right - contentLeft,
                 std::max(scale(100), statusTop - projectTop - row - gap * 2));
            break;
        }
        case Page::Duplicates: {
            int x = contentLeft;
            const int pathWidth = std::max(scale(160), right - x - button - scale(70));
            move(m_dupPathEdit, x, top, pathWidth, row);
            x += pathWidth + gap;
            move(m_duplicateControls.size() > 1 ? m_duplicateControls[1] : nullptr, x, top,
                 std::max(scale(120), right - x), row);
            move(m_duplicateControls.size() > 2 ? m_duplicateControls[2] : nullptr, contentLeft,
                 top + row + gap, button + scale(70), row);
            move(m_duplicateControls.size() > 3 ? m_duplicateControls[3] : nullptr,
                 contentLeft + button + scale(78), top + row + gap, button + scale(150), row);
            const int statusTop = bottom - scale(22);
            move(m_dupStatus, contentLeft, statusTop, right - contentLeft, scale(20));
            move(m_dupList, contentLeft, top + row * 2 + gap * 2, right - contentLeft,
                 std::max(scale(100), statusTop - top - row * 2 - gap * 3));
            break;
        }
        case Page::AppsStartup: {
            move(m_appsControls.size() > 0 ? m_appsControls[0] : nullptr, contentLeft, top,
                 button + scale(30), row);
            move(m_appsControls.size() > 1 ? m_appsControls[1] : nullptr, contentLeft + button +
                     scale(38), top, button + scale(40), row);
            move(m_appsControls.size() > 2 ? m_appsControls[2] : nullptr, contentLeft +
                     button * 2 + scale(86), top, button + scale(90), row);
            const int statusTop = bottom - scale(22);
            move(m_startupStatus, contentLeft, statusTop, right - contentLeft, scale(20));
            const int middle = top + (bottom - top) / 2;
            move(m_appsList, contentLeft, top + row + gap, right - contentLeft,
                 std::max(scale(80), middle - top - row - gap));
            move(m_startupList, contentLeft, middle + gap, right - contentLeft,
                 std::max(scale(80), statusTop - middle - gap * 2));
            break;
        }
    }
}

void Win32App::showPage(Page page) {
    m_page = page;
    auto hideAll = [](const std::vector<HWND>& controls) {
        for (HWND control : controls) {
            if (control != nullptr) ::ShowWindow(control, SW_HIDE);
        }
    };
    hideAll(m_spaceControls);
    hideAll(m_largeControls);
    hideAll(m_cleanupControls);
    hideAll(m_duplicateControls);
    hideAll(m_appsControls);
    const std::vector<HWND>* show = nullptr;
    switch (page) {
        case Page::Analysis:
            show = &m_spaceControls;
            break;
        case Page::LargeFiles:
            show = &m_largeControls;
            break;
        case Page::Cleanup:
            show = &m_cleanupControls;
            break;
        case Page::Duplicates:
            show = &m_duplicateControls;
            break;
        case Page::AppsStartup:
            show = &m_appsControls;
            break;
    }
    if (show != nullptr) {
        for (HWND control : *show) {
            if (control != nullptr) ::ShowWindow(control, SW_SHOW);
        }
    }
    layout();
    const int index = static_cast<int>(page);
    if (m_sidebar != nullptr && index >= 0 && index < 5 && m_treeItems[index] != nullptr &&
        TreeView_GetSelection(m_sidebar) != m_treeItems[index]) {
        TreeView_SelectItem(m_sidebar, m_treeItems[index]);
    }
}

std::wstring Win32App::editText(HWND edit) const {
    return windowText(edit);
}

void Win32App::startSpaceScan() {
    if (!m_scanner || m_scanRunning.load()) return;
    if (m_scanThread.joinable()) {
        m_scanner->requestCancel();
        m_scanThread.join();
    }
    std::filesystem::path root = pathFromText(editText(m_pathEdit));
    if (root.empty() && m_systemUtils) root = m_systemUtils->homeDirectory();
    if (root.empty()) {
        ::MessageBoxW(m_hwnd, L"Choose a folder or volume first.", L"RivaDisk",
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    ScanOptions options;
    options.root = root;
    options.stayOnOneFileSystem = false;
    options.includeHidden = true;
    m_scanRunning.store(true);
    if (m_scanButton != nullptr) ::EnableWindow(m_scanButton, FALSE);
    if (m_cancelButton != nullptr) ::EnableWindow(m_cancelButton, TRUE);
    setSpaceStatus(L"Scanning " + root.wstring() + L"…");
    setStatus(L"Scanning " + root.wstring() + L"…");

    auto lastProgress = std::chrono::steady_clock::now();
    auto progress = [this, lastProgress](const ScanProgress& value) mutable {
        const auto now = std::chrono::steady_clock::now();
        if (now - lastProgress < std::chrono::milliseconds(120)) return;
        lastProgress = now;
        {
            std::lock_guard<std::mutex> lock(m_progressMutex);
            m_progress = value;
        }
        ::PostMessageW(m_hwnd, kScanProgressMessage, 0, 0);
    };
    m_scanThread = std::thread([this, options, progress = std::move(progress)]() mutable {
        std::unique_ptr<ScanResult> result;
        try {
            result = std::make_unique<ScanResult>(m_scanner->scan(options, progress));
        } catch (const std::exception& exception) {
            result = std::make_unique<ScanResult>();
            result->error.message = exception.what();
        } catch (...) {
            result = std::make_unique<ScanResult>();
            result->error.message = "Unexpected scanner failure";
        }
        ScanResult* raw = result.release();
        if (::PostMessageW(m_hwnd, kScanDoneMessage, 0, reinterpret_cast<LPARAM>(raw)) == 0) {
            delete raw;
        }
    });
}

void Win32App::cancelSpaceScan() {
    if (m_scanner && m_scanRunning.load()) {
        m_scanner->requestCancel();
        setSpaceStatus(L"Cancelling scan…");
        setStatus(L"Cancelling scan…");
    }
}

void Win32App::finishSpaceScan(std::unique_ptr<ScanResult> result) {
    if (m_scanThread.joinable()) m_scanThread.join();
    m_scanRunning.store(false);
    if (m_scanButton != nullptr) ::EnableWindow(m_scanButton, TRUE);
    if (m_cancelButton != nullptr) ::EnableWindow(m_cancelButton, FALSE);
    if (!result) return;
    m_scanResult = std::move(result);
    const ScanResult& scan = *m_scanResult;
    if (!scan.tree.children.empty() || scan.tree.path.empty() == false) {
        m_treemap->setRoot(&scan.tree);
        populateSpaceList(&scan.tree);
        rebuildLargeFiles();
    }
    updateSpaceSummary();
    if (!scan.ok) {
        setStatus(L"Scan failed" + (scan.error.message.empty()
                                        ? std::wstring()
                                        : L": " + widen(scan.error.message)));
    } else if (scan.cancelled) {
        setStatus(L"Scan cancelled; showing partial results.");
    } else {
        setStatus(L"Scan complete · " + bytesText(scan.tree.allocatedSize) + L" · " +
                  std::to_wstring(scan.entriesVisited) + L" entries");
    }
}

void Win32App::updateSpaceSummary() {
    if (!m_scanResult) {
        setSpaceStatus(L"No scan yet. Choose a volume or folder and press Scan.");
        return;
    }
    const ScanResult& scan = *m_scanResult;
    std::wstring text = scan.root.wstring();
    text += L"   ·   ";
    text += bytesText(scan.tree.allocatedSize);
    text += L"   ·   ";
    text += std::to_wstring(scan.entriesVisited);
    text += L" entries";
    if (scan.coverage.omitted() != 0) {
        text += L"   ·   ";
        text += std::to_wstring(scan.coverage.omitted());
        text += L" unreadable / omitted";
    }
    if (scan.cancelled) text += L"   ·   cancelled";
    setSpaceStatus(text);
}

void Win32App::populateSpaceList(const FileNode* node) {
    if (m_spaceList == nullptr) return;
    ListView_DeleteAllItems(m_spaceList);
    m_spaceNodes.clear();
    m_listRoot = node;
    if (node == nullptr) return;
    for (const FileNode& child : node->children) {
        const int row = static_cast<int>(m_spaceNodes.size());
        m_spaceNodes.push_back(&child);
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = row;
        item.pszText = const_cast<LPWSTR>(widen(child.name).c_str());
        item.lParam = reinterpret_cast<LPARAM>(&child);
        // The text pointer above is only valid for this call; ListView copies it.
        const std::wstring name = child.name.empty() ? fileNameText(child.path) : widen(child.name);
        item.pszText = const_cast<LPWSTR>(name.c_str());
        const int inserted = ListView_InsertItem(m_spaceList, &item);
        if (inserted < 0) continue;
        setRow(m_spaceList, inserted, 1, bytesText(child.allocatedSize));
        setRow(m_spaceList, inserted, 2, std::to_wstring(child.fileCount));
        setRow(m_spaceList, inserted, 3, widen(fileKindName(child.kind)));
    }
}

void Win32App::selectSpaceRow(const FileNode* node) {
    if (m_spaceList == nullptr || node == nullptr) return;
    for (int row = 0; row < ListView_GetItemCount(m_spaceList); ++row) {
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (ListView_GetItem(m_spaceList, &item) == FALSE) continue;
        if (reinterpret_cast<const FileNode*>(item.lParam) == node) {
            ListView_SetItemState(m_spaceList, row, LVIS_SELECTED | LVIS_FOCUSED,
                                  LVIS_SELECTED | LVIS_FOCUSED);
            ListView_EnsureVisible(m_spaceList, row, FALSE);
            return;
        }
    }
}

void Win32App::onTreemapSelection(const FileNode* node) {
    if (node == nullptr) return;
    if (node->isDirectory()) {
        if (m_listRoot != node) populateSpaceList(node);
    } else {
        selectSpaceRow(node);
    }
}

void Win32App::onTreemapZoom(const FileNode* node) {
    if (node == nullptr) return;
    if (node->isDirectory()) populateSpaceList(node);
}

void Win32App::showSpaceListMenu(POINT screenPoint) {
    if (m_spaceList == nullptr) return;
    const int row = ListView_GetNextItem(m_spaceList, -1, LVNI_SELECTED);
    if (row < 0) return;
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (ListView_GetItem(m_spaceList, &item) == FALSE) return;
    const auto* node = reinterpret_cast<const FileNode*>(item.lParam);
    if (node == nullptr) return;
    HMENU menu = ::CreatePopupMenu();
    if (menu == nullptr) return;
    ::AppendMenuW(menu, MF_STRING, 1, L"Open in Explorer");
    ::AppendMenuW(menu, MF_STRING, 2, L"Copy path");
    const UINT command = ::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPoint.x,
                                          screenPoint.y, 0, m_hwnd, nullptr);
    ::DestroyMenu(menu);
    if (command == 1) openPathInExplorer(node->path);
    if (command == 2) copyPath(node->path);
}

void Win32App::showLargeListMenu(POINT screenPoint) {
    if (m_largeList == nullptr) return;
    const int row = ListView_GetNextItem(m_largeList, -1, LVNI_SELECTED);
    if (row < 0) return;
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (ListView_GetItem(m_largeList, &item) == FALSE) return;
    const auto index = static_cast<std::size_t>(item.lParam);
    if (index >= m_largeFiles.size()) return;
    const auto& entry = m_largeFiles[index];
    HMENU menu = ::CreatePopupMenu();
    if (menu == nullptr) return;
    ::AppendMenuW(menu, MF_STRING, 1, L"Open in Explorer");
    ::AppendMenuW(menu, MF_STRING, 2, L"Copy path");
    const UINT command = ::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPoint.x,
                                          screenPoint.y, 0, m_hwnd, nullptr);
    ::DestroyMenu(menu);
    if (command == 1) openPathInExplorer(entry.path);
    if (command == 2) copyPath(entry.path);
}

void Win32App::openPathInExplorer(const std::filesystem::path& path) {
    if (m_systemUtils && m_systemUtils->openInFileManager(path)) return;
    ::ShellExecuteW(m_hwnd, L"open", path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void Win32App::copyPath(const std::filesystem::path& path) {
    copyToClipboard(m_hwnd, path.wstring());
}

void Win32App::rebuildLargeFiles() {
    m_largeFiles.clear();
    if (!m_scanResult) return;
    LargeFileOptions options;
    options.maxResults = 500;
    m_largeFiles = findLargestFiles(m_scanResult->tree, options);
    populateLargeFiles();
}

void Win32App::populateLargeFiles() {
    if (m_largeList == nullptr) return;
    ListView_DeleteAllItems(m_largeList);
    for (std::size_t index = 0; index < m_largeFiles.size(); ++index) {
        const LargeFileEntry& entry = m_largeFiles[index];
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = static_cast<int>(index);
        const std::wstring name = entry.name.empty() ? fileNameText(entry.path) : widen(entry.name);
        item.pszText = const_cast<LPWSTR>(name.c_str());
        item.lParam = static_cast<LPARAM>(index);
        const int row = ListView_InsertItem(m_largeList, &item);
        if (row < 0) continue;
        setRow(m_largeList, row, 1, widen(fileCategoryName(entry.category)));
        setRow(m_largeList, row, 2, bytesText(entry.size));
        setRow(m_largeList, row, 3, std::to_wstring(entry.modifiedAtUnixNs));
        setRow(m_largeList, row, 4, entry.path.wstring());
    }
    ListView_SortItems(m_largeList, &Win32App::compareLargeFiles, reinterpret_cast<LPARAM>(this));
}

int CALLBACK Win32App::compareLargeFiles(LPARAM first, LPARAM second, LPARAM context) {
    auto* app = reinterpret_cast<Win32App*>(context);
    if (app == nullptr) return 0;
    const auto left = static_cast<std::size_t>(first);
    const auto right = static_cast<std::size_t>(second);
    if (left >= app->m_largeFiles.size() || right >= app->m_largeFiles.size()) return 0;
    const LargeFileEntry& a = app->m_largeFiles[left];
    const LargeFileEntry& b = app->m_largeFiles[right];
    int result = 0;
    switch (app->m_largeSortColumn) {
        case 0: {
            const std::wstring wa = widen(a.name);
            const std::wstring wb = widen(b.name);
            result = lstrcmpiW(wa.c_str(), wb.c_str());
            break;
        }
        case 1: {
            const std::wstring wa = widen(fileCategoryName(a.category));
            const std::wstring wb = widen(fileCategoryName(b.category));
            result = lstrcmpiW(wa.c_str(), wb.c_str());
            break;
        }
        case 2:
            result = a.size < b.size ? -1 : (a.size > b.size ? 1 : 0);
            break;
        case 3:
            result = a.modifiedAtUnixNs < b.modifiedAtUnixNs
                         ? -1
                         : (a.modifiedAtUnixNs > b.modifiedAtUnixNs ? 1 : 0);
            break;
        default: {
            const std::wstring wa = a.path.wstring();
            const std::wstring wb = b.path.wstring();
            result = lstrcmpiW(wa.c_str(), wb.c_str());
            break;
        }
    }
    if (result == 0) {
        const std::wstring wa = a.path.wstring();
        const std::wstring wb = b.path.wstring();
        result = lstrcmpiW(wa.c_str(), wb.c_str());
    }
    return app->m_largeSortAscending ? result : -result;
}

void Win32App::onListColumnClick(HWND list, int column) {
    if (list != m_largeList) return;
    if (column == m_largeSortColumn) {
        m_largeSortAscending = !m_largeSortAscending;
    } else {
        m_largeSortColumn = column;
        m_largeSortAscending = column != 2;
    }
    ListView_SortItems(m_largeList, &Win32App::compareLargeFiles, reinterpret_cast<LPARAM>(this));
}

void Win32App::onSpaceListDoubleClick() {
    const int row = ListView_GetNextItem(m_spaceList, -1, LVNI_SELECTED);
    if (row < 0) return;
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (ListView_GetItem(m_spaceList, &item) == FALSE) return;
    const auto* node = reinterpret_cast<const FileNode*>(item.lParam);
    if (node == nullptr) return;
    if (node->isDirectory()) {
        m_treemap->setZoomRoot(node);
        populateSpaceList(node);
    } else {
        openPathInExplorer(node->path);
    }
}

void Win32App::onLargeListDoubleClick() {
    const int row = ListView_GetNextItem(m_largeList, -1, LVNI_SELECTED);
    if (row < 0) return;
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (ListView_GetItem(m_largeList, &item) == FALSE) return;
    const auto index = static_cast<std::size_t>(item.lParam);
    if (index < m_largeFiles.size()) openPathInExplorer(m_largeFiles[index].path);
}

void Win32App::startCleanupScan() {
    if (!m_cleanup || m_cleanupRunning.load() || m_cleanupRules.empty()) {
        if (m_cleanupRules.empty()) setCleanupStatus(L"No Windows cleanup rules were loaded.");
        return;
    }
    if (m_cleanupThread.joinable()) m_cleanupThread.join();
    m_cleanupRunning.store(true);
    m_cleanupScan.reset();
    setCleanupStatus(L"Scanning cleanup rules…");
    m_cleanupThread = std::thread([this] {
        std::unique_ptr<CleanupScanResult> result;
        try {
            result = std::make_unique<CleanupScanResult>(m_cleanup->scanRules(m_cleanupRules));
        } catch (...) {
            result = std::make_unique<CleanupScanResult>();
            result->error.message = "Unexpected cleanup scan failure";
        }
        CleanupScanResult* raw = result.release();
        if (::PostMessageW(m_hwnd, kCleanupScanMessage, 0, reinterpret_cast<LPARAM>(raw)) == 0) {
            delete raw;
        }
    });
}

void Win32App::startProjectScan() {
    if (m_projectRules.empty() || m_projectRunning.load()) return;
    if (m_projectThread.joinable()) m_projectThread.join();
    std::filesystem::path root = pathFromText(editText(m_projectPathEdit));
    if (root.empty() && m_systemUtils) root = m_systemUtils->homeDirectory();
    if (root.empty()) return;
    m_projectRunning.store(true);
    if (m_projectScanButton != nullptr) ::EnableWindow(m_projectScanButton, FALSE);
    setCleanupStatus(L"Scanning project build artifacts in " + root.wstring() + L"…");
    m_projectThread = std::thread([this, root] {
        std::unique_ptr<ProjectArtifactScanResult> result;
        try {
            ProjectArtifactScanner scanner(m_projectRules, "windows");
            ProjectScanOptions options;
            options.root = root;
            options.maxDepth = 8;
            options.includeHidden = false;
            options.platform = "windows";
            result = std::make_unique<ProjectArtifactScanResult>(scanner.scan(options));
        } catch (...) {
            result = std::make_unique<ProjectArtifactScanResult>();
            result->error.message = "Unexpected project scan failure";
        }
        ProjectArtifactScanResult* raw = result.release();
        if (::PostMessageW(m_hwnd, kProjectDoneMessage, 0, reinterpret_cast<LPARAM>(raw)) == 0) {
            delete raw;
        }
    });
}

std::vector<CleanupItem> Win32App::checkedCleanupItems() const {
    std::vector<CleanupItem> items;
    if (!m_cleanupScan || m_cleanupList == nullptr) return items;
    for (int row = 0; row < ListView_GetItemCount(m_cleanupList); ++row) {
        if (ListView_GetCheckState(m_cleanupList, row) == FALSE) continue;
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (ListView_GetItem(m_cleanupList, &item) == FALSE) continue;
        const auto index = static_cast<std::size_t>(item.lParam);
        if (index >= m_cleanupScan->items.size()) continue;
        CleanupItem copy = m_cleanupScan->items[index];
        copy.selected = true;
        items.push_back(std::move(copy));
    }
    return items;
}

void Win32App::populateCleanup() {
    if (m_cleanupList == nullptr) return;
    ListView_DeleteAllItems(m_cleanupList);
    if (!m_cleanupScan) return;
    m_populatingCleanup = true;
    for (std::size_t index = 0; index < m_cleanupScan->items.size(); ++index) {
        const CleanupItem& itemData = m_cleanupScan->items[index];
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = static_cast<int>(index);
        const std::wstring title = widen(itemData.rule.title.empty() ? itemData.rule.id
                                                                     : itemData.rule.title);
        item.pszText = const_cast<LPWSTR>(title.c_str());
        item.lParam = static_cast<LPARAM>(index);
        const int row = ListView_InsertItem(m_cleanupList, &item);
        if (row < 0) continue;
        setRow(m_cleanupList, row, 1, bytesText(itemData.bytes));
        setRow(m_cleanupList, row, 2, riskName(itemData.risk));
        setRow(m_cleanupList, row, 3, cleanupStateName(itemData.state));
        setRow(m_cleanupList, row, 4, itemData.root.wstring());
        ListView_SetCheckState(m_cleanupList, row, itemData.selected || itemData.rule.defaultSelected);
    }
    m_populatingCleanup = false;
    std::wstring status = L"Windows rules: " + std::to_wstring(m_cleanupRules.size()) +
                          L" · project rules: " + std::to_wstring(m_projectRules.size());
    if (m_cleanupScan->ok) {
        status += L" · measured " + std::to_wstring(m_cleanupScan->items.size()) +
                  L" item(s), " + bytesText(m_cleanupScan->totalBytes);
    }
    setCleanupStatus(status);
}

void Win32App::onCleanupItemChanged() {
    if (m_populatingCleanup || !m_cleanupScan) return;
    const int row = ListView_GetNextItem(m_cleanupList, -1, LVNI_SELECTED);
    if (row < 0) return;
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (ListView_GetItem(m_cleanupList, &item) == FALSE) return;
    const auto index = static_cast<std::size_t>(item.lParam);
    if (index < m_cleanupScan->items.size()) {
        m_cleanupScan->items[index].selected =
            ListView_GetCheckState(m_cleanupList, row) != FALSE;
    }
}

void Win32App::runCleanup(bool permanent) {
    if (!m_cleanup || m_cleanupRunning.load()) return;
    auto items = checkedCleanupItems();
    if (items.empty()) {
        ::MessageBoxW(m_hwnd, L"Select at least one measured cleanup item.", L"RivaDisk",
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (permanent) {
        const int answer = ::MessageBoxW(
            m_hwnd,
            L"Permanent deletion bypasses the Recycle Bin and cannot be undone.\n\n"
            L"Delete the selected cleanup items permanently?",
            L"Confirm permanent deletion", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
        if (answer != IDYES) return;
    } else {
        const int answer = ::MessageBoxW(
            m_hwnd,
            L"Move the selected cleanup items to the Recycle Bin?\n\n"
            L"The default action is reversible.",
            L"Move to Recycle Bin", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1);
        if (answer != IDYES) return;
    }
    CleanupRequest request;
    request.items = std::move(items);
    request.dryRun = false;
    request.permanent = permanent;
    m_cleanupRunning.store(true);
    setCleanupStatus(permanent ? L"Permanently deleting selected items…"
                               : L"Moving selected items to Recycle Bin…");
    if (m_cleanupControls.size() > 2) {
        ::EnableWindow(m_cleanupControls[0], FALSE);
        ::EnableWindow(m_cleanupControls[1], FALSE);
        ::EnableWindow(m_cleanupControls[2], FALSE);
    }
    m_cleanupThread = std::thread([this, request = std::move(request)]() mutable {
        std::unique_ptr<CleanupOutcome> outcome;
        try {
            outcome = std::make_unique<CleanupOutcome>(m_cleanup->executeCleanup(request));
        } catch (...) {
            outcome = std::make_unique<CleanupOutcome>();
            outcome->error.message = "Unexpected cleanup failure";
        }
        CleanupOutcome* raw = outcome.release();
        if (::PostMessageW(m_hwnd, kCleanupDoneMessage, 0, reinterpret_cast<LPARAM>(raw)) == 0) {
            delete raw;
        }
    });
}

void Win32App::startDuplicateScan() {
    if (!m_duplicates || m_duplicateRunning.load()) return;
    if (m_duplicateThread.joinable()) m_duplicateThread.join();
    std::filesystem::path root = pathFromText(editText(m_dupPathEdit));
    if (root.empty() && m_systemUtils) root = m_systemUtils->homeDirectory();
    if (root.empty()) return;
    DuplicateScanOptions options;
    options.matchMode = DuplicateMatchMode::SameContent;
    options.minimumFileSize = 1;
    options.stayOnOneFileSystem = false;
    options.locations.push_back(ScanLocation{root, ScanLocationMode::Include});
    m_duplicateRunning.store(true);
    setDuplicateStatus(L"Scanning for duplicates in " + root.wstring() + L"…");
    m_duplicateThread = std::thread([this, options] {
        std::unique_ptr<DuplicateScanResult> result;
        try {
            result = std::make_unique<DuplicateScanResult>(m_duplicates->scan(options));
        } catch (...) {
            result = std::make_unique<DuplicateScanResult>();
            result->error.message = "Unexpected duplicate scan failure";
        }
        DuplicateScanResult* raw = result.release();
        if (::PostMessageW(m_hwnd, kDuplicateDoneMessage, 0, reinterpret_cast<LPARAM>(raw)) == 0) {
            delete raw;
        }
    });
}

void Win32App::populateDuplicates() {
    if (m_dupList == nullptr) return;
    ListView_DeleteAllItems(m_dupList);
    m_duplicateRows.clear();
    if (!m_duplicateResult) return;
    m_populatingDuplicates = true;
    int row = 0;
    for (std::size_t groupIndex = 0; groupIndex < m_duplicateResult->groups.size(); ++groupIndex) {
        const DuplicateGroup& group = m_duplicateResult->groups[groupIndex];
        for (std::size_t entryIndex = 0; entryIndex < group.entries.size(); ++entryIndex) {
            const DuplicateFileEntry& entry = group.entries[entryIndex];
            m_duplicateRows.push_back(DuplicateRow{groupIndex, entryIndex});
            LVITEMW item{};
            item.mask = LVIF_TEXT | LVIF_PARAM;
            item.iItem = row;
            const std::wstring groupText = std::to_wstring(groupIndex + 1);
            item.pszText = const_cast<LPWSTR>(groupText.c_str());
            item.lParam = static_cast<LPARAM>(m_duplicateRows.size() - 1);
            const int inserted = ListView_InsertItem(m_dupList, &item);
            if (inserted < 0) continue;
            setRow(m_dupList, inserted, 1, fileNameText(entry.path));
            setRow(m_dupList, inserted, 2, bytesText(entry.bytes));
            setRow(m_dupList, inserted, 3, entry.keepRecommended ? L"Keep" : L"");
            setRow(m_dupList, inserted, 4, entry.path.wstring());
            ListView_SetCheckState(m_dupList, inserted, entry.keepRecommended ? FALSE : TRUE);
            ++row;
        }
    }
    m_populatingDuplicates = false;
}

void Win32App::smartSelectDuplicates() {
    if (!m_duplicateResult || m_dupList == nullptr) return;
    m_populatingDuplicates = true;
    for (int row = 0; row < ListView_GetItemCount(m_dupList); ++row) {
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (ListView_GetItem(m_dupList, &item) == FALSE) continue;
        const auto index = static_cast<std::size_t>(item.lParam);
        if (index >= m_duplicateRows.size()) continue;
        const DuplicateRow& duplicate = m_duplicateRows[index];
        if (duplicate.group >= m_duplicateResult->groups.size()) continue;
        const DuplicateGroup& group = m_duplicateResult->groups[duplicate.group];
        if (duplicate.entry >= group.entries.size()) continue;
        ListView_SetCheckState(m_dupList, row,
                               group.entries[duplicate.entry].keepRecommended ? FALSE : TRUE);
    }
    m_populatingDuplicates = false;
    setDuplicateStatus(L"Smart selection keeps at least one copy in every group.");
}

void Win32App::trashSelectedDuplicates() {
    if (!m_trash || !m_duplicateResult || m_dupList == nullptr) return;
    struct SelectedDuplicate {
        std::size_t group = 0;
        std::size_t entry = 0;
        std::filesystem::path path;
    };
    std::vector<SelectedDuplicate> selected;
    for (int row = 0; row < ListView_GetItemCount(m_dupList); ++row) {
        if (ListView_GetCheckState(m_dupList, row) == FALSE) continue;
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (ListView_GetItem(m_dupList, &item) == FALSE) continue;
        const auto index = static_cast<std::size_t>(item.lParam);
        if (index >= m_duplicateRows.size()) continue;
        const DuplicateRow& duplicate = m_duplicateRows[index];
        if (duplicate.group >= m_duplicateResult->groups.size()) continue;
        const DuplicateGroup& group = m_duplicateResult->groups[duplicate.group];
        if (duplicate.entry < group.entries.size()) {
            selected.push_back(SelectedDuplicate{duplicate.group, duplicate.entry,
                                                 group.entries[duplicate.entry].path});
        }
    }
    // A manual "select all" must never remove every copy in a group.
    for (std::size_t groupIndex = 0; groupIndex < m_duplicateResult->groups.size(); ++groupIndex) {
        const DuplicateGroup& group = m_duplicateResult->groups[groupIndex];
        std::size_t selectedInGroup = 0;
        for (const SelectedDuplicate& entry : selected) {
            if (entry.group == groupIndex) ++selectedInGroup;
        }
        if (selectedInGroup < group.entries.size() || group.entries.empty()) continue;
        auto keep = selected.end();
        for (auto it = selected.begin(); it != selected.end(); ++it) {
            if (it->group == groupIndex && group.entries[it->entry].keepRecommended) {
                keep = it;
                break;
            }
        }
        if (keep == selected.end()) {
            for (auto it = selected.begin(); it != selected.end(); ++it) {
                if (it->group == groupIndex) {
                    keep = it;
                    break;
                }
            }
        }
        if (keep != selected.end()) selected.erase(keep);
    }
    if (selected.empty()) {
        ::MessageBoxW(m_hwnd, L"Select duplicate files to move to the Recycle Bin.", L"RivaDisk",
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    const std::wstring question =
        L"Move " + std::to_wstring(selected.size()) +
        L" selected duplicate file(s) to the Recycle Bin?\n\nSmart Select keeps at least one copy "
        L"in each group.";
    const int answer = ::MessageBoxW(m_hwnd, question.c_str(), L"Move duplicates to Recycle Bin",
                                     MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1);
    if (answer != IDYES) return;
    std::size_t failures = 0;
    for (const SelectedDuplicate& entry : selected) {
        std::string error;
        if (!m_trash->moveToTrash(entry.path, &error)) ++failures;
    }
    std::wstring message = L"Moved " + std::to_wstring(selected.size() - failures) +
                           L" duplicate file(s) to the Recycle Bin.";
    if (failures != 0) message += L" " + std::to_wstring(failures) + L" failed.";
    ::MessageBoxW(m_hwnd, message.c_str(), L"RivaDisk duplicates", MB_OK | MB_ICONINFORMATION);
    setDuplicateStatus(message);
    startDuplicateScan();
}

void Win32App::onDuplicateItemChanged() {
    if (m_populatingDuplicates || m_dupList == nullptr) return;
    std::size_t selected = 0;
    for (int row = 0; row < ListView_GetItemCount(m_dupList); ++row) {
        if (ListView_GetCheckState(m_dupList, row) != FALSE) ++selected;
    }
    setDuplicateStatus(L"Selected " + std::to_wstring(selected) +
                        L" duplicate file(s) for Recycle Bin removal.");
}

void Win32App::refreshApps() {
    if (!m_apps) return;
    const AppInventoryResult result = m_apps->listApplications();
    m_installedApps = result.apps;
    populateApps();
    if (!result.ok && !result.error.message.empty()) {
        setStartupStatus(L"App inventory failed: " + widen(result.error.message));
    } else {
        setStartupStatus(L"Installed applications: " + std::to_wstring(m_installedApps.size()));
    }
}

void Win32App::populateApps() {
    if (m_appsList == nullptr) return;
    ListView_DeleteAllItems(m_appsList);
    for (std::size_t index = 0; index < m_installedApps.size(); ++index) {
        const InstalledApp& app = m_installedApps[index];
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = static_cast<int>(index);
        const std::wstring name = widen(app.name);
        item.pszText = const_cast<LPWSTR>(name.c_str());
        item.lParam = static_cast<LPARAM>(index);
        const int row = ListView_InsertItem(m_appsList, &item);
        if (row < 0) continue;
        setRow(m_appsList, row, 1, widen(app.version));
        setRow(m_appsList, row, 2, widen(app.publisher));
        setRow(m_appsList, row, 3, appSourceName(app.source));
        setRow(m_appsList, row, 4, app.execPath.wstring());
    }
}

void Win32App::refreshStartup() {
    if (!m_startup) return;
    const StartupListResult result = m_startup->listEntries();
    m_startupEntries = result.entries;
    populateStartup();
    if (!result.ok && !result.error.message.empty()) {
        setStartupStatus(L"Startup inventory failed: " + widen(result.error.message));
    } else {
        setStartupStatus(L"Startup items: " + std::to_wstring(m_startupEntries.size()) +
                          L" · select one and use Enable / disable.");
    }
}

void Win32App::populateStartup() {
    if (m_startupList == nullptr) return;
    ListView_DeleteAllItems(m_startupList);
    for (std::size_t index = 0; index < m_startupEntries.size(); ++index) {
        const StartupEntry& entry = m_startupEntries[index];
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = static_cast<int>(index);
        const std::wstring name = widen(entry.name);
        item.pszText = const_cast<LPWSTR>(name.c_str());
        item.lParam = static_cast<LPARAM>(index);
        const int row = ListView_InsertItem(m_startupList, &item);
        if (row < 0) continue;
        setRow(m_startupList, row, 1, startupKindName(entry.kind));
        setRow(m_startupList, row, 2, startupScopeName(entry.scope));
        setRow(m_startupList, row, 3, entry.enabled ? L"Enabled" : L"Disabled");
        setRow(m_startupList, row, 4, widen(entry.command));
    }
}

void Win32App::toggleStartup() {
    if (!m_startup || m_startupList == nullptr) return;
    const int row = ListView_GetNextItem(m_startupList, -1, LVNI_SELECTED);
    if (row < 0) return;
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (ListView_GetItem(m_startupList, &item) == FALSE) return;
    const auto index = static_cast<std::size_t>(item.lParam);
    if (index >= m_startupEntries.size()) return;
    const StartupEntry& entry = m_startupEntries[index];
    if (!entry.canToggle) {
        ::MessageBoxW(m_hwnd, L"This startup item is system-scoped and read-only.", L"RivaDisk",
                      MB_OK | MB_ICONINFORMATION);
        return;
    }
    const StartupActionResult result = m_startup->setEnabled(entry, !entry.enabled);
    if (!result.ok) {
        ::MessageBoxW(m_hwnd,
                      (L"Could not change the startup item: " + widen(result.error.message)).c_str(),
                      L"RivaDisk", MB_OK | MB_ICONWARNING);
    }
    refreshStartup();
}

void Win32App::onCommand(int id, int notification) {
    if (id == IdVolume && notification == CBN_SELCHANGE) {
        const int selected = ComboBox_GetCurSel(m_volumeCombo);
        if (selected >= 0 && static_cast<std::size_t>(selected) < m_volumes.size()) {
            ::SetWindowTextW(m_pathEdit, m_volumes[static_cast<std::size_t>(selected)].mountPoint.wstring().c_str());
        }
        return;
    }
    if (notification != BN_CLICKED && id != IdVolume) return;
    switch (id) {
        case IdScan:
            startSpaceScan();
            break;
        case IdCancel:
            cancelSpaceScan();
            break;
        case IdUp:
            if (m_treemap) m_treemap->up();
            break;
        case IdReset:
            if (m_treemap) m_treemap->reset();
            break;
        case IdLargeScan:
            startSpaceScan();
            showPage(Page::Analysis);
            break;
        case IdCleanupScan:
            startCleanupScan();
            break;
        case IdCleanupProjectScan:
            startProjectScan();
            break;
        case IdCleanupTrash:
            runCleanup(false);
            break;
        case IdCleanupDelete:
            runCleanup(true);
            break;
        case IdDupScan:
            startDuplicateScan();
            break;
        case IdDupSmart:
            smartSelectDuplicates();
            break;
        case IdDupTrash:
            trashSelectedDuplicates();
            break;
        case IdAppsRefresh:
            refreshApps();
            break;
        case IdStartupRefresh:
            refreshStartup();
            break;
        case IdStartupToggle:
            toggleStartup();
            break;
        default:
            break;
    }
}

void Win32App::onNotify(LPARAM lParam) {
    auto* header = reinterpret_cast<NMHDR*>(lParam);
    if (header == nullptr) return;
    if (header->hwndFrom == m_sidebar && header->code == TVN_SELCHANGEDW) {
        auto* tree = reinterpret_cast<NMTREEVIEWW*>(lParam);
        showPage(static_cast<Page>(tree->itemNew.lParam));
        return;
    }
    if (header->code == LVN_COLUMNCLICK) {
        auto* list = reinterpret_cast<NMLISTVIEW*>(lParam);
        onListColumnClick(list->hdr.hwndFrom, list->iSubItem);
        return;
    }
    if (header->code == LVN_ITEMCHANGED) {
        auto* list = reinterpret_cast<NMLISTVIEW*>(lParam);
        if (list->hdr.hwndFrom == m_spaceList && (list->uNewState & LVIS_SELECTED) != 0) {
            LVITEMW item{};
            item.mask = LVIF_PARAM;
            item.iItem = list->iItem;
            if (ListView_GetItem(m_spaceList, &item) != FALSE) {
                const auto* node = reinterpret_cast<const FileNode*>(item.lParam);
                if (m_treemap && node != nullptr) m_treemap->setSelected(node);
            }
        } else if (list->hdr.hwndFrom == m_cleanupList) {
            onCleanupItemChanged();
        } else if (list->hdr.hwndFrom == m_dupList) {
            onDuplicateItemChanged();
        }
        return;
    }
    if (header->code == NM_DBLCLK) {
        if (header->hwndFrom == m_spaceList) onSpaceListDoubleClick();
        if (header->hwndFrom == m_largeList) onLargeListDoubleClick();
        return;
    }
    if (header->code == NM_RCLICK) {
        POINT point{};
        ::GetCursorPos(&point);
        if (header->hwndFrom == m_spaceList) showSpaceListMenu(point);
        if (header->hwndFrom == m_largeList) showLargeListMenu(point);
        return;
    }
    if (header->code == NM_SETFOCUS || header->code == NM_KILLFOCUS) return;
}

void Win32App::shutdownWorkers() {
    if (m_scanThread.joinable()) {
        if (m_scanner) m_scanner->requestCancel();
        m_scanThread.join();
        m_scanRunning.store(false);
    }
    if (m_cleanupThread.joinable()) {
        if (m_cleanup) m_cleanup->requestCancel();
        m_cleanupThread.join();
        m_cleanupRunning.store(false);
    }
    if (m_duplicateThread.joinable()) {
        if (m_duplicates) m_duplicates->requestCancel();
        m_duplicateThread.join();
        m_duplicateRunning.store(false);
    }
    if (m_projectThread.joinable()) {
        m_projectThread.join();
        m_projectRunning.store(false);
    }
}

}  // namespace rivadisk::win32
