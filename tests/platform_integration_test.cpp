// RivaDisk - GPLv3 - see LICENSE
// Exercises the real platform backend through the core interfaces: factory
// wiring, host inspection, template expansion and the documented M1 stub
// behaviour. Runs on whichever backend the build selected.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>

#include "core/IPlatformFactory.hpp"

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

}  // namespace

int main() {
    using namespace rivadisk;

    std::unique_ptr<IPlatformFactory> factory = createPlatformFactory();
    CHECK(factory != nullptr);
    if (!factory) {
        return 1;
    }

    CHECK(!factory->backendId().empty());
    CHECK(!factory->displayName().empty());

    std::unique_ptr<ISystemUtils> utils = factory->createSystemUtils();
    CHECK(utils != nullptr);
    if (utils) {
        const SystemCapabilities caps = utils->capabilities();
        CHECK(!caps.osName.empty());
        CHECK(!caps.architecture.empty());
        CHECK(caps.mftScanning || caps.posixSyscalls);
        CHECK(!utils->homeDirectory().empty());
        CHECK(!utils->tempDirectory().empty());
        CHECK(utils->resolvePathTemplate("${temp}") == utils->tempDirectory());
        CHECK(utils->resolvePathTemplate("${unknown_variable}").empty());
        CHECK(utils->resolvePathTemplate("literal/path").string() == "literal/path");

        for (const VolumeInfo& volume : utils->volumes()) {
            CHECK(!volume.mountPoint.empty());
            CHECK(volume.totalBytes > 0);
            CHECK(volume.freeBytes <= volume.totalBytes);
        }
    }

    std::unique_ptr<IDiskScanner> scanner = factory->createDiskScanner();
    CHECK(scanner != nullptr);
    if (scanner) {
        CHECK(!scanner->backendName().empty());
        CHECK(!scanner->isScanning());

        const auto fixture = std::filesystem::temp_directory_path() /
                             ("rivadisk-platform-" +
                              std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code error;
        std::filesystem::create_directories(fixture, error);
        CHECK(!error);
        {
            std::ofstream sample(fixture / "sample.bin", std::ios::binary);
            const std::string payload(4096, 'r');
            sample.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        }

        ScanOptions options;
        options.root = fixture;
        const ScanResult result = scanner->scan(options);
        CHECK(result.ok);
        CHECK(!result.cancelled);
        CHECK(result.error.empty());
        CHECK(result.tree.fileCount == 1);
        CHECK(result.tree.size == 4096);
        CHECK(result.coverage.omitted() == 0);
        CHECK(!scanner->isScanning());
        std::filesystem::remove_all(fixture, error);

        // Cancelling an idle scanner must be harmless.
        scanner->requestCancel();
    }

    std::unique_ptr<ICleanupEngine> cleanup = factory->createCleanupEngine();
    CHECK(cleanup != nullptr);
    if (cleanup) {
        CHECK(!cleanup->loadRules().empty());
        CHECK(!cleanup->loadProjectArtifactRules().empty());
        CleanupRequest request;
        CHECK(request.dryRun);
        const CleanupOutcome outcome = cleanup->execute(request);
        CHECK(outcome.ok);
        CHECK(outcome.dryRun);
        CHECK(outcome.releasedBytes == 0);
        CHECK(outcome.error.empty());
    }

    std::unique_ptr<IDuplicateFinder> duplicates = factory->createDuplicateFinder();
    CHECK(duplicates != nullptr);
    if (duplicates) {
        DuplicateScanOptions options;
        const DuplicateScanResult result = duplicates->scan(options);
        CHECK(result.ok);
        CHECK(result.error.empty());
        CHECK(result.groups.empty());
        CHECK(result.reclaimableBytes == 0);

        CHECK(factory->createTrashService() != nullptr);
        CHECK(factory->createAppManager() != nullptr);
        CHECK(factory->createStartupManager() != nullptr);
        CHECK(factory->createPrivacyCleaner() != nullptr);
    }

    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "platform_backend: all checks passed (" << factory->backendId() << ")\n";
    return 0;
}
