// RivaDisk - GPLv3 - see LICENSE
#include <QApplication>
#include <QImage>
#include <iostream>

#include "core/FileNode.hpp"
#include "ui/SunburstView.hpp"

namespace {
int failures = 0;
void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}
}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    rivadisk::FileNode root("root", rivadisk::FileKind::Directory);
    root.path = "/root";
    rivadisk::FileNode lib("lib", rivadisk::FileKind::Directory);
    lib.path = "/root/lib";
    for (int i = 0; i < 12; ++i) {
        rivadisk::FileNode file("lib" + std::to_string(i) + ".so",
                                rivadisk::FileKind::RegularFile, 100 + i * 20);
        file.path = lib.path / file.name;
        file.allocatedSize = file.size;
        file.fileCount = 1;
        lib.addChild(std::move(file));
    }
    root.addChild(std::move(lib));
    rivadisk::FileNode media("media.mp4", rivadisk::FileKind::RegularFile, 900);
    media.path = "/root/media.mp4";
    media.allocatedSize = media.size;
    media.fileCount = 1;
    root.addChild(std::move(media));
    root.recomputeAggregates();

    rivadisk::ui::SunburstView view(nullptr);
    view.resize(600, 600);
    view.setRoot(&root);
    view.show();
    app.processEvents();

    check(view.currentRoot() == &root, "initial root");
    check(!view.canZoomUp(), "root cannot go up");
    const QImage image = view.grab().toImage();
    image.save("/tmp/sunburst_test.png");
    int colored = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor c = image.pixelColor(x, y);
            if (c.red() + c.green() + c.blue() > 120) {
                ++colored;
            }
        }
    }
    check(colored > 20000, "sunburst draws colored sectors");

    view.zoomTo(&root.children[0]);
    check(view.currentRoot() == &root.children[0], "zoom into directory");
    check(view.canZoomUp(), "zoomed view can go up");
    view.zoomUp();
    check(view.currentRoot() == &root, "zoom up returns to root");
    view.selectNode(&root);
    app.processEvents();

    if (failures == 0) {
        std::cout << "ui_sunburst: all checks passed\n";
        return 0;
    }
    return 1;
}
