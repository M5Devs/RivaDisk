// RivaDisk - GPLv3 - see LICENSE
// Double-buffered GDI treemap. It consumes core/TreemapLayout and raw
// FileNode pointers owned by the caller's scan result.

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>

#include <utility>
#include <vector>

#include "core/FileNode.hpp"

namespace rivadisk::win32 {

inline constexpr UINT kTreemapSelectMessage = WM_APP + 1;
inline constexpr UINT kTreemapZoomMessage = WM_APP + 2;

class Win32Treemap final {
public:
    static constexpr const wchar_t* kWindowClass = L"RivaDiskTreemap";
    static bool registerClass(HINSTANCE instance);

    Win32Treemap(HWND parent, int id, HINSTANCE instance);
    ~Win32Treemap();

    Win32Treemap(const Win32Treemap&) = delete;
    Win32Treemap& operator=(const Win32Treemap&) = delete;

    [[nodiscard]] HWND hwnd() const noexcept { return m_hwnd; }
    [[nodiscard]] const FileNode* root() const noexcept { return m_root; }
    [[nodiscard]] const FileNode* zoomRoot() const noexcept { return m_zoomRoot; }
    [[nodiscard]] const FileNode* selected() const noexcept { return m_selected; }

    void setRoot(const FileNode* root);
    void setZoomRoot(const FileNode* root);
    void setSelected(const FileNode* node);
    void up();
    void reset();

private:
    struct Tile {
        const FileNode* node = nullptr;
        RECT rect{};
        COLORREF color = RGB(40, 48, 62);
    };

    static LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    void recreateFont();
    void rebuildParentMap(const FileNode& node);
    void layoutTiles();
    void paint(HDC target);
    void updateTooltip(const FileNode* node);
    void notifySelection();
    void openContextMenu(POINT screenPoint);
    [[nodiscard]] const FileNode* nodeAt(POINT clientPoint) const;
    [[nodiscard]] bool openNode(const FileNode& node) const;

    HWND m_hwnd = nullptr;
    HWND m_tooltip = nullptr;
    HFONT m_font = nullptr;
    UINT m_dpi = 96;
    const FileNode* m_root = nullptr;
    const FileNode* m_zoomRoot = nullptr;
    const FileNode* m_selected = nullptr;
    const FileNode* m_hover = nullptr;
    std::vector<Tile> m_tiles;
    std::vector<std::pair<const FileNode*, const FileNode*>> m_parents;
    bool m_trackingMouse = false;
};

}  // namespace rivadisk::win32
