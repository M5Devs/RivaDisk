// RivaDisk - GPLv3 - see LICENSE
// Primary abstraction for space analysis. Implementations live in
// platform/<os>/ and are created through IPlatformFactory.

#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string_view>
#include <vector>

#include "core/FileNode.hpp"
#include "core/Types.hpp"

namespace rivadisk {

/// Aggregated result of a completed space analysis.
struct ScanResult {
    bool ok = false;
    bool cancelled = false;
    bool truncated = false;
    ScanError error;

    std::filesystem::path root;
    FileNode tree;
    ScanCoverage coverage;
    std::uint64_t entriesVisited = 0;
    std::uint64_t directoriesVisited = 0;
    std::chrono::milliseconds elapsed{0};
};

class IDiskScanner {
public:
    using ProgressCallback = std::function<void(const ScanProgress&)>;
    /// Called when a subtree is complete so the UI can stream partial results.
    using PartialResultCallback = std::function<void(const FileNode&)>;

    virtual ~IDiskScanner() = default;

    /// Human-readable backend identity, e.g. "linux/getdents64" or "win32/mft".
    [[nodiscard]] virtual std::string_view backendName() const noexcept = 0;

    /// Blocking scan; callers on the GUI must run it on a worker thread.
    virtual ScanResult scan(const ScanOptions& options, const ProgressCallback& progress = {},
                            const PartialResultCallback& partial = {}) = 0;

    /// Cooperative cancellation; safe to call from another thread.
    virtual void requestCancel() = 0;
    [[nodiscard]] virtual bool isScanning() const noexcept = 0;
};

}  // namespace rivadisk
