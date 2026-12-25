// RivaDisk - GPLv3 - see LICENSE

#if defined(__APPLE__)

#include "platform/unix/macos/MacOSDiskScanner.hpp"

#include <fcntl.h>
#include <sys/attr.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/vnode.h>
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
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/FileNode.hpp"

namespace rivadisk::macos {
namespace {

constexpr std::size_t kDirectoryBufferBytes = 64 * 1024;
constexpr std::uint32_t kDefaultThreads = 4;
constexpr std::uint32_t kMaxThreads = 32;
constexpr std::uint32_t kMaxTreeDepth = 4096;
constexpr auto kProgressInterval = std::chrono::milliseconds(90);

struct DirEntryRecord {
    std::string name;
    FileKind kind = FileKind::RegularFile;
    ByteCount size = 0;
    ByteCount allocated = 0;
    std::int64_t modifiedAtUnixNs = 0;
    std::string childPath;
};

struct DirResult {
    std::int64_t modifiedAtUnixNs = 0;
    std::vector<DirEntryRecord> entries;
};

struct DirTask {
    std::string path;
    std::uint32_t depth = 0;
};

struct FileId {
    std::int32_t deviceId = 0;
    std::uint64_t fileId = 0;

    [[nodiscard]] bool operator==(const FileId& other) const noexcept {
        return deviceId == other.deviceId && fileId == other.fileId;
    }
};

struct FileIdHash {
    [[nodiscard]] std::size_t operator()(const FileId& id) const noexcept {
        std::size_t hash = 0xcbf29ce484222325ULL;
        hash ^= static_cast<std::size_t>(static_cast<std::uint32_t>(id.deviceId));
        hash *= 0x100000001b3ULL;
        hash ^= static_cast<std::size_t>(id.fileId);
        hash *= 0x100000001b3ULL;
        return hash;
    }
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
        default:
            return "EIO";
    }
}

ScanError makeError(int error, const std::string& path) {
    return ScanError{errnoCode(error), std::string(std::strerror(error)) + ": " + path};
}

/// APFS firmlinks (macOS 10.15+) bridge the read-only system volume to the data
/// volume. They look like mount boundaries but must be traversed when scanning
/// "/", otherwise /Users, /Applications and /usr/local vanish from the tree.
std::unordered_set<std::string> loadFirmlinkRoots() {
    std::unordered_set<std::string> roots;
    std::ifstream file("/usr/share/firmlinks");
    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] != '/') {
            continue;
        }
        const std::size_t separator = line.find_first_of("\t ");
        const std::string source = line.substr(0, separator);
        if (!source.empty()) {
            roots.insert(source);
        }
    }
    return roots;
}

class AttributeStream {
public:
    AttributeStream(const std::uint8_t* begin, const std::uint8_t* end)
        : m_cursor(begin), m_end(end) {}

    bool next(const std::uint8_t*& value, std::uint32_t& size) {
        if (m_cursor + sizeof(std::uint32_t) > m_end) {
            return false;
        }
        std::memcpy(&size, m_cursor, sizeof(size));
        m_cursor += sizeof(size);
        if (m_cursor + size > m_end) {
            return false;
        }
        value = m_cursor;
        m_cursor += size;
        return true;
    }

private:
    const std::uint8_t* m_cursor;
    const std::uint8_t* m_end;
};

struct ParsedEntry {
    std::string name;
    std::uint32_t objectType = 0;
    std::int32_t deviceId = 0;
    std::uint64_t fileId = 0;
    std::uint32_t entryError = 0;
    std::uint32_t linkCount = 1;
    std::int64_t dataLength = 0;
    std::int64_t allocatedSize = 0;
    bool hasDataLength = false;
    bool hasAllocatedSize = false;
    std::int64_t modifiedAtUnixNs = 0;
};

bool parseEntry(const std::uint8_t* entry, const std::uint8_t* bufferEnd, ParsedEntry& out) {
    if (entry + sizeof(std::uint32_t) + sizeof(attribute_set_t) > bufferEnd) {
        return false;
    }
    std::uint32_t entryLength = 0;
    std::memcpy(&entryLength, entry, sizeof(entryLength));
    if (entryLength < sizeof(std::uint32_t) + sizeof(attribute_set_t) ||
        entry + entryLength > bufferEnd) {
        return false;
    }

    attribute_set_t returned {};
    std::memcpy(&returned, entry + sizeof(entryLength), sizeof(returned));
    AttributeStream stream(entry + sizeof(entryLength) + sizeof(returned), entry + entryLength);
    const std::uint8_t* value = nullptr;
    std::uint32_t size = 0;

    if ((returned.commonattr & ATTR_CMN_NAME) != 0) {
        if (!stream.next(value, size)) {
            return false;
        }
        if (size >= sizeof(attrreference_t)) {
            attrreference_t reference {};
            std::memcpy(&reference, value, sizeof(reference));
            const std::uint8_t* data = value + reference.attr_dataoffset;
            if (reference.attr_length > 0 && data >= entry &&
                data + reference.attr_length <= entry + entryLength) {
                std::string name(reinterpret_cast<const char*>(data), reference.attr_length);
                if (!name.empty() && name.back() == '\0') {
                    name.pop_back();
                }
                if (name.find('/') == std::string::npos) {
                    out.name = std::move(name);
                }
            }
        }
    }
    if ((returned.commonattr & ATTR_CMN_DEVID) != 0) {
        if (!stream.next(value, size)) {
            return false;
        }
        if (size >= sizeof(dev_t)) {
            dev_t device = 0;
            std::memcpy(&device, value, sizeof(device));
            out.deviceId = static_cast<std::int32_t>(device);
        }
    }
    if ((returned.commonattr & ATTR_CMN_OBJTYPE) != 0) {
        if (!stream.next(value, size)) {
            return false;
        }
        if (size >= sizeof(fsobj_type_t)) {
            fsobj_type_t type = VREG;
            std::memcpy(&type, value, sizeof(type));
            out.objectType = static_cast<std::uint32_t>(type);
        }
    }
    if ((returned.commonattr & ATTR_CMN_MODTIME) != 0) {
        if (!stream.next(value, size)) {
            return false;
        }
        if (size >= sizeof(struct timespec)) {
            struct timespec stamp {};
            std::memcpy(&stamp, value, sizeof(stamp));
            out.modifiedAtUnixNs = static_cast<std::int64_t>(stamp.tv_sec) * 1000000000LL +
                                   static_cast<std::int64_t>(stamp.tv_nsec);
        }
    }
    if ((returned.commonattr & ATTR_CMN_FLAGS) != 0) {
        if (!stream.next(value, size)) {
            return false;
        }
    }
    if ((returned.commonattr & ATTR_CMN_FILEID) != 0) {
        if (!stream.next(value, size)) {
            return false;
        }
        if (size >= sizeof(std::uint64_t)) {
            std::memcpy(&out.fileId, value, sizeof(out.fileId));
        }
    }
    if ((returned.commonattr & ATTR_CMN_ERROR) != 0) {
        if (!stream.next(value, size)) {
            return false;
        }
        if (size >= sizeof(std::uint32_t)) {
            std::memcpy(&out.entryError, value, sizeof(out.entryError));
        }
    }

    if ((returned.fileattr & ATTR_FILE_LINKCOUNT) != 0) {
        if (!stream.next(value, size)) {
            return false;
        }
        if (size >= sizeof(std::uint32_t)) {
            std::memcpy(&out.linkCount, value, sizeof(out.linkCount));
        }
    }
    if ((returned.fileattr & ATTR_FILE_ALLOCSIZE) != 0) {
        if (!stream.next(value, size)) {
            return false;
        }
        if (size >= sizeof(off_t)) {
            off_t allocated = 0;
            std::memcpy(&allocated, value, sizeof(allocated));
            out.allocatedSize = static_cast<std::int64_t>(allocated);
            out.hasAllocatedSize = true;
        }
    }
    if ((returned.fileattr & ATTR_FILE_DATALENGTH) != 0) {
        if (!stream.next(value, size)) {
            return false;
        }
        if (size >= sizeof(off_t)) {
            off_t length = 0;
            std::memcpy(&length, value, sizeof(length));
            out.dataLength = static_cast<std::int64_t>(length);
            out.hasDataLength = true;
        }
    }

    return out.entryError == 0;
}

class SharedState {
public:
    void configure(const ScanOptions& options, const IDiskScanner::ProgressCallback& callback,
                   std::atomic_bool& cancelFlag, std::int32_t rootDevice,
                   std::unordered_set<std::string> firmlinks) {
        m_options = &options;
        m_progress = callback;
        m_cancelFlag = &cancelFlag;
        m_rootDevice = rootDevice;
        m_firmlinks = std::move(firmlinks);
    }

    [[nodiscard]] bool isCancelled() const noexcept {
        return m_cancelFlag->load(std::memory_order_relaxed);
    }

    [[nodiscard]] bool isFirmlink(const std::string& path) const {
        return m_firmlinks.find(path) != m_firmlinks.end();
    }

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

    bool claimHardlink(const ParsedEntry& entry) {
        const FileId id{entry.deviceId, entry.fileId};
        std::lock_guard<std::mutex> lock(m_hardlinkMutex);
        return m_seenHardlinks.insert(id).second;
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
    [[nodiscard]] std::int32_t rootDevice() const { return m_rootDevice; }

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
    std::int32_t m_rootDevice = 0;
    std::unordered_set<std::string> m_firmlinks;

    std::mutex m_hardlinkMutex;
    std::unordered_set<FileId, FileIdHash> m_seenHardlinks;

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

    const int dirFd = ::open(task.path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dirFd < 0) {
        shared.recordError(errno);
        return;
    }
    shared.m_directories.fetch_add(1, std::memory_order_relaxed);

    attribute_set_t requested {};
    requested.commonattr = ATTR_CMN_RETURNED_ATTRS | ATTR_CMN_NAME | ATTR_CMN_DEVID |
                           ATTR_CMN_OBJTYPE | ATTR_CMN_MODTIME | ATTR_CMN_FILEID |
                           ATTR_CMN_ERROR;
    requested.fileattr = ATTR_FILE_LINKCOUNT | ATTR_FILE_ALLOCSIZE | ATTR_FILE_DATALENGTH;

    attrlist attributes {};
    attributes.bitmapcount = ATTR_BIT_MAP_COUNT;
    attributes.commonattr = requested.commonattr;
    attributes.fileattr = requested.fileattr;

    const ScanOptions& options = shared.options();
    std::vector<DirEntryRecord> entries;
    bool readFailed = false;

    while (!shared.isCancelled()) {
        const int count = ::getattrlistbulk(dirFd, &attributes, buffer.data(), buffer.size(),
                                            FSOPT_PACK_INVAL_ATTRS);
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            shared.recordError(errno);
            readFailed = true;
            break;
        }
        if (count == 0) {
            break;
        }

        const std::uint8_t* cursor = reinterpret_cast<const std::uint8_t*>(buffer.data());
        const std::uint8_t* bufferEnd = cursor + buffer.size();
        for (int i = 0; i < count; ++i) {
            if (shared.isCancelled()) {
                break;
            }
            ParsedEntry parsed;
            if (!parseEntry(cursor, bufferEnd, parsed)) {
                shared.m_readErrors.fetch_add(1, std::memory_order_relaxed);
                readFailed = true;
                break;
            }
            std::uint32_t entryLength = 0;
            std::memcpy(&entryLength, cursor, sizeof(entryLength));
            cursor += entryLength;

            if (parsed.name.empty() || parsed.name == "." || parsed.name == "..") {
                continue;
            }

            DirEntryRecord record;
            record.name = parsed.name;
            record.modifiedAtUnixNs = parsed.modifiedAtUnixNs;

            if (parsed.objectType == VLNK) {
                shared.m_linksAndMounts.fetch_add(1, std::memory_order_relaxed);
                continue;
            }

            const std::string childPath = joinPath(task.path, parsed.name);
            if (parsed.objectType == VDIR) {
                if (options.stayOnOneFileSystem && parsed.deviceId != shared.rootDevice()) {
                    // APFS firmlinks are the one legitimate device crossing.
                    if (!shared.isFirmlink(childPath)) {
                        shared.m_linksAndMounts.fetch_add(1, std::memory_order_relaxed);
                        continue;
                    }
                }
                const std::uint32_t childDepth = task.depth + 1;
                if (options.maxDepth != 0 && childDepth > options.maxDepth) {
                    shared.m_excluded.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                record.kind = FileKind::Directory;
                record.childPath = childPath;
            } else if (parsed.objectType == VREG) {
                record.kind = FileKind::RegularFile;
                record.size = parsed.hasDataLength ? static_cast<ByteCount>(parsed.dataLength) : 0;
                record.allocated =
                    parsed.hasAllocatedSize ? static_cast<ByteCount>(parsed.allocatedSize) : 0;
                // APFS dataless files (iCloud Drive placeholders) report a logical
                // length with zero allocated blocks. We never open file contents,
                // so materialising them is never triggered by a scan.
                if (parsed.linkCount > 1 && !shared.claimHardlink(parsed)) {
                    record.size = 0;
                    record.allocated = 0;
                }
                shared.m_logicalBytes.fetch_add(record.size, std::memory_order_relaxed);
                shared.m_allocatedBytes.fetch_add(record.allocated, std::memory_order_relaxed);
            } else {
                record.kind = FileKind::Special;
            }

            shared.m_entries.fetch_add(1, std::memory_order_relaxed);
            entries.push_back(std::move(record));
        }

        if (readFailed) {
            break;
        }
    }

    std::int64_t directoryMtime = 0;
    struct stat dirStat {};
    if (::fstat(dirFd, &dirStat) == 0) {
        directoryMtime = static_cast<std::int64_t>(dirStat.st_mtimespec.tv_sec) * 1000000000LL +
                         static_cast<std::int64_t>(dirStat.st_mtimespec.tv_nsec);
    }
    ::close(dirFd);

    std::vector<std::string> childDirectories;
    childDirectories.reserve(entries.size() / 4 + 1);
    for (const DirEntryRecord& entry : entries) {
        if (entry.kind == FileKind::Directory) {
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
        shared.report(true, ScanPhase::Enumerating, task.path);
    } else {
        shared.report(false, ScanPhase::Enumerating, task.path);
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

std::string_view MacOSDiskScanner::backendName() const noexcept {
    return "macos/getattrlistbulk";
}

ScanResult MacOSDiskScanner::scan(const ScanOptions& options, const ProgressCallback& progress,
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

    struct stat rootStat {};
    if (::stat(options.root.c_str(), &rootStat) != 0) {
        const int error = errno;
        ScanProgress failure;
        failure.phase = ScanPhase::Failed;
        failure.currentPath = options.root;
        if (progress) {
            progress(failure);
        }
        return finishWithError(makeError(error, options.root.string()));
    }
    if (!S_ISDIR(rootStat.st_mode)) {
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
    shared.configure(options, progress, m_cancelled, static_cast<std::int32_t>(rootStat.st_dev),
                     loadFirmlinkRoots());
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

void MacOSDiskScanner::requestCancel() {
    if (m_scanning.load(std::memory_order_relaxed)) {
        m_cancelled.store(true, std::memory_order_relaxed);
    } else {
        m_cancelPending.store(true, std::memory_order_relaxed);
    }
}

bool MacOSDiskScanner::isScanning() const noexcept {
    return m_scanning.load(std::memory_order_relaxed);
}

}  // namespace rivadisk::macos

#endif  // __APPLE__
