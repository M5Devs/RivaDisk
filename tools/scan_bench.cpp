// RivaDisk - GPLv3 - see LICENSE
// Headless scanner benchmark: measures the real platform backend without the
// GUI. Usage: rivadisk_scan_bench [path] [--workers N] (default: cwd).

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>

#include "core/Formatting.hpp"
#include "core/IPlatformFactory.hpp"

int main(int argc, char** argv) {
    std::filesystem::path root = std::filesystem::current_path();
    std::uint32_t workers = 0;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--workers") == 0) {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "--workers needs a count\n");
                return 2;
            }
            workers = static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 10));
            if (workers == 0) {
                std::fprintf(stderr, "--workers must be greater than zero\n");
                return 2;
            }
        } else if (argv[i][0] == '-' && argv[i][1] == '-') {
            std::fprintf(stderr, "unknown option: %s\n", argv[i]);
            return 2;
        } else {
            root = std::filesystem::path(argv[i]);
        }
    }

    std::unique_ptr<rivadisk::IPlatformFactory> factory = rivadisk::createPlatformFactory();
    if (!factory) {
        std::fprintf(stderr, "no platform backend\n");
        return 1;
    }

    rivadisk::ScanOptions options;
    options.root = root;
    options.workerThreads = workers;

    auto scanner = factory->createDiskScanner();
    std::fprintf(stderr, "backend: %s\nroot: %s\n",
                 std::string(scanner->backendName()).c_str(), root.string().c_str());

    auto lastReport = std::chrono::steady_clock::now();

    rivadisk::ScanResult result;
    try {
        result = scanner->scan(options, [&lastReport](const rivadisk::ScanProgress& progress) {
            const auto now = std::chrono::steady_clock::now();
            if (now - lastReport < std::chrono::milliseconds(500)) {
                return;
            }
            lastReport = now;
            std::fprintf(stderr, "\r%llu entries · %s",
                         static_cast<unsigned long long>(progress.entriesVisited),
                         rivadisk::formatByteCount(progress.bytesDiscovered).c_str());
        });
    } catch (const std::exception& error) {
        std::fprintf(stderr, "\nscan threw: %s\n", error.what());
        return 1;
    }
    std::fprintf(stderr, "\n");

    if (!result.error.empty()) {
        std::fprintf(stderr, "error %s: %s\n", result.error.code.c_str(),
                     result.error.message.c_str());
    }
    if (!result.ok) {
        std::fprintf(stderr, "scan did not complete%s\n",
                     result.cancelled ? " (cancelled)" : "");
        return 1;
    }

    const double elapsedMs = static_cast<double>(result.elapsed.count());
    const double seconds = elapsedMs / 1000.0;
    const double filesPerSecond = seconds > 0.0 ? static_cast<double>(result.entriesVisited) / seconds : 0.0;
    const double mibPerSecond =
        seconds > 0.0 ? static_cast<double>(result.tree.allocatedSize) / (1024.0 * 1024.0) / seconds
                      : 0.0;

    std::printf("ok=%s\n", result.ok ? "true" : "false");
    std::printf("root=%s\n", result.root.string().c_str());
    std::printf("entries=%llu directories=%llu files=%llu\n",
                static_cast<unsigned long long>(result.entriesVisited),
                static_cast<unsigned long long>(result.directoriesVisited),
                static_cast<unsigned long long>(result.tree.fileCount));
    std::printf("logical=%s allocated=%s\n",
                rivadisk::formatByteCount(result.tree.size).c_str(),
                rivadisk::formatByteCount(result.tree.allocatedSize).c_str());
    std::printf("elapsed_ms=%.1f files_per_sec=%.0f mib_per_sec=%.1f\n", elapsedMs,
                filesPerSecond, mibPerSecond);
    std::printf("coverage_omitted=%llu permission_denied=%llu read_errors=%llu excluded=%llu "
                "links_mounts=%llu other=%llu\n",
                static_cast<unsigned long long>(result.coverage.omitted()),
                static_cast<unsigned long long>(result.coverage.permissionDenied),
                static_cast<unsigned long long>(result.coverage.readErrors),
                static_cast<unsigned long long>(result.coverage.excluded),
                static_cast<unsigned long long>(result.coverage.linksAndMounts),
                static_cast<unsigned long long>(result.coverage.other));
    return 0;
}
