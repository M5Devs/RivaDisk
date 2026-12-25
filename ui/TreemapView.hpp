// RivaDisk - GPLv3 - see LICENSE
// Squarified treemap with an offscreen pixmap cache. All expensive drawing is
// done once per size/root change; hover and selection only paint two outlines.

#pragma once

#include <QColor>
#include <QPixmap>
#include <QRectF>
#include <QWidget>

#include <vector>

#include "core/FileNode.hpp"

class QContextMenuEvent;
class QMouseEvent;
class QResizeEvent;

namespace rivadisk {
class ISystemUtils;
}

namespace rivadisk::ui {

class TreemapView final : public QWidget {
    Q_OBJECT

public:
    explicit TreemapView(ISystemUtils* systemUtils, QWidget* parent = nullptr);

    /// Full tree. Resets zoom to this node.
    void setRoot(const FileNode* root);
    /// Changes the visible zoom root without emitting zoomChanged.
    void setZoomRoot(const FileNode* node);
    void zoomTo(const FileNode* node);
    void zoomUp();
    void resetZoom();

    [[nodiscard]] const FileNode* currentRoot() const noexcept { return m_zoomRoot; }
    [[nodiscard]] bool canZoomUp() const noexcept {
        return m_zoomRoot != nullptr && m_root != nullptr && m_zoomRoot != m_root;
    }

    void selectNode(const FileNode* node);

    [[nodiscard]] QSize minimumSizeHint() const override;
    [[nodiscard]] QSize sizeHint() const override;

signals:
    void nodeSelected(const rivadisk::FileNode* node);
    void zoomChanged(const rivadisk::FileNode* node);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    struct Tile {
        QRectF rect;
        const FileNode* node = nullptr;
        QColor color;
    };

    void invalidate();
    void rebuildTiles();
    void renderCache();
    [[nodiscard]] const Tile* tileAt(const QPointF& position) const;
    [[nodiscard]] const FileNode* parentOf(const FileNode* node) const;
    [[nodiscard]] QString tooltipFor(const Tile& tile) const;

    const FileNode* m_root = nullptr;
    const FileNode* m_zoomRoot = nullptr;
    const FileNode* m_selected = nullptr;
    const FileNode* m_hovered = nullptr;
    ISystemUtils* m_systemUtils = nullptr;

    std::vector<Tile> m_tiles;
    QPixmap m_cache;
    bool m_dirty = true;
};

}  // namespace rivadisk::ui
