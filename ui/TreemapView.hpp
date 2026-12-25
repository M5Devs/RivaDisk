// RivaDisk - GPLv3 - see LICENSE
// Minimal treemap canvas for M1: renders one level of a FileNode tree with a
// guillotine layout. M2 replaces the projection with a depth-aware squarified
// layout, sunburst toggle and hover/click drill-down.

#pragma once

#include <QWidget>

namespace rivadisk {

struct FileNode;

}  // namespace rivadisk

namespace rivadisk::ui {

class TreemapView final : public QWidget {
    Q_OBJECT

public:
    explicit TreemapView(QWidget* parent = nullptr);

    /// Borrowed pointer; the caller keeps the tree alive. Pass nullptr to clear.
    void setRoot(const FileNode* root);

    [[nodiscard]] QSize minimumSizeHint() const override;
    [[nodiscard]] QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    const FileNode* m_root = nullptr;
};

}  // namespace rivadisk::ui
