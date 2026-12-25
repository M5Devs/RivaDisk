// RivaDisk - GPLv3 - see LICENSE
// Interactive sunburst: concentric rings, hover tooltips and drill-down.

#pragma once

#include <QColor>
#include <QPixmap>
#include <QWidget>

#include <vector>

#include "core/FileNode.hpp"

class QMouseEvent;
class QResizeEvent;

namespace rivadisk {
class ISystemUtils;
}

namespace rivadisk::ui {

class SunburstView final : public QWidget {
    Q_OBJECT

public:
    explicit SunburstView(ISystemUtils* systemUtils, QWidget* parent = nullptr);

    void setRoot(const FileNode* root);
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

private:
    struct Segment {
        const FileNode* node = nullptr;
        double startDegrees = 0.0;
        double spanDegrees = 0.0;
        double innerRadius = 0.0;
        double outerRadius = 0.0;
        QColor color;
    };

    struct Frame {
        const FileNode* node = nullptr;
        double startDegrees = 0.0;
        double spanDegrees = 0.0;
        int ring = 0;
    };

    void invalidate();
    void rebuildSegments();
    void renderCache();
    [[nodiscard]] const Segment* segmentAt(const QPointF& position) const;
    [[nodiscard]] const FileNode* parentOf(const FileNode* node) const;
    [[nodiscard]] QString tooltipFor(const Segment& segment) const;
    [[nodiscard]] QPointF center() const;
    [[nodiscard]] double outerRadius() const;

    const FileNode* m_root = nullptr;
    const FileNode* m_zoomRoot = nullptr;
    const FileNode* m_selected = nullptr;
    const FileNode* m_hovered = nullptr;

    std::vector<Segment> m_segments;
    QPixmap m_cache;
    bool m_dirty = true;
};

}  // namespace rivadisk::ui
