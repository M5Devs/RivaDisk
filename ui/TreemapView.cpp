// RivaDisk - GPLv3 - see LICENSE

#include "ui/TreemapView.hpp"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QRectF>

#include <algorithm>
#include <vector>

#include "core/FileNode.hpp"
#include "core/Formatting.hpp"

namespace rivadisk::ui {
namespace {

struct Item {
    const FileNode* node = nullptr;
    double bytes = 0.0;
};

struct Tile {
    QRectF rect;
    const FileNode* node = nullptr;
};

const QColor kPalette[] = {
    QColor(0x3f, 0x6f, 0xb5), QColor(0x2f, 0x8f, 0x83), QColor(0x8a, 0x5c, 0xb8),
    QColor(0xb5, 0x6f, 0x3f), QColor(0x4a, 0x83, 0x4d), QColor(0xa8, 0x4a, 0x6a),
    QColor(0x4f, 0x8c, 0xff), QColor(0x6d, 0x7c, 0x94),
};

void layoutRange(const std::vector<Item>& items, std::size_t begin, std::size_t end,
                 const QRectF& rect, std::vector<Tile>& out) {
    if (begin >= end || rect.width() < 1.0 || rect.height() < 1.0) {
        return;
    }
    if (end - begin == 1) {
        out.push_back(Tile{rect, items[begin].node});
        return;
    }

    double total = 0.0;
    for (std::size_t i = begin; i < end; ++i) {
        total += items[i].bytes;
    }
    if (total <= 0.0) {
        return;
    }

    const double half = total / 2.0;
    double accumulated = 0.0;
    std::size_t split = end - 1;
    double leftTotal = total - items[end - 1].bytes;
    for (std::size_t i = begin; i + 1 < end; ++i) {
        accumulated += items[i].bytes;
        if (accumulated >= half) {
            split = i + 1;
            leftTotal = accumulated;
            break;
        }
    }

    const double ratio = std::clamp(leftTotal / total, 0.0, 1.0);
    const bool splitHorizontally = rect.width() >= rect.height();

    QRectF leftRect = rect;
    QRectF rightRect = rect;
    if (splitHorizontally) {
        const double leftWidth = rect.width() * ratio;
        leftRect.setWidth(leftWidth);
        rightRect.setLeft(rect.left() + leftWidth);
        rightRect.setWidth(rect.width() - leftWidth);
    } else {
        const double topHeight = rect.height() * ratio;
        leftRect.setHeight(topHeight);
        rightRect.setTop(rect.top() + topHeight);
        rightRect.setHeight(rect.height() - topHeight);
    }

    layoutRange(items, begin, split, leftRect, out);
    layoutRange(items, split, end, rightRect, out);
}

void paintEmptyState(QPainter& painter, const QRectF& rect) {
    painter.setPen(QPen(QColor(0x2a, 0x32, 0x42), 1.0, Qt::DashLine));
    painter.setBrush(QColor(0x12, 0x17, 0x22));
    painter.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);

    painter.setPen(QColor(0x8b, 0x95, 0xa7));
    painter.drawText(rect, Qt::AlignCenter,
                     QObject::tr("No scan data yet\nChoose a scope and run a scan"));
}

}  // namespace

TreemapView::TreemapView(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void TreemapView::setRoot(const FileNode* root) {
    m_root = root;
    update();
}

QSize TreemapView::minimumSizeHint() const {
    return {320, 220};
}

QSize TreemapView::sizeHint() const {
    return {640, 420};
}

void TreemapView::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const QRectF outer = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

    if (m_root == nullptr || m_root->children.empty() || m_root->allocatedSize == 0) {
        paintEmptyState(painter, outer);
        return;
    }

    std::vector<Item> items;
    items.reserve(m_root->children.size());
    for (const FileNode& child : m_root->children) {
        if (child.allocatedSize > 0) {
            items.push_back(Item{&child, static_cast<double>(child.allocatedSize)});
        }
    }
    if (items.empty()) {
        paintEmptyState(painter, outer);
        return;
    }
    std::sort(items.begin(), items.end(),
              [](const Item& lhs, const Item& rhs) { return lhs.bytes > rhs.bytes; });

    std::vector<Tile> tiles;
    tiles.reserve(items.size());
    layoutRange(items, 0, items.size(), outer.adjusted(1, 1, -1, -1), tiles);

    painter.setClipRect(outer);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0x0b, 0x0e, 0x13));
    painter.drawRoundedRect(outer, 10, 10);

    const QFontMetrics metrics(font());
    int colorIndex = 0;
    for (const Tile& tile : tiles) {
        if (tile.rect.width() < 2.0 || tile.rect.height() < 2.0) {
            continue;
        }
        QColor fill = kPalette[colorIndex % (sizeof(kPalette) / sizeof(kPalette[0]))];
        ++colorIndex;
        fill.setAlpha(tile.node->isDirectory() ? 210 : 150);

        const QRectF tileRect = tile.rect.adjusted(1.0, 1.0, -1.0, -1.0);
        painter.setBrush(fill);
        painter.setPen(QPen(QColor(0x0b, 0x0e, 0x13), 1.0));
        painter.drawRoundedRect(tileRect, 3, 3);

        if (tileRect.width() < 68.0 || tileRect.height() < 34.0) {
            continue;
        }

        painter.setPen(QColor(0xff, 0xff, 0xff, 235));
        const QRectF textRect = tileRect.adjusted(6, 4, -6, -4);
        const QString name = metrics.elidedText(
            QString::fromStdString(tile.node->name), Qt::ElideMiddle,
            static_cast<int>(textRect.width()));
        painter.drawText(textRect, Qt::AlignTop | Qt::AlignLeft, name);

        if (textRect.height() >= 32.0) {
            painter.setPen(QColor(0xff, 0xff, 0xff, 175));
            painter.drawText(textRect, Qt::AlignBottom | Qt::AlignLeft,
                             QString::fromStdString(formatByteCount(tile.node->allocatedSize)));
        }
    }
}

}  // namespace rivadisk::ui
