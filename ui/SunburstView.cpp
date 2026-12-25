// RivaDisk - GPLv3 - see LICENSE

#include "ui/SunburstView.hpp"

#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "core/FileCategories.hpp"
#include "core/Formatting.hpp"
#include "core/SunburstLayout.hpp"
#include "ui/FileColors.hpp"
#include "ui/PathConversions.hpp"

namespace rivadisk::ui {
namespace {

constexpr int kMaxRings = 4;
constexpr std::size_t kMaxSegments = 900;
constexpr double kPi = 3.14159265358979323846;

QString nodeName(const FileNode& node) {
    return QString::fromStdString(node.name);
}

QString byteText(ByteCount bytes) {
    return QString::fromStdString(formatByteCount(bytes));
}

QPainterPath annularSector(const QPointF& center, double inner, double outer, double start,
                           double span) {
    const QRectF outerRect(center.x() - outer, center.y() - outer, outer * 2.0, outer * 2.0);
    const QRectF innerRect(center.x() - inner, center.y() - inner, inner * 2.0, inner * 2.0);
    QPainterPath path;
    path.arcMoveTo(outerRect, start);
    path.arcTo(outerRect, start, span);
    path.arcTo(innerRect, start + span, -span);
    path.closeSubpath();
    return path;
}

}  // namespace

SunburstView::SunburstView(ISystemUtils* systemUtils, QWidget* parent) : QWidget(parent) {
    (void)systemUtils;
    setMinimumHeight(260);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setFocusPolicy(Qt::StrongFocus);
}

void SunburstView::setRoot(const FileNode* root) {
    m_root = root;
    m_zoomRoot = root;
    m_selected = nullptr;
    m_hovered = nullptr;
    invalidate();
}

void SunburstView::setZoomRoot(const FileNode* node) {
    m_zoomRoot = node != nullptr ? node : m_root;
    m_hovered = nullptr;
    invalidate();
}

void SunburstView::zoomTo(const FileNode* node) {
    if (node == nullptr || node == m_zoomRoot) {
        return;
    }
    setZoomRoot(node);
    emit zoomChanged(m_zoomRoot);
}

void SunburstView::zoomUp() {
    if (const FileNode* parent = parentOf(m_zoomRoot); parent != nullptr) {
        zoomTo(parent);
    }
}

void SunburstView::resetZoom() {
    if (m_root != nullptr && m_zoomRoot != m_root) {
        zoomTo(m_root);
    }
}

void SunburstView::selectNode(const FileNode* node) {
    if (m_selected != node) {
        m_selected = node;
        update();
    }
}

QPointF SunburstView::center() const {
    return QPointF(static_cast<double>(width()) / 2.0, static_cast<double>(height()) / 2.0);
}

double SunburstView::outerRadius() const {
    return std::max(0.0, std::min(width(), height()) / 2.0 - 12.0);
}

void SunburstView::invalidate() {
    m_dirty = true;
    rebuildSegments();
    update();
}

void SunburstView::rebuildSegments() {
    m_segments.clear();
    if (m_zoomRoot == nullptr || width() <= 2 || height() <= 2) {
        return;
    }
    const double radius = outerRadius();
    if (radius <= 4.0) {
        return;
    }

    SunburstLayoutOptions options;
    options.maxRings = kMaxRings;
    options.maxSegments = kMaxSegments;
    options.startDegrees = 90.0;
    options.holeFraction = 0.25;
    for (const SunburstSegment& segment : sunburstLayout(*m_zoomRoot, options)) {
        m_segments.push_back(Segment{segment.node, segment.startDegrees, segment.spanDegrees,
                                     segment.innerRadius * radius, segment.outerRadius * radius,
                                     nodeColor(*segment.node, segment.ring + 1)});
    }
}

void SunburstView::renderCache() {
    if (width() <= 0 || height() <= 0) {
        m_cache = QPixmap();
        return;
    }
    const qreal ratio = devicePixelRatioF();
    if (!m_dirty && !m_cache.isNull() &&
        m_cache.size() == QSize(static_cast<int>(std::lround(width() * ratio)),
                                static_cast<int>(std::lround(height() * ratio)))) {
        return;
    }
    m_cache = QPixmap(static_cast<int>(std::lround(width() * ratio)),
                      static_cast<int>(std::lround(height() * ratio)));
    m_cache.setDevicePixelRatio(ratio);
    m_cache.fill(Qt::transparent);

    QPainter painter(&m_cache);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.fillRect(rect(), QColor(0x0b, 0x0e, 0x13));

    if (m_zoomRoot == nullptr) {
        painter.setPen(QColor(0x8b, 0x95, 0xa7));
        painter.drawText(rect(), Qt::AlignCenter,
                         tr("No scan data yet\nChoose a scope and run a scan"));
        m_dirty = false;
        return;
    }
    if (m_segments.empty()) {
        painter.setPen(QColor(0x8b, 0x95, 0xa7));
        painter.drawText(rect(), Qt::AlignCenter,
                         tr("No files with measurable size\nChoose another folder or run a scan"));
        m_dirty = false;
        return;
    }

    const QPointF origin = center();
    const QFontMetrics metrics(font());
    for (const Segment& segment : m_segments) {
        const QPainterPath path = annularSector(origin, segment.innerRadius,
                                                segment.outerRadius, segment.startDegrees,
                                                segment.spanDegrees);
        QColor fill = segment.color;
        fill.setAlpha(215);
        painter.fillPath(path, fill);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0x0b, 0x0e, 0x13), 1.0));
        painter.drawPath(path);

        const double thickness = segment.outerRadius - segment.innerRadius;
        if (segment.spanDegrees < 9.0 || thickness < 22.0) {
            continue;
        }
        const double middle = (segment.startDegrees + segment.spanDegrees / 2.0) * kPi / 180.0;
        const double radius = (segment.innerRadius + segment.outerRadius) / 2.0;
        const QPointF labelPoint(origin.x() + std::cos(middle) * radius,
                                 origin.y() - std::sin(middle) * radius);
        const QRectF labelRect(labelPoint.x() - 46.0, labelPoint.y() - 8.0, 92.0, 16.0);
        painter.setPen(QColor(0xff, 0xff, 0xff, 235));
        painter.drawText(labelRect, Qt::AlignCenter,
                         metrics.elidedText(nodeName(*segment.node), Qt::ElideMiddle, 88));
    }

    const double hole = m_segments.empty() ? outerRadius() * 0.25 : m_segments.front().innerRadius;
    const QRectF hub(origin.x() - hole + 1.0, origin.y() - hole + 1.0, hole * 2.0 - 2.0,
                     hole * 2.0 - 2.0);
    painter.setBrush(QColor(0x12, 0x17, 0x22));
    painter.setPen(QPen(QColor(0x2a, 0x32, 0x42), 1.0));
    painter.drawEllipse(hub);
    painter.setPen(QColor(0xff, 0xff, 0xff, 230));
    QFont hubFont = font();
    hubFont.setBold(true);
    painter.setFont(hubFont);
    painter.drawText(hub.adjusted(5, 0, -5, -8), Qt::AlignCenter,
                     metrics.elidedText(nodeName(*m_zoomRoot), Qt::ElideMiddle,
                                        std::max(0, static_cast<int>(hub.width() - 10))));
    painter.setFont(font());
    painter.setPen(QColor(0x8b, 0x95, 0xa7));
    painter.drawText(hub.adjusted(5, 16, -5, 0), Qt::AlignCenter,
                     byteText(m_zoomRoot->allocatedSize));
    m_dirty = false;
}

void SunburstView::paintEvent(QPaintEvent* /*event*/) {
    renderCache();
    QPainter painter(this);
    if (!m_cache.isNull()) {
        painter.drawPixmap(0, 0, m_cache);
    }
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QPointF origin = center();
    for (const Segment& segment : m_segments) {
        if (segment.node != m_hovered && segment.node != m_selected) {
            continue;
        }
        const bool selected = segment.node == m_selected;
        const QPainterPath path = annularSector(origin, segment.innerRadius,
                                                segment.outerRadius, segment.startDegrees,
                                                segment.spanDegrees);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(selected ? QColor(0xff, 0xd1, 0x66) : QColor(0xff, 0xff, 0xff),
                            selected ? 2.5 : 2.0));
        painter.drawPath(path);
    }
}

void SunburstView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    invalidate();
}

const SunburstView::Segment* SunburstView::segmentAt(const QPointF& position) const {
    const QPointF origin = center();
    const double dx = position.x() - origin.x();
    const double dy = position.y() - origin.y();
    const double radius = std::hypot(dx, dy);
    double angle = std::atan2(-dy, dx) * 180.0 / kPi;
    if (angle < 0.0) {
        angle += 360.0;
    }
    for (const Segment& segment : m_segments) {
        if (radius < segment.innerRadius || radius > segment.outerRadius) {
            continue;
        }
        const double delta = std::fmod(angle - segment.startDegrees + 720.0, 360.0);
        if (delta <= segment.spanDegrees + 1e-6) {
            return &segment;
        }
    }
    return nullptr;
}

const FileNode* SunburstView::parentOf(const FileNode* node) const {
    if (m_root == nullptr || node == nullptr || node == m_root) {
        return nullptr;
    }
    std::vector<const FileNode*> stack;
    stack.push_back(m_root);
    while (!stack.empty()) {
        const FileNode* current = stack.back();
        stack.pop_back();
        for (const FileNode& child : current->children) {
            if (&child == node) {
                return current;
            }
            stack.push_back(&child);
        }
    }
    return nullptr;
}

QString SunburstView::tooltipFor(const Segment& segment) const {
    const FileNode& node = *segment.node;
    const QString path = node.path.empty() ? nodeName(node) : fromPath(node.path);
    const ByteCount rootBytes =
        m_zoomRoot->allocatedSize > 0 ? m_zoomRoot->allocatedSize : m_zoomRoot->size;
    const QString percent =
        rootBytes > 0 ? QString::fromStdString(formatPercent(node.allocatedSize, rootBytes))
                      : QStringLiteral("-");
    return tr("<b>%1</b><br/>%2<br/>"
              "Allocated: %3<br/>Logical: %4<br/>"
              "%5 of %6<br/>Items: %7")
        .arg(nodeName(node).toHtmlEscaped(), path.toHtmlEscaped(), byteText(node.allocatedSize),
             byteText(node.size), percent, nodeName(*m_zoomRoot).toHtmlEscaped(),
             node.isDirectory() ? QString::number(node.fileCount) : QStringLiteral("1"));
}

void SunburstView::mouseMoveEvent(QMouseEvent* event) {
    const Segment* segment = segmentAt(event->position());
    const FileNode* node = segment != nullptr ? segment->node : nullptr;
    if (node != m_hovered) {
        m_hovered = node;
        update();
        if (segment != nullptr) {
            QToolTip::showText(event->globalPosition().toPoint(), tooltipFor(*segment), this);
        } else {
            QToolTip::hideText();
        }
    }
    QWidget::mouseMoveEvent(event);
}

void SunburstView::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    const Segment* segment = segmentAt(event->position());
    if (segment != nullptr) {
        selectNode(segment->node);
        emit nodeSelected(m_selected);
    } else {
        const double radius =
            std::hypot(event->position().x() - center().x(), event->position().y() - center().y());
        if (radius < outerRadius() * 0.25 && canZoomUp()) {
            zoomUp();
        }
    }
    QWidget::mousePressEvent(event);
}

void SunburstView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (const Segment* segment = segmentAt(event->position());
            segment != nullptr && segment->node->isDirectory()) {
            zoomTo(segment->node);
        }
    }
    QWidget::mouseDoubleClickEvent(event);
}

void SunburstView::leaveEvent(QEvent* event) {
    if (m_hovered != nullptr) {
        m_hovered = nullptr;
        update();
    }
    QToolTip::hideText();
    QWidget::leaveEvent(event);
}

QSize SunburstView::minimumSizeHint() const {
    return {320, 240};
}

QSize SunburstView::sizeHint() const {
    return {720, 460};
}

}  // namespace rivadisk::ui
