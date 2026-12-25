// RivaDisk - GPLv3 - see LICENSE

#include <QApplication>
#include <QElapsedTimer>
#include <QThread>

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

#include "core/IPlatformFactory.hpp"
#include "ui/AnalysisPage.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

class BlockingScanner final : public rivadisk::IDiskScanner {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override {
        return "test/blocking";
    }

    rivadisk::ScanResult scan(const rivadisk::ScanOptions& options,
                              const ProgressCallback& progress,
                              const PartialResultCallback& /*partial*/) override {
        m_scanning.store(true, std::memory_order_relaxed);
        m_cancelled.store(m_cancelPending.exchange(false, std::memory_order_relaxed),
                          std::memory_order_relaxed);
        if (progress) {
            rivadisk::ScanProgress event;
            event.phase = rivadisk::ScanPhase::Enumerating;
            event.entriesVisited = 1;
            progress(event);
        }
        while (!m_cancelled.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        m_scanning.store(false, std::memory_order_relaxed);
        rivadisk::ScanResult result;
        result.root = options.root;
        result.cancelled = true;
        result.ok = false;
        return result;
    }

    void requestCancel() override {
        m_cancelPending.store(true, std::memory_order_relaxed);
        m_cancelled.store(true, std::memory_order_relaxed);
    }

    [[nodiscard]] bool isScanning() const noexcept override {
        return m_scanning.load(std::memory_order_relaxed);
    }

private:
    std::atomic_bool m_cancelled{false};
    std::atomic_bool m_cancelPending{false};
    std::atomic_bool m_scanning{false};
};

}  // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);

    auto factory = rivadisk::createPlatformFactory();
    auto systemUtils = factory->createSystemUtils();
    BlockingScanner scanner;

    auto* page = new rivadisk::ui::AnalysisPage(&scanner, systemUtils.get());
    page->show();
    page->startScan();

    QElapsedTimer spin;
    spin.start();
    while (!scanner.isScanning() && spin.elapsed() < 2000) {
        app.processEvents();
        QThread::msleep(2);
    }
    check(scanner.isScanning(), "worker reached scanner->scan()");

    // Deleting the page mid-scan must cancel and join, not hang or crash.
    QElapsedTimer shutdown;
    shutdown.start();
    delete page;
    check(shutdown.elapsed() < 2000, "AnalysisPage joins a running scan promptly");

    if (failures == 0) {
        std::cout << "ui_scan: all checks passed\n";
        return 0;
    }
    return 1;
}
