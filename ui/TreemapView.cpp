// RivaDisk - GPLv3 - see LICENSE

#include "ui/TreemapView.hpp"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFontMetrics>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/FileCategories.hpp"
#include "core/Formatting.hpp"
#include "core/ISystemUtils.hpp"
#include "core/TreemapLayout.hpp"
#include "ui/FileColors.hpp"
#include "ui/PathConversions.hpp"

namespace rivadisk::ui {
namespace {

QString nodeName(const FileNode& node) {
    return QString::fromStdString(node.name);
}

QString byteText(ByteCount bytes) {
    return QString::fromStdString(formatByteCount(bytes));
}

}  // namespace

TreemapView::TreemapView(ISystemUtils* systemUtils, QWidget* parent)
    : QWidget(parent), m_systemUtils(systemUtils) {
    setMinimumHeight(260);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setFocusPolicy(Qt::StrongFocus);
}

void TreemapView::setRoot(const FileNode* root) {
    m_root = root;
    m_zoomRoot = root;
    m_selected = nullptr;
    m_hovered = nullptr;
    invalidate();
}

void TreemapView::setZoomRoot(const FileNode* node) {
    m_zoomRoot = node != nullptr ? node : m_root;
    m_hovered = nullptr;
    invalidate();
}

void TreemapView::zoomTo(const FileNode* node) {
    if (node == nullptr || node == m_zoomRoot) {
        return;
    }
    setZoomRoot(node);
    emit zoomChanged(m_zoomRoot);
}

void TreemapView::zoomUp() {
    if (const FileNode* parent = parentOf(m_zoomRoot); parent != nullptr) {
        zoomTo(parent);
    }
}

void TreemapView::resetZoom() {
    if (m_root != nullptr && m_zoomRoot != m_root) {
        zoomTo(m_root);
    }
}

void TreemapView::selectNode(const FileNode* node) {
    if (m_selected != node) {
        m_selected = node;
        update();
    }
}

void TreemapView::invalidate() {
    m_dirty = true;
    rebuildTiles();
    update();
}

void TreemapView::rebuildTiles() {
    m_tiles.clear();
    if (m_zoomRoot == nullptr || m_zoomRoot->children.empty() || width() <= 2 || height() <= 2) {
        return;
    }

    std::vector<double> values;
    values.reserve(m_zoomRoot->children.size());
    for (const FileNode& child : m_zoomRoot->children) {
        values.push_back(static_cast<double>(child.allocatedSize));
    }

    const TreemapRect bounds{1.0, 1.0, static_cast<double>(width()) - 2.0,
                             static_cast<double>(height()) - 2.0};
    const std::vector<TreemapPlacement> placements = squarify(values, bounds);
    m_tiles.reserve(placements.size());
    for (const TreemapPlacement& placement : placements) {
        if (placement.index >= m_zoomRoot->children.size()) {
            continue;
        }
        const FileNode& child = m_zoomRoot->children[placement.index];
        m_tiles.push_back(Tile{QRectF(placement.rect.x, placement.rect.y, placement.rect.width,
                                      placement.rect.height),
                               &child, nodeColor(child, 1)});
    }
}

void TreemapView::renderCache() {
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
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const QRectF outer(0.5, 0.5, static_cast<double>(width()) - 1.0,
                       static_cast<double>(height()) - 1.0);
    painter.setPen(QPen(QColor(0x2a, 0x32, 0x42), 1.0));
    painter.setBrush(QColor(0x0b, 0x0e, 0x13));
    painter.drawRoundedRect(outer, 8.0, 8.0);

    if (m_zoomRoot == nullptr) {
        painter.setPen(QColor(0x8b, 0x95, 0xa7));
        painter.drawText(outer, Qt::AlignCenter,
                         tr("No scan data yet\nChoose a scope and run a scan"));
        m_dirty = false;
        return;
    }
    if (m_tiles.empty()) {
        painter.setPen(QColor(0x8b, 0x95, 0xa7));
        painter.drawText(outer, Qt::AlignCenter,
                         tr("No files with measurable size\nChoose another folder or run a scan"));
        m_dirty = false;
        return;
    }

    const QFontMetrics metrics(font());
    for (const Tile& tile : m_tiles) {
        if (tile.rect.width() < 1.0 || tile.rect.height() < 1.0) {
            continue;
        }
        const QRectF tileRect = tile.rect.adjusted(0.8, 0.8, -0.8, -0.8);
        QColor fill = tile.color;
        fill.setAlpha(tile.node->isDirectory() ? 225 : 175);
        painter.fillRect(tileRect, fill);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0x0b, 0x0e, 0x13), 1.0));
        painter.drawRect(tileRect);

        if (tileRect.width() < 52.0 || tileRect.height() < 24.0) {
            continue;
        }
        const QRectF textRect = tileRect.adjusted(5.0, 3.0, -5.0, -3.0);
        painter.setPen(QColor(0xff, 0xff, 0xff, 240));
        const QString name =
            metrics.elidedText(nodeName(*tile.node), Qt::ElideMiddle,
                               std::max(0, static_cast<int>(textRect.width())));
        painter.drawText(textRect, Qt::AlignTop | Qt::AlignLeft, name);

        if (textRect.height() >= 30.0) {
            painter.setPen(QColor(0xff, 0xff, 0xff, 190));
            painter.drawText(textRect, Qt::AlignBottom | Qt::AlignLeft,
                             byteText(tile.node->allocatedSize));
        }
        if (textRect.width() >= 90.0 && textRect.height() >= 44.0 &&
            m_zoomRoot->allocatedSize > 0) {
            painter.setPen(QColor(0xff, 0xff, 0xff, 165));
            painter.drawText(
                textRect, Qt::AlignBottom | Qt::AlignRight,
                QString::fromStdString(
                    formatPercent(tile.node->allocatedSize, m_zoomRoot->allocatedSize)));
        }
    }

    m_dirty = false;
}

void TreemapView::paintEvent(QPaintEvent* /*event*/) {
    renderCache();
    QPainter painter(this);
    if (!m_cache.isNull()) {
        painter.drawPixmap(0, 0, m_cache);
    }

    painter.setRenderHint(QPainter::Antialiasing, true);
    for (const Tile& tile : m_tiles) {
        if (tile.node != m_hovered && tile.node != m_selected) {
            continue;
        }
        const bool selected = tile.node == m_selected;
        const QRectF outline = tile.rect.adjusted(1.0, 1.0, -1.0, -1.0);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(selected ? QColor(0xff, 0xd1, 0x66) : QColor(0xff, 0xff, 0xff),
                            selected ? 2.5 : 2.0));
        painter.drawRect(outline);
    }
}

void TreemapView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    invalidate();
}

const TreemapView::Tile* TreemapView::tileAt(const QPointF& position) const {
    for (auto it = m_tiles.rbegin(); it != m_tiles.rend(); ++it) {
        if (it->rect.contains(position)) {
            return &*it;
        }
    }
    return nullptr;
}

const FileNode* TreemapView::parentOf(const FileNode* node) const {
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

QString TreemapView::tooltipFor(const Tile& tile) const {
    const FileNode& node = *tile.node;
    const QString path = node.path.empty() ? nodeName(node) : fromPath(node.path);
    const QString items = node.isDirectory() ? QString::number(node.fileCount) : QStringLiteral("1");
    const QString percent =
        m_zoomRoot != nullptr && m_zoomRoot->allocatedSize > 0
            ? QString::fromStdString(formatPercent(node.allocatedSize, m_zoomRoot->allocatedSize))
            : QStringLiteral("-");
    return tr("<b>%1</b><br/>%2<br/>"
              "Allocated: %3<br/>Logical: %4<br/>"
              "%5 of %6<br/>Items: %7")
        .arg(nodeName(node).toHtmlEscaped(), path.toHtmlEscaped(), byteText(node.allocatedSize),
             byteText(node.size), percent,
             m_zoomRoot != nullptr ? nodeName(*m_zoomRoot).toHtmlEscaped() : QStringLiteral("-"),
             items);
}

void TreemapView::mouseMoveEvent(QMouseEvent* event) {
    const Tile* tile = tileAt(event->position());
    const FileNode* node = tile != nullptr ? tile->node : nullptr;
    if (node != m_hovered) {
        m_hovered = node;
        update();
        if (tile != nullptr) {
            QToolTip::showText(event->globalPosition().toPoint(), tooltipFor(*tile), this);
        } else {
            QToolTip::hideText();
        }
    }
    QWidget::mouseMoveEvent(event);
}

void TreemapView::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const Tile* tile = tileAt(event->position());
        selectNode(tile != nullptr ? tile->node : nullptr);
        emit nodeSelected(m_selected);
    }
    QWidget::mousePressEvent(event);
}

void TreemapView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (const Tile* tile = tileAt(event->position());
            tile != nullptr && tile->node->isDirectory()) {
            zoomTo(tile->node);
        }
    }
    QWidget::mouseDoubleClickEvent(event);
}

void TreemapView::leaveEvent(QEvent* event) {
    if (m_hovered != nullptr) {
        m_hovered = nullptr;
        update();
    }
    QToolTip::hideText();
    QWidget::leaveEvent(event);
}

void TreemapView::contextMenuEvent(QContextMenuEvent* event) {
    const Tile* tile = tileAt(QPointF(event->pos()));
    if (tile == nullptr) {
        return;
    }
    const FileNode& node = *tile->node;
    const QString path = fromPath(node.path);
    const bool hasPath = !node.path.empty();

    QMenu menu(this);
    QAction* openAction = menu.addAction(tr("Open in File Manager"));
    openAction->setEnabled(hasPath && m_systemUtils != nullptr);
    QAction* copyAction = menu.addAction(tr("Copy Path"));
    copyAction->setEnabled(hasPath);
    menu.addSeparator();
    QAction* zoomAction = menu.addAction(tr("Zoom In"));
    zoomAction->setEnabled(node.isDirectory() && &node != m_zoomRoot);
    QAction* resetAction = menu.addAction(tr("Reset View"));
    resetAction->setEnabled(canZoomUp());

    QAction* chosen = menu.exec(event->globalPos());
    if (chosen == openAction) {
        if (!m_systemUtils->openInFileManager(node.path)) {
            QMessageBox::warning(this, tr("Open in File Manager"),
                                 tr("Could not start a file manager for:\n%1").arg(path));
        }
    } else if (chosen == copyAction) {
        QApplication::clipboard()->setText(path);
    } else if (chosen == zoomAction) {
        zoomTo(&node);
    } else if (chosen == resetAction) {
        resetZoom();
    }
}

QSize TreemapView::minimumSizeHint() const {
    return {320, 240};
}

QSize TreemapView::sizeHint() const {
    return {720, 460};
}

}  // namespace rivadisk::ui
