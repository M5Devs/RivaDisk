// RivaDisk - GPLv3 - see LICENSE
// Parallel Linux/Android space scanner.
//
// Directory enumeration uses openat(2) + getdents64(2) into a 64 KiB buffer.
// Metadata comes from statx(2) (raw syscall so old Android NDKs link) and falls
// back to fstatat(2) automatically when the kernel or seccomp layer answers
// ENOSYS/EINVAL/EPERM (pre-4.11 Android kernels, hardened sandboxes).
//
// Safety properties:
//   * symlinks are never followed,
//   * mount boundaries are honoured by comparing major/minor device numbers,
//   * hard-linked files are charged once per (dev, inode),
//   * read/permission failures become ScanCoverage counters, never exceptions.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif

#include "platform/unix/linux/LinuxDiskScanner.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/FileNode.hpp"

namespace rivadisk::linux {
namespace {

constexpr std::size_t kDirectoryBufferBytes = 64 * 1024;
constexpr std::uint32_t kDefaultThreads = 4;
constexpr std::uint32_t kMaxThreads = 32;
constexpr std::uint32_t kMaxTreeDepth = 4096;
constexpr auto kProgressInterval = std::chrono::milliseconds(90);

// AT_STATX_SYNC_AS_STAT is 0: "stat as stat(2) would", without forcing a sync.
constexpr int kStatxSyncFlags = 0;
// STATX_BASIC_STATS from <linux/stat.h>; kept local to avoid UAPI/glibc clashes.
constexpr unsigned int kStatxBasicStats = 0x000007ffU;

/// struct linux_dirent64 as returned by getdents64(2); the kernel owns the tail.
struct LinuxDirent64 {
    std::uint64_t d_ino;
    std::int64_t d_off;
    unsigned short d_reclen;
    unsigned char d_type;
    char d_name[1];
};

/// Kernel ABI mirror of struct statx, used through syscall(SYS_statx) so that
/// Android NDKs without the libc wrapper still work. Layout is fixed by Linux.
struct KernelStatxTimestamp {
    std::int64_t tvSec;
    std::uint32_t tvNsec;
    std::int32_t reserved;
};

struct KernelStatx {
    std::uint32_t mask;
    std::uint32_t blksize;
    std::uint64_t attributes;
    std::uint32_t nlink;
    std::uint32_t uid;
    std::uint32_t gid;
    std::uint16_t mode;
    std::uint16_t spare0;
    std::uint64_t ino;
    std::uint64_t size;
    std::uint64_t blocks;
    std::uint64_t attributesMask;
    KernelStatxTimestamp atime;
    KernelStatxTimestamp btime;
    KernelStatxTimestamp ctime;
    KernelStatxTimestamp mtime;
    std::uint32_t rdevMajor;
    std::uint32_t rdevMinor;
    std::uint32_t devMajor;
    std::uint32_t devMinor;
    std::uint64_t mntId;
    std::uint32_t dioMemAlign;
    std::uint32_t dioOffsetAlign;
    std::uint64_t spare3[12];
};

static_assert(sizeof(KernelStatx) == 256, "struct statx ABI must stay 256 bytes");

struct FileStat {
    mode_t mode = 0;
    ByteCount size = 0;
    ByteCount blocks = 0;
    std::uint64_t inode = 0;
    std::uint32_t nlink = 0;
    std::uint64_t device = 0;  // opaque st_dev; only equality is needed
    std::int64_t mtimeNs = 0;
};

std::int64_t timespecToNs(std::int64_t seconds, std::uint32_t nanoseconds) {
    return seconds * 1000000000LL + static_cast<std::int64_t>(nanoseconds);
}

// Canonical Linux dev_t encoding, independent of libc helpers. statx gives
// major/minor, fstatat gives an encoded st_dev; both must compare equal even if
// a scan switches from statx to fstatat halfway through.
std::uint64_t encodeDevice(std::uint32_t major, std::uint32_t minor) {
    return (minor & 0xffULL) | (static_cast<std::uint64_t>(major) << 8) |
           ((static_cast<std::uint64_t>(minor) & ~0xffULL) << 12);
}

std::uint64_t canonicalDevice(std::uint64_t device) {
    const std::uint32_t major = static_cast<std::uint32_t>((device >> 8) & 0xfff);
    const std::uint32_t minor =
        static_cast<std::uint32_t>((device & 0xff) | ((device >> 12) & 0xfff00));
    return encodeDevice(major, minor);
}

#if defined(__ANDROID__) && !defined(__LP64__)
// Android 4.4 (32-bit) predates the 64-bit-off_t `stat`; the legacy stat64
// interface is the only way to see large files and 64-bit inodes correctly.
FileStat fromLegacyStat64(const struct stat64& st) {
    FileStat result;
    result.mode = st.st_mode;
    result.size = static_cast<ByteCount>(st.st_size);
    result.blocks = static_cast<ByteCount>(st.st_blocks);
    result.inode = static_cast<std::uint64_t>(st.st_ino);
    result.nlink = static_cast<std::uint32_t>(st.st_nlink);
    result.device = canonicalDevice(static_cast<std::uint64_t>(st.st_dev));
    result.mtimeNs = timespecToNs(static_cast<std::int64_t>(st.st_mtime),
                                  static_cast<std::uint32_t>(st.st_mtime_nsec));
    return result;
}

bool posixStatAt(int dirFd, const char* name, FileStat& out) {
    struct stat64 st {};
    int rc = 0;
#if defined(SYS_fstatat64)
    rc = static_cast<int>(::syscall(SYS_fstatat64, dirFd, name, &st, AT_SYMLINK_NOFOLLOW));
#else
    rc = ::fstatat64(dirFd, name, &st, AT_SYMLINK_NOFOLLOW);
#endif
    if (rc != 0) {
        return false;
    }
    out = fromLegacyStat64(st);
    return true;
}

bool posixStatRoot(const std::string& path, FileStat& out) {
    struct stat64 st {};
    int rc = 0;
#if defined(SYS_fstatat64)
    rc = static_cast<int>(::syscall(SYS_fstatat64, AT_FDCWD, path.c_str(), &st, 0));
#else
    rc = ::fstatat64(AT_FDCWD, path.c_str(), &st, 0);
#endif
    if (rc != 0) {
        return false;
    }
    out = fromLegacyStat64(st);
    return true;
}

bool readDirectoryMtime(int dirFd, std::int64_t& out) {
    struct stat64 st {};
    if (::fstat64(dirFd, &st) != 0) {
        return false;
    }
    out = fromLegacyStat64(st).mtimeNs;
    return true;
}
#else
FileStat fromPosixStat(const struct stat& st) {
    FileStat result;
    result.mode = st.st_mode;
    result.size = static_cast<ByteCount>(st.st_size);
    result.blocks = static_cast<ByteCount>(st.st_blocks);
    result.inode = static_cast<std::uint64_t>(st.st_ino);
    result.nlink = static_cast<std::uint32_t>(st.st_nlink);
    result.device = canonicalDevice(static_cast<std::uint64_t>(st.st_dev));
    result.mtimeNs = timespecToNs(static_cast<std::int64_t>(st.st_mtim.tv_sec),
                                  static_cast<std::uint32_t>(st.st_mtim.tv_nsec));
    return result;
}

bool posixStatAt(int dirFd, const char* name, FileStat& out) {
    struct stat st {};
    if (::fstatat(dirFd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
        return false;
    }
    out = fromPosixStat(st);
    return true;
}

bool posixStatRoot(const std::string& path, FileStat& out) {
    struct stat st {};
    if (::fstatat(AT_FDCWD, path.c_str(), &st, 0) != 0) {
        return false;
    }
    out = fromPosixStat(st);
    return true;
}

bool readDirectoryMtime(int dirFd, std::int64_t& out) {
    struct stat st {};
    if (::fstat(dirFd, &st) != 0) {
        return false;
    }
    out = fromPosixStat(st).mtimeNs;
    return true;
}
#endif

#if defined(SYS_statx)
FileStat fromKernelStatx(const KernelStatx& stx) {
    FileStat result;
    result.mode = static_cast<mode_t>(stx.mode);
    result.size = stx.size;
    result.blocks = stx.blocks;
    result.inode = stx.ino;
    result.nlink = stx.nlink;
    result.device = encodeDevice(stx.devMajor, stx.devMinor);
    result.mtimeNs = timespecToNs(stx.mtime.tvSec, stx.mtime.tvNsec);
    return result;
}
#endif

/// Kernel-level statx support, flipped off permanently after ENOSYS/EINVAL/EPERM.
std::atomic_bool& kernelStatxSupported() {
    static std::atomic_bool supported{true};
    return supported;
}

/// Tests (and constrained devices) can force the fstatat path.
bool envDisablesStatx() {
    const char* value = std::getenv("RIVADISK_DISABLE_STATX");
    return value != nullptr && value[0] != '\0' && std::strcmp(value, "0") != 0;
}

bool statRootPath(const std::string& path, FileStat& out, std::atomic_bool& useStatx) {
#if defined(SYS_statx)
    if (useStatx.load(std::memory_order_relaxed)) {
        KernelStatx stx {};
        if (::syscall(SYS_statx, AT_FDCWD, path.c_str(), kStatxSyncFlags, kStatxBasicStats, &stx) == 0) {
            out = fromKernelStatx(stx);
            return true;
        }
        const int error = errno;
        if (error == ENOSYS || error == EINVAL || error == EPERM) {
            useStatx.store(false, std::memory_order_relaxed);
            kernelStatxSupported().store(false, std::memory_order_relaxed);
        } else {
            errno = error;
            return false;
        }
    }
#else
    (void)useStatx;
#endif
    return posixStatRoot(path, out);
}

bool statEntryAt(int dirFd, const char* name, FileStat& out, std::atomic_bool& useStatx) {
#if defined(SYS_statx)
    if (useStatx.load(std::memory_order_relaxed)) {
        KernelStatx stx {};
        if (::syscall(SYS_statx, dirFd, name, AT_SYMLINK_NOFOLLOW | kStatxSyncFlags, kStatxBasicStats, &stx) == 0) {
            out = fromKernelStatx(stx);
            return true;
        }
        const int error = errno;
        if (error == ENOSYS || error == EINVAL || error == EPERM) {
            // Pre-4.11 Android kernels, seccomp filters and some FUSE mounts.
            useStatx.store(false, std::memory_order_relaxed);
            kernelStatxSupported().store(false, std::memory_order_relaxed);
        } else {
            errno = error;
            return false;
        }
    }
#else
    (void)useStatx;
#endif
    return posixStatAt(dirFd, name, out);
}

struct FileId {
    std::uint64_t device = 0;
    std::uint64_t inode = 0;

    [[nodiscard]] bool operator==(const FileId& other) const noexcept {
        return device == other.device && inode == other.inode;
    }
};

struct FileIdHash {
    [[nodiscard]] std::size_t operator()(const FileId& id) const noexcept {
        std::uint64_t hash = 0xcbf29ce484222325ULL;
        const auto mix = [&hash](std::uint64_t value) {
            hash ^= value;
            hash *= 0x100000001b3ULL;
        };
        mix(id.device);
        mix(id.inode);
        return static_cast<std::size_t>(hash);
    }
};

struct DirEntryRecord {
    std::string name;
    FileKind kind = FileKind::RegularFile;
    ByteCount size = 0;
    ByteCount allocated = 0;
    std::int64_t modifiedAtUnixNs = 0;
    std::string childPath;
    FileId hardlinkId;
    bool isHardlink = false;
};

struct DirResult {
    std::int64_t modifiedAtUnixNs = 0;
    std::vector<DirEntryRecord> entries;
};

struct DirTask {
    std::string path;
    std::uint32_t depth = 0;
};

std::string joinPath(const std::string& directory, const std::string& name) {
    std::string joined;
    joined.reserve(directory.size() + name.size() + 1);
    joined = directory;
    if (joined.empty() || joined.back() != '/') {
        joined.push_back('/');
    }
    joined += name;
    return joined;
}

std::string errnoCode(int error) {
    switch (error) {
        case EACCES:
            return "EACCES";
        case EPERM:
            return "EPERM";
        case ENOENT:
            return "ENOENT";
        case ENOTDIR:
            return "ENOTDIR";
        case ELOOP:
            return "ELOOP";
        case ENAMETOOLONG:
            return "ENAMETOOLONG";
        case ESTALE:
            return "ESTALE";
        default:
            return "EIO";
    }
}

ScanError makeError(int error, const std::string& path) {
    const std::string reason = std::strerror(error);
    return ScanError{errnoCode(error), reason + ": " + path};
}

FileKind kindFromMode(mode_t mode) {
    if (S_ISDIR(mode)) {
        return FileKind::Directory;
    }
    if (S_ISLNK(mode)) {
        return FileKind::Symlink;
    }
    if (S_ISREG(mode)) {
        return FileKind::RegularFile;
    }
    return FileKind::Special;
}

class SharedState {
public:
    void configure(const ScanOptions& options, const IDiskScanner::ProgressCallback& callback,
                   std::atomic_bool& cancelFlag, bool useStatx, std::uint64_t rootDevice) {
        m_options = &options;
        m_progress = callback;
        m_cancelFlag = &cancelFlag;
        m_statxEnabled.store(useStatx, std::memory_order_relaxed);
        m_rootDevice = rootDevice;
    }

    [[nodiscard]] bool isCancelled() const noexcept {
        return m_cancelFlag->load(std::memory_order_relaxed);
    }

    [[nodiscard]] std::atomic_bool& statxEnabled() noexcept { return m_statxEnabled; }

    void enqueue(DirTask task) {
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            if (m_done) {
                return;
            }
            m_queue.push_back(std::move(task));
            ++m_pending;
        }
        m_queueCv.notify_one();
    }

    bool pop(DirTask& task) {
        std::unique_lock<std::mutex> lock(m_queueMutex);
        m_queueCv.wait(lock, [this] { return m_done || !m_queue.empty(); });
        if (m_done) {
            return false;
        }
        task = std::move(m_queue.front());
        m_queue.pop_front();
        return true;
    }

    void taskFinished() {
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            if (m_done) {
                return;
            }
            if (m_pending > 0) {
                --m_pending;
            }
            if (m_pending == 0) {
                m_done = true;
            }
        }
        m_queueCv.notify_all();
    }

    void recordError(int error) {
        if (error == EACCES || error == EPERM) {
            m_permissionDenied.fetch_add(1, std::memory_order_relaxed);
        } else {
            m_readErrors.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void report(bool force, ScanPhase phase, const std::string& currentPath) {
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lock(m_progressMutex);
        if (!force && m_lastProgress.time_since_epoch().count() != 0 &&
            now - m_lastProgress < kProgressInterval) {
            return;
        }
        m_lastProgress = now;
        if (!m_progress) {
            return;
        }
        ScanProgress event;
        event.phase = phase;
        event.currentPath = std::filesystem::path(currentPath);
        event.entriesVisited = m_entries.load(std::memory_order_relaxed);
        event.bytesDiscovered = m_allocatedBytes.load(std::memory_order_relaxed);
        event.fraction = -1.0;
        m_progress(event);
    }

    [[nodiscard]] const ScanOptions& options() const { return *m_options; }
    [[nodiscard]] std::uint64_t rootDevice() const { return m_rootDevice; }

    std::atomic_bool m_firstDirectoryReport{false};
    std::atomic<std::uint64_t> m_entries{0};
    std::atomic<std::uint64_t> m_directories{0};
    std::atomic<std::uint64_t> m_logicalBytes{0};
    std::atomic<std::uint64_t> m_allocatedBytes{0};
    std::atomic<std::uint64_t> m_permissionDenied{0};
    std::atomic<std::uint64_t> m_readErrors{0};
    std::atomic<std::uint64_t> m_excluded{0};
    std::atomic<std::uint64_t> m_linksAndMounts{0};
    std::atomic<std::uint64_t> m_other{0};

    std::mutex m_resultsMutex;
    std::unordered_map<std::string, DirResult> m_results;

private:
    const ScanOptions* m_options = nullptr;
    IDiskScanner::ProgressCallback m_progress;
    std::atomic_bool* m_cancelFlag = nullptr;
    std::atomic_bool m_statxEnabled{true};
    std::uint64_t m_rootDevice = 0;

    std::mutex m_queueMutex;
    std::condition_variable m_queueCv;
    std::deque<DirTask> m_queue;
    std::size_t m_pending = 0;
    bool m_done = false;

    std::mutex m_progressMutex;
    std::chrono::steady_clock::time_point m_lastProgress{};
};

void processDirectory(const DirTask& task, SharedState& shared, std::vector<char>& buffer) {
    if (shared.isCancelled()) {
        return;
    }

    int openFlags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;
#ifdef O_LARGEFILE
    openFlags |= O_LARGEFILE;
#endif
#if defined(SYS_openat)
    // Raw syscall: bionic only exposed openat() as a symbol from Android 5.0,
    // while the kernel syscall exists on KitKat.
    const int dirFd = static_cast<int>(::syscall(SYS_openat, AT_FDCWD, task.path.c_str(),
                                                 openFlags, 0));
#else
    const int dirFd = ::openat(AT_FDCWD, task.path.c_str(), openFlags);
#endif
    if (dirFd < 0) {
        shared.recordError(errno);
        return;
    }
    shared.m_directories.fetch_add(1, std::memory_order_relaxed);

    const ScanOptions& options = shared.options();
    std::vector<DirEntryRecord> entries;
    std::int64_t directoryMtime = 0;
    bool readFailed = false;

    while (!shared.isCancelled()) {
        const long bytesRead = ::syscall(SYS_getdents64, dirFd, buffer.data(), buffer.size());
        if (bytesRead < 0) {
            if (errno == EINTR) {
                continue;
            }
            shared.recordError(errno);
            readFailed = true;
            break;
        }
        if (bytesRead == 0) {
            break;
        }

        long offset = 0;
        while (offset < bytesRead) {
            if (shared.isCancelled()) {
                break;
            }
            auto* dirent = reinterpret_cast<LinuxDirent64*>(buffer.data() + offset);
            const std::size_t nameOffset = offsetof(LinuxDirent64, d_name);
            if (dirent->d_reclen < nameOffset + 2 ||
                offset + static_cast<long>(dirent->d_reclen) > bytesRead) {
                shared.m_readErrors.fetch_add(1, std::memory_order_relaxed);
                readFailed = true;
                break;
            }
            offset += dirent->d_reclen;

            const std::size_t maxName = dirent->d_reclen - nameOffset;
            const std::size_t nameLength = ::strnlen(dirent->d_name, maxName);
            if (nameLength == 0) {
                continue;
            }
            if (dirent->d_name[0] == '.' &&
                (nameLength == 1 || (nameLength == 2 && dirent->d_name[1] == '.'))) {
                continue;
            }

            FileStat st;
            if (!statEntryAt(dirFd, dirent->d_name, st, shared.statxEnabled())) {
                shared.recordError(errno);
                continue;
            }

            const FileKind kind = kindFromMode(st.mode);
            if (kind == FileKind::Symlink) {
                // A symlink is an omission, never a directory to descend into.
                shared.m_linksAndMounts.fetch_add(1, std::memory_order_relaxed);
                continue;
            }

            DirEntryRecord record;
            record.name.assign(dirent->d_name, nameLength);
            record.kind = kind;
            record.modifiedAtUnixNs = st.mtimeNs;

            if (kind == FileKind::Directory) {
                if (options.stayOnOneFileSystem && st.device != shared.rootDevice()) {
                    shared.m_linksAndMounts.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                const std::uint32_t childDepth = task.depth + 1;
                if (options.maxDepth != 0 && childDepth > options.maxDepth) {
                    shared.m_excluded.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                record.childPath = joinPath(task.path, record.name);
            } else {
                record.size = st.size;
                record.allocated = st.blocks * 512ULL;
                if (kind == FileKind::RegularFile && st.nlink > 1) {
                    // Resolved after the walk so the charged link does not depend
                    // on which worker happened to see the inode first.
                    record.isHardlink = true;
                    record.hardlinkId = FileId{st.device, st.inode};
                }
                shared.m_logicalBytes.fetch_add(record.size, std::memory_order_relaxed);
                shared.m_allocatedBytes.fetch_add(record.allocated, std::memory_order_relaxed);
            }

            shared.m_entries.fetch_add(1, std::memory_order_relaxed);
            entries.push_back(std::move(record));
        }

        if (readFailed) {
            break;
        }
    }

    readDirectoryMtime(dirFd, directoryMtime);
    ::close(dirFd);

    std::vector<std::string> childDirectories;
    childDirectories.reserve(entries.size() / 4 + 1);
    for (const DirEntryRecord& entry : entries) {
        if (entry.kind == FileKind::Directory && !entry.childPath.empty()) {
            childDirectories.push_back(entry.childPath);
        }
    }

    {
        std::lock_guard<std::mutex> lock(shared.m_resultsMutex);
        shared.m_results.emplace(task.path, DirResult{directoryMtime, std::move(entries)});
    }

    if (!shared.isCancelled()) {
        for (const std::string& childPath : childDirectories) {
            shared.enqueue(DirTask{childPath, task.depth + 1});
        }
    }

    if (!shared.m_firstDirectoryReport.exchange(true, std::memory_order_relaxed)) {
        // Give the UI an early sample even when the whole scan is quick.
        shared.report(true, ScanPhase::Enumerating, task.path);
    } else {
        shared.report(false, ScanPhase::Enumerating, task.path);
    }
}

/// Charges each multiply-linked inode once, at the lexicographically first
/// path. Parallel traversal makes first-seen order nondeterministic; this pass
/// is deterministic and keeps the sum stable.
void resolveHardlinks(std::unordered_map<std::string, DirResult>& results) {
    struct Location {
        std::string directory;
        std::size_t index = 0;
        std::string path;
    };
    std::unordered_map<FileId, std::vector<Location>, FileIdHash> groups;
    for (auto& [directory, result] : results) {
        for (std::size_t i = 0; i < result.entries.size(); ++i) {
            DirEntryRecord& entry = result.entries[i];
            if (!entry.isHardlink) {
                continue;
            }
            groups[entry.hardlinkId].push_back(
                Location{directory, i, joinPath(directory, entry.name)});
        }
    }
    for (auto& [id, locations] : groups) {
        (void)id;
        if (locations.size() < 2) {
            continue;
        }
        const auto winner = std::min_element(
            locations.begin(), locations.end(),
            [](const Location& left, const Location& right) { return left.path < right.path; });
        for (const Location& location : locations) {
            if (&location == &*winner) {
                continue;
            }
            DirEntryRecord& entry = results[location.directory].entries[location.index];
            entry.size = 0;
            entry.allocated = 0;
        }
    }
}

FileNode buildNode(const std::string& path, const std::string& name,
                   const std::unordered_map<std::string, DirResult>& results,
                   std::uint32_t depth) {
    FileNode node(name, FileKind::Directory);
    node.path = std::filesystem::path(path);
    if (depth > kMaxTreeDepth) {
        return node;
    }
    const auto it = results.find(path);
    if (it == results.end()) {
        return node;
    }
    node.modifiedAtUnixNs = it->second.modifiedAtUnixNs;
    for (const DirEntryRecord& entry : it->second.entries) {
        if (entry.kind == FileKind::Directory) {
            node.addChild(buildNode(entry.childPath, entry.name, results, depth + 1));
            continue;
        }
        FileNode child(entry.name, entry.kind);
        child.path = std::filesystem::path(joinPath(path, entry.name));
        child.size = entry.size;
        child.allocatedSize = entry.allocated;
        child.modifiedAtUnixNs = entry.modifiedAtUnixNs;
        node.addChild(std::move(child));
    }
    return node;
}

std::uint32_t resolveThreadCount(const ScanOptions& options) {
    if (options.workerThreads != 0) {
        return std::clamp(options.workerThreads, 1U, kMaxThreads);
    }
    const unsigned hardware = std::thread::hardware_concurrency();
    return std::clamp(hardware == 0 ? kDefaultThreads : hardware, 2U, kMaxThreads);
}

}  // namespace

std::string_view LinuxDiskScanner::backendName() const noexcept {
    return "linux/openat+getdents64+statx(fstatat-fallback)";
}

ScanResult LinuxDiskScanner::scan(const ScanOptions& options, const ProgressCallback& progress,
                                  const PartialResultCallback& /*partial*/) {
    // Mark scanning first so requestCancel() can distinguish "before start"
    // (pending) from "already running" (immediate), then consume any pending
    // request instead of losing it to the reset.
    m_scanning.store(true, std::memory_order_relaxed);
    m_cancelled.store(m_cancelPending.exchange(false, std::memory_order_relaxed),
                      std::memory_order_relaxed);

    struct ScanningGuard {
        std::atomic_bool& flag;
        ~ScanningGuard() { flag.store(false, std::memory_order_relaxed); }
    } guard{m_scanning};

    const auto started = std::chrono::steady_clock::now();
    ScanResult result;
    result.root = options.root;

    const auto finishWithError = [&result, &started](ScanError error) {
        result.ok = false;
        result.error = std::move(error);
        result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started);
        return result;
    };

    if (options.root.empty()) {
        return finishWithError(ScanError{"EINVAL", "Scan root is empty"});
    }

    std::atomic_bool useStatx{!envDisablesStatx() && kernelStatxSupported().load()};

    FileStat rootStat;
    if (!statRootPath(options.root.string(), rootStat, useStatx)) {
        const int error = errno;
        ScanError scanError = makeError(error, options.root.string());
        ScanProgress failure;
        failure.phase = ScanPhase::Failed;
        failure.currentPath = options.root;
        if (progress) {
            progress(failure);
        }
        return finishWithError(std::move(scanError));
    }
    if (!S_ISDIR(rootStat.mode)) {
        return finishWithError(
            ScanError{"ENOTDIR", "Scan root is not a directory: " + options.root.string()});
    }

    std::string rootPath = options.root.string();
    if (char* resolved = ::realpath(options.root.c_str(), nullptr); resolved != nullptr) {
        rootPath = resolved;
        std::free(resolved);
    }
    result.root = std::filesystem::path(rootPath);

    std::string rootName = std::filesystem::path(rootPath).filename().string();
    if (rootName.empty()) {
        rootName = rootPath;
    }

    SharedState shared;
    shared.configure(options, progress, m_cancelled, useStatx.load(), rootStat.device);
    shared.report(true, ScanPhase::Enumerating, rootPath);
    shared.enqueue(DirTask{rootPath, 0});

    const std::uint32_t threadCount = resolveThreadCount(options);
    std::vector<std::thread> workers;
    workers.reserve(threadCount);
    for (std::uint32_t i = 0; i < threadCount; ++i) {
        workers.emplace_back([&shared] {
            thread_local std::vector<char> buffer(kDirectoryBufferBytes);
            DirTask task;
            while (shared.pop(task)) {
                processDirectory(task, shared, buffer);
                shared.taskFinished();
            }
        });
    }
    for (std::thread& worker : workers) {
        worker.join();
    }

    resolveHardlinks(shared.m_results);
    result.tree = buildNode(rootPath, rootName, shared.m_results, 0);
    result.tree.recomputeAggregates();

    result.coverage.permissionDenied = shared.m_permissionDenied.load();
    result.coverage.readErrors = shared.m_readErrors.load();
    result.coverage.excluded = shared.m_excluded.load();
    result.coverage.linksAndMounts = shared.m_linksAndMounts.load();
    result.coverage.other = shared.m_other.load();
    result.entriesVisited = shared.m_entries.load();
    result.directoriesVisited = shared.m_directories.load();
    result.cancelled = m_cancelled.load(std::memory_order_relaxed);
    result.ok = !result.cancelled;
    result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);

    shared.report(true, result.cancelled ? ScanPhase::Cancelled : ScanPhase::Finished, rootPath);
    return result;
}

void LinuxDiskScanner::requestCancel() {
    if (m_scanning.load(std::memory_order_relaxed)) {
        m_cancelled.store(true, std::memory_order_relaxed);
    } else {
        m_cancelPending.store(true, std::memory_order_relaxed);
    }
}

bool LinuxDiskScanner::isScanning() const noexcept {
    return m_scanning.load(std::memory_order_relaxed);
}

}  // namespace rivadisk::linux
