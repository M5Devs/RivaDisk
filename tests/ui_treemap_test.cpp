// RivaDisk - GPLv3 - see LICENSE
#include <QApplication>
#include <QImage>
#include <iostream>
#include "core/FileNode.hpp"
#include "ui/TreemapView.hpp"

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    rivadisk::FileNode root("root", rivadisk::FileKind::Directory);
    root.path = "/root";
    const char* names[] = {"lib", "bin", "share", "local", "libexec", "x86_64"};
    const std::uint64_t sizes[] = {1500, 600, 250, 360, 200, 130};
    for (int i = 0; i < 6; ++i) {
        rivadisk::FileNode child(names[i], rivadisk::FileKind::RegularFile, sizes[i]);
        child.path = std::string("/root/") + names[i];
        child.allocatedSize = sizes[i];
        child.fileCount = 1;
        root.addChild(std::move(child));
    }
    root.recomputeAggregates();
    rivadisk::ui::TreemapView view(nullptr);
    view.resize(600, 400);
    view.setRoot(&root);
    view.show();
    app.processEvents();
    const QImage image = view.grab().toImage();
    image.save("/tmp/treemap_test.png");
    int colored = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor c = image.pixelColor(x, y);
            if (c.blue() > 80 && c.green() > 60) ++colored;
        }
    }
    std::cout << "colored=" << colored << " size=" << image.width() << "x" << image.height() << "\n";
    if (colored < 50000) {
        std::cerr << "FAIL: treemap tiles are not filled\n";
        return 1;
    }
    if (view.currentRoot() != &root) {
        std::cerr << "FAIL: initial zoom root\n";
        return 1;
    }
    view.zoomTo(&root.children[0]);
    if (view.currentRoot() != &root.children[0] || !view.canZoomUp()) {
        std::cerr << "FAIL: zoom into tile\n";
        return 1;
    }
    view.zoomUp();
    if (view.currentRoot() != &root) {
        std::cerr << "FAIL: zoom up\n";
        return 1;
    }
    view.selectNode(&root.children[0]);
    app.processEvents();
    std::cout << "ui_treemap: all checks passed\n";
    return 0;
}
