// RivaDisk - GPLv3 - see LICENSE

#include "win32/Win32Treemap.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <utility>

#include <shellapi.h>

#include "core/TreemapLayout.hpp"
#include "win32/Win32Util.hpp"

namespace rivadisk::win32 {
namespace {

COLORREF tileColor(const FileNode& node) {
    static constexpr COLORREF palette[] = {
        RGB(59, 92, 134),  RGB(67, 112, 104), RGB(122, 91, 129),
        RGB(137, 94, 71),  RGB(74, 105, 145), RGB(93, 126, 78),
        RGB(117, 80, 91),  RGB(68, 100, 122),
    };
    if (node.isRegularFile()) return RGB(55, 65, 84);
    const std::size_t hash = std::hash<std::wstring>{}(widen(node.name));
    return palette[hash % (sizeof(palette) / sizeof(palette[0]))];
}

COLORREF lighten(COLORREF color, int amount) {
    const auto channel = [amount](BYTE value) {
        return static_cast<BYTE>(std::min(255, static_cast<int>(value) + amount));
    };
    return RGB(channel(GetRValue(color)), channel(GetGValue(color)), channel(GetBValue(color)));
}

}  // namespace

bool Win32Treemap::registerClass(HINSTANCE instance) {
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof(cls);
    cls.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    cls.lpfnWndProc = &Win32Treemap::windowProc;
    cls.hInstance = instance;
    cls.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    cls.hbrBackground = nullptr;
    cls.lpszClassName = kWindowClass;
    return ::RegisterClassExW(&cls) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

Win32Treemap::Win32Treemap(HWND parent, int id, HINSTANCE instance) {
    m_hwnd = ::CreateWindowExW(WS_EX_CLIENTEDGE, kWindowClass, L"",
                               WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, parent,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance,
                               nullptr);
    if (m_hwnd == nullptr) return;
    ::SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    m_tooltip = ::CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                  WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT,
                                  CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, parent, nullptr,
                                  instance, nullptr);
    if (m_tooltip != nullptr) {
        TOOLINFOW tool{};
        tool.cbSize = sizeof(tool);
        tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        tool.hwnd = m_hwnd;
        tool.uId = reinterpret_cast<UINT_PTR>(m_hwnd);
        tool.lpszText = const_cast<LPWSTR>(L"");
        ::SendMessageW(m_tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
        ::SendMessageW(m_tooltip, TTM_SETMAXTIPWIDTH, 0, 360);
    }
    recreateFont();
}

Win32Treemap::~Win32Treemap() {
    if (m_tooltip != nullptr) ::DestroyWindow(m_tooltip);
    if (m_font != nullptr) ::DeleteObject(m_font);
    if (m_hwnd != nullptr) ::DestroyWindow(m_hwnd);
}

void Win32Treemap::recreateFont() {
    if (m_hwnd == nullptr) return;
    m_dpi = dpiForWindow(m_hwnd);
    if (m_dpi == 0) m_dpi = 96;
    if (m_font != nullptr) ::DeleteObject(m_font);
    m_font = ::CreateFontW(-::MulDiv(9, static_cast<int>(m_dpi), 96), 0, 0, 0, FW_NORMAL, FALSE,
                           FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    if (m_font != nullptr) {
        ::SendMessageW(m_hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(m_font), TRUE);
    }
}

void Win32Treemap::rebuildParentMap(const FileNode& node) {
    for (const FileNode& child : node.children) {
        m_parents.emplace_back(&child, &node);
        rebuildParentMap(child);
    }
}

void Win32Treemap::setRoot(const FileNode* root) {
    m_root = root;
    m_zoomRoot = root;
    m_selected = nullptr;
    m_hover = nullptr;
    m_parents.clear();
    if (root != nullptr) rebuildParentMap(*root);
    ::InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Win32Treemap::setZoomRoot(const FileNode* root) {
    if (root == nullptr) return;
    m_zoomRoot = root;
    m_selected = nullptr;
    m_hover = nullptr;
    ::InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Win32Treemap::setSelected(const FileNode* node) {
    if (m_selected == node) return;
    m_selected = node;
    ::InvalidateRect(m_hwnd, nullptr, FALSE);
}

void Win32Treemap::up() {
    if (m_root == nullptr || m_zoomRoot == nullptr || m_zoomRoot == m_root) return;
    for (const auto& entry : m_parents) {
        if (entry.first == m_zoomRoot) {
            setZoomRoot(entry.second);
            notifySelection();
            return;
        }
    }
}

void Win32Treemap::reset() {
    if (m_root == nullptr) return;
    setZoomRoot(m_root);
    notifySelection();
}

void Win32Treemap::layoutTiles() {
    m_tiles.clear();
    if (m_zoomRoot == nullptr) return;

    RECT client{};
    ::GetClientRect(m_hwnd, &client);
    const double margin = 4.0;
    const TreemapRect bounds{
        margin, margin,
        std::max(0.0, static_cast<double>(client.right - client.left) - margin * 2.0),
        std::max(0.0, static_cast<double>(client.bottom - client.top) - margin * 2.0)};
    if (bounds.width <= 0.0 || bounds.height <= 0.0) return;

    std::vector<const FileNode*> nodes;
    std::vector<double> values;
    if (m_zoomRoot->children.empty()) {
        nodes.push_back(m_zoomRoot);
    } else {
        for (const FileNode& child : m_zoomRoot->children) {
            const ByteCount weight = child.allocatedSize != 0 ? child.allocatedSize : child.size;
            if (weight == 0) continue;
            nodes.push_back(&child);
            values.push_back(static_cast<double>(weight));
        }
    }
    if (values.empty()) return;
    const std::vector<TreemapPlacement> placements = squarify(values, bounds);
    for (const TreemapPlacement& placement : placements) {
        if (placement.index >= nodes.size()) continue;
        const FileNode* node = nodes[placement.index];
        RECT rect{};
        rect.left = client.left + static_cast<LONG>(std::lround(placement.rect.x));
        rect.top = client.top + static_cast<LONG>(std::lround(placement.rect.y));
        rect.right = rect.left + static_cast<LONG>(std::lround(placement.rect.width));
        rect.bottom = rect.top + static_cast<LONG>(std::lround(placement.rect.height));
        if (rect.right <= rect.left || rect.bottom <= rect.top) continue;
        m_tiles.push_back(Tile{node, rect, tileColor(*node)});
    }
}

void Win32Treemap::paint(HDC target) {
    RECT client{};
    ::GetClientRect(m_hwnd, &client);
    HDC memory = ::CreateCompatibleDC(target);
    HBITMAP bitmap = ::CreateCompatibleBitmap(target, client.right, client.bottom);
    if (memory == nullptr || bitmap == nullptr) {
        if (bitmap != nullptr) ::DeleteObject(bitmap);
        if (memory != nullptr) ::DeleteDC(memory);
        return;
    }
    HGDIOBJ oldBitmap = ::SelectObject(memory, bitmap);
    HBRUSH background = ::CreateSolidBrush(RGB(24, 29, 39));
    ::FillRect(memory, &client, background);
    ::DeleteObject(background);

    layoutTiles();
    ::SetBkMode(memory, TRANSPARENT);
    const HFONT oldFont = static_cast<HFONT>(::SelectObject(memory, m_font));
    for (const Tile& tile : m_tiles) {
        COLORREF color = tile.color;
        if (tile.node == m_hover) color = lighten(color, 24);
        HBRUSH brush = ::CreateSolidBrush(color);
        ::FillRect(memory, &tile.rect, brush);
        ::DeleteObject(brush);

        if (tile.node == m_selected) {
            HPEN pen = ::CreatePen(PS_SOLID, 2, RGB(236, 190, 96));
            HGDIOBJ oldPen = ::SelectObject(memory, pen);
            HGDIOBJ oldBrush = ::SelectObject(memory, ::GetStockObject(HOLLOW_BRUSH));
            ::Rectangle(memory, tile.rect.left, tile.rect.top, tile.rect.right, tile.rect.bottom);
            ::SelectObject(memory, oldBrush);
            ::SelectObject(memory, oldPen);
            ::DeleteObject(pen);
        } else {
            HPEN pen = ::CreatePen(PS_SOLID, 1, RGB(16, 20, 28));
            HGDIOBJ oldPen = ::SelectObject(memory, pen);
            HGDIOBJ oldBrush = ::SelectObject(memory, ::GetStockObject(HOLLOW_BRUSH));
            ::Rectangle(memory, tile.rect.left, tile.rect.top, tile.rect.right, tile.rect.bottom);
            ::SelectObject(memory, oldBrush);
            ::SelectObject(memory, oldPen);
            ::DeleteObject(pen);
        }

        const int width = tile.rect.right - tile.rect.left;
        const int height = tile.rect.bottom - tile.rect.top;
        if (width > 36 && height > 18) {
            ::SetTextColor(memory, RGB(238, 242, 248));
            RECT text = tile.rect;
            ::InflateRect(&text, -4, -2);
            const std::wstring name = widen(tile.node->name);
            ::DrawTextW(memory, name.c_str(), -1, &text,
                        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        if (width > 70 && height > 45) {
            ::SetTextColor(memory, RGB(204, 214, 230));
            RECT text = tile.rect;
            ::InflateRect(&text, -4, -2);
            text.top = text.bottom - 16;
            const std::wstring size = bytesText(tile.node->allocatedSize);
            ::DrawTextW(memory, size.c_str(), -1, &text,
                        DT_CENTER | DT_BOTTOM | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }
    if (m_tiles.empty()) {
        ::SetTextColor(memory, RGB(150, 163, 184));
        RECT empty = client;
        ::DrawTextW(memory, L"Scan a folder to see its treemap.", -1, &empty,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    ::SelectObject(memory, oldFont);
    ::BitBlt(target, 0, 0, client.right, client.bottom, memory, 0, 0, SRCCOPY);
    ::SelectObject(memory, oldBitmap);
    ::DeleteObject(bitmap);
    ::DeleteDC(memory);
}

const FileNode* Win32Treemap::nodeAt(POINT clientPoint) const {
    for (auto it = m_tiles.rbegin(); it != m_tiles.rend(); ++it) {
        if (::PtInRect(&it->rect, clientPoint)) return it->node;
    }
    return nullptr;
}

void Win32Treemap::updateTooltip(const FileNode* node) {
    if (m_tooltip == nullptr) return;
    std::wstring text;
    if (node != nullptr) {
        text = fileNameText(node->path);
        text += L"\n";
        text += bytesText(node->allocatedSize);
        if (node->isDirectory()) {
            text += L" · ";
            text += std::to_wstring(node->fileCount);
            text += L" files";
        }
    }
    TOOLINFOW tool{};
    tool.cbSize = sizeof(tool);
    tool.hwnd = m_hwnd;
    tool.uId = reinterpret_cast<UINT_PTR>(m_hwnd);
    tool.lpszText = const_cast<LPWSTR>(text.c_str());
    ::SendMessageW(m_tooltip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
}

void Win32Treemap::notifySelection() {
    ::SendMessageW(::GetParent(m_hwnd), kTreemapSelectMessage, 0,
                   reinterpret_cast<LPARAM>(m_selected));
}

bool Win32Treemap::openNode(const FileNode& node) const {
    const std::wstring path = node.path.wstring();
    if (path.empty()) return false;
    if (node.isDirectory()) {
        return reinterpret_cast<INT_PTR>(::ShellExecuteW(nullptr, L"open", path.c_str(), nullptr,
                                                        nullptr, SW_SHOWNORMAL)) > 32;
    }
    std::wstring arguments = L"/select,\"";
    arguments += path;
    arguments += L"\"";
    return reinterpret_cast<INT_PTR>(::ShellExecuteW(nullptr, L"open", L"explorer.exe",
                                                    arguments.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
}

void Win32Treemap::openContextMenu(POINT screenPoint) {
    if (m_selected == nullptr) return;
    HMENU menu = ::CreatePopupMenu();
    if (menu == nullptr) return;
    ::AppendMenuW(menu, MF_STRING, 1, L"Open in Explorer");
    ::AppendMenuW(menu, MF_STRING, 2, L"Copy path");
    const UINT command = ::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPoint.x,
                                          screenPoint.y, 0, m_hwnd, nullptr);
    ::DestroyMenu(menu);
    if (command == 1) {
        (void)openNode(*m_selected);
    } else if (command == 2) {
        copyToClipboard(m_hwnd, m_selected->path.wstring());
    }
}

LRESULT CALLBACK Win32Treemap::windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<Win32Treemap*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr) return self->handleMessage(hwnd, message, wParam, lParam);
    return ::DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT Win32Treemap::handleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paintStruct{};
            HDC dc = ::BeginPaint(hwnd, &paintStruct);
            paint(dc);
            ::EndPaint(hwnd, &paintStruct);
            return 0;
        }
        case WM_SIZE:
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_MOUSEMOVE: {
            if (!m_trackingMouse) {
                TRACKMOUSEEVENT track{};
                track.cbSize = sizeof(track);
                track.dwFlags = TME_LEAVE;
                track.hwndTrack = hwnd;
                ::TrackMouseEvent(&track);
                m_trackingMouse = true;
            }
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const FileNode* node = nodeAt(point);
            if (node != m_hover) {
                m_hover = node;
                updateTooltip(node);
                ::InvalidateRect(hwnd, nullptr, FALSE);
            }
            ::SetCursor(::LoadCursorW(nullptr, node != nullptr ? IDC_HAND : IDC_ARROW));
            return 0;
        }
        case WM_MOUSELEAVE:
            m_trackingMouse = false;
            m_hover = nullptr;
            updateTooltip(nullptr);
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP: {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            setSelected(nodeAt(point));
            notifySelection();
            ::SetFocus(hwnd);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const FileNode* node = nodeAt(point);
            if (node != nullptr && node->isDirectory() && !node->children.empty()) {
                setZoomRoot(node);
                ::SendMessageW(::GetParent(hwnd), kTreemapZoomMessage, 0,
                               reinterpret_cast<LPARAM>(node));
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            const POINT client{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            POINT screen = client;
            ::ClientToScreen(hwnd, &screen);
            setSelected(nodeAt(client));
            notifySelection();
            openContextMenu(screen);
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_BACK || wParam == VK_ESCAPE) {
                up();
                ::SendMessageW(::GetParent(hwnd), kTreemapZoomMessage, 0,
                               reinterpret_cast<LPARAM>(m_zoomRoot));
            }
            return 0;
        case WM_DPICHANGED:
            recreateFont();
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        default:
            return ::DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

}  // namespace rivadisk::win32
