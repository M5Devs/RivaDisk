// RivaDisk - GPLv3 - see LICENSE
// OS-agnostic value types shared by every layer. Deliberately Qt-free so the
// core can be reused by a headless CLI and by unit tests.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace rivadisk {

using ByteCount = std::uint64_t;

enum class FileKind : std::uint8_t {
    Directory,
    RegularFile,
    Symlink,
    Special,
};

/// A failure reported by any backend. Backends fill `code` with a stable,
/// machine-readable identifier (e.g. "E_NOT_IMPLEMENTED", "EACCES") and leave
/// `message` for humans.
struct ScanError {
    std::string code;
    std::string message;

    [[nodiscard]] bool empty() const noexcept { return code.empty() && message.empty(); }
    explicit operator bool() const noexcept { return !empty(); }
};

enum class ScanPhase : std::uint8_t {
    Idle,
    Enumerating,
    Hashing,
    Aggregating,
    Finished,
    Failed,
    Cancelled,
};

/// Options accepted by IDiskScanner. Kept flat and copyable so it can be
/// captured by a worker thread.
struct ScanOptions {
    std::filesystem::path root;
    bool followSymlinks = false;
    bool stayOnOneFileSystem = true;
    bool includeHidden = true;
    /// 0 means "no depth limit".
    std::uint32_t maxDepth = 0;
    /// 0 means "let the backend choose" (typically hardware_concurrency).
    std::uint32_t workerThreads = 0;
};

/// Progress emitted from a backend worker. `fraction` is negative while the
/// backend cannot estimate the remaining work (typical for MFT/syscall walks).
struct ScanProgress {
    ScanPhase phase = ScanPhase::Idle;
    std::filesystem::path currentPath;
    ByteCount bytesDiscovered = 0;
    std::uint64_t entriesVisited = 0;
    double fraction = -1.0;
};

/// MangoDisk-style coverage accounting: a scan reports what it could not
/// measure instead of silently under-reporting disk usage.
struct ScanCoverage {
    std::uint64_t permissionDenied = 0;
    std::uint64_t readErrors = 0;
    std::uint64_t excluded = 0;
    std::uint64_t linksAndMounts = 0;
    std::uint64_t other = 0;

    [[nodiscard]] std::uint64_t omitted() const noexcept {
        return permissionDenied + readErrors + excluded + linksAndMounts + other;
    }
};

}  // namespace rivadisk
