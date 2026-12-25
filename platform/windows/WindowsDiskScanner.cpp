// RivaDisk - GPLv3 - see LICENSE
// Windows dual-strategy scanner.
//
// Fast path: NTFS volume root + elevated process -> FSCTL_ENUM_USN_DATA builds
// the directory graph from MFT references, then allocations are fetched through
// OpenFileById()/FILE_STANDARD_INFO. The attempt is validated against a sample of
// real paths; any failure falls back instead of returning questionable data.
//
// Fallback: parallel FindFirstFileExW(FIND_FIRST_EX_LARGE_FETCH) walker that
// never descends into reparse points (symlinks/junctions), so it cannot loop.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601  // Windows 7 baseline; no Win10-only imports
#endif
#include <windows.h>
#include <winioctl.h>

#include "platform/windows/WindowsDiskScanner.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/FileNode.hpp"

namespace rivadisk::windows {
namespace {

constexpr std::size_t kUsnBufferBytes = 1024 * 1024;
constexpr std::size_t kDirectoryBufferEntries = 64 * 1024;
constexpr std::uint32_t kDefaultThreads = 4;
constexpr std::uint32_t kMaxThreads = 16;
constexpr std::uint32_t kMaxTreeDepth = 4096;
constexpr std::uint64_t kRootFileReference = 5;
constexpr std::uint64_t kFileReferenceMask = 0x0000FFFFFFFFFFFFULL;
constexpr auto kProgressInterval = std::chrono::milliseconds(90);

/// FSCTL_QUERY_USN_JOURNAL output (USN_JOURNAL_DATA_V0). Defined locally because
/// MinGW's winioctl.h does not ship the USN structures.
struct UsnJournalData {
    DWORDLONG usnJournalId;
    LONGLONG firstUsn;
    LONGLONG nextUsn;
    LONGLONG lowestValidUsn;
    LONGLONG maxUsn;
    DWORDLONG maximumSize;
    DWORDLONG allocationDelta;
};
static_assert(sizeof(UsnJournalData) == 56, "USN_JOURNAL_DATA_V0 layout");

/// MFT_ENUM_DATA_V0 for FSCTL_ENUM_USN_DATA.
struct MftEnumData {
    DWORDLONG startFileReferenceNumber;
    LONGLONG lowUsn;
    LONGLONG highUsn;
};
static_assert(sizeof(MftEnumData) == 24, "MFT_ENUM_DATA_V0 layout");

struct UsnLink {
    std::wstring name;
    std::uint64_t fileReference = 0;   // full 64-bit reference for OpenFileById
    std::uint64_t key = 0;             // sequence-free key for the tree
    std::uint64_t parentKey = 0;
    std::uint32_t attributes = 0;
    std::int64_t modifiedAtUnixNs = 0;
};

struct SizeInfo {
    ByteCount logical = 0;
    ByteCount allocated = 0;
    bool valid = false;
};

std::string toUtf8(const std::wstring& wide) {
    if (wide.empty()) {
        return {};
    }
    const int length = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                             nullptr, 0, nullptr, nullptr);
    if (length <= 0) {
        return {};
    }
    std::string utf8(static_cast<std::size_t>(length), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), length,
                          nullptr, nullptr);
    return utf8;
}

ScanError windowsError(DWORD error, const std::wstring& path) {
    return ScanError{"WIN32_" + std::to_string(error),
                     toUtf8(path) + " (Win32 error " + std::to_string(error) + ")"};
}

std::uint16_t readU16(const std::uint8_t* data) {
    std::uint16_t value = 0;
    std::memcpy(&value, data, sizeof(value));
    return value;
}

std::uint32_t readU32(const std::uint8_t* data) {
    std::uint32_t value = 0;
    std::memcpy(&value, data, sizeof(value));
    return value;
}

std::uint64_t readU64(const std::uint8_t* data) {
    std::uint64_t value = 0;
    std::memcpy(&value, data, sizeof(value));
    return value;
}

std::int64_t filetimeToUnixNs(std::int64_t filetime) {
    if (filetime <= 0) {
        return 0;
    }
    return (filetime - 116444736000000000LL) * 100LL;
}

std::wstring joinPath(const std::wstring& directory, const std::wstring& name) {
    if (directory.empty()) {
        return name;
    }
    std::wstring joined = directory;
    if (joined.back() != L'\\') {
        joined.push_back(L'\\');
    }
    joined += name;
    return joined;
}

std::wstring normalizeRoot(std::wstring path) {
    while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) {
        path.pop_back();
    }
    return path;
}

std::wstring absoluteRoot(const std::wstring& path) {
    DWORD needed = ::GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) {
        return normalizeRoot(path);
    }
    std::wstring buffer(needed, L'\0');
    const DWORD written = ::GetFullPathNameW(path.c_str(), needed, buffer.data(), nullptr);
    buffer.resize(written);
    return normalizeRoot(buffer);
}

bool isProcessElevated() {
    HANDLE token = nullptr;
    if (::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token) == 0) {
        return false;
    }
    TOKEN_ELEVATION elevation {};
    DWORD returned = 0;
    const bool elevated =
        ::GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &returned) != 0 &&
        elevation.TokenIsElevated != 0;
    ::CloseHandle(token);
    return elevated;
}

bool isNtfsVolume(const std::wstring& mountRoot) {
    std::wstring root = mountRoot;
    if (root.empty() || root.back() != L'\\') {
        root.push_back(L'\\');
    }
    wchar_t fileSystem[MAX_PATH + 1] = {};
    if (::GetVolumeInformationW(root.c_str(), nullptr, 0, nullptr, nullptr, nullptr, fileSystem,
                                MAX_PATH) == 0) {
        return false;
    }
    return ::_wcsicmp(fileSystem, L"NTFS") == 0;
}

std::wstring volumeDevicePath(const std::wstring& mountRoot) {
    if (mountRoot.size() >= 2 && mountRoot[1] == L':') {
        return L"\\\\.\\" + mountRoot.substr(0, 2);
    }
    std::wstring root = mountRoot;
    if (root.empty() || root.back() != L'\\') {
        root.push_back(L'\\');
    }
    wchar_t name[MAX_PATH + 1] = {};
    if (::GetVolumeNameForVolumeMountPointW(root.c_str(), name, MAX_PATH) == 0) {
        return {};
    }
    std::wstring device(name);
    if (!device.empty() && device.back() == L'\\') {
        device.pop_back();
    }
    return device;
}

bool isVolumeRoot(const std::wstring& root, std::wstring& mountRoot) {
    wchar_t buffer[MAX_PATH + 1] = {};
    if (::GetVolumePathNameW(root.c_str(), buffer, MAX_PATH) == 0) {
        return false;
    }
    mountRoot = normalizeRoot(buffer);
    return ::_wcsicmp(normalizeRoot(root).c_str(), mountRoot.c_str()) == 0;
}

class ProgressReporter {
public:
    void configure(const IDiskScanner::ProgressCallback& callback) { m_callback = callback; }

    void report(bool force, ScanPhase phase, const std::wstring& path, std::uint64_t entries,
                std::uint64_t bytes) {
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!force && m_last.time_since_epoch().count() != 0 &&
            now - m_last < kProgressInterval) {
            return;
        }
        m_last = now;
        if (!m_callback) {
            return;
        }
        ScanProgress event;
        event.phase = phase;
        event.currentPath = std::filesystem::path(path);
        event.entriesVisited = entries;
        event.bytesDiscovered = bytes;
        event.fraction = -1.0;
        m_callback(event);
    }

private:
    IDiskScanner::ProgressCallback m_callback;
    std::mutex m_mutex;
    std::chrono::steady_clock::time_point m_last{};
};

struct WalkEntry {
    std::wstring name;
    FileKind kind = FileKind::RegularFile;
    ByteCount size = 0;
    ByteCount allocated = 0;
    std::int64_t modifiedAtUnixNs = 0;
};

struct WalkResult {
    std::int64_t modifiedAtUnixNs = 0;
    std::vector<WalkEntry> entries;
};

struct WalkTask {
    std::wstring path;
    std::uint32_t depth = 0;
};

class WalkState {
public:
    void configure(const ScanOptions& options, std::atomic_bool& cancelled,
                   const std::wstring& rootPath) {
        (void)rootPath;
        m_options = &options;
        m_cancelled = &cancelled;
    }

    [[nodiscard]] bool isCancelled() const noexcept {
        return m_cancelled->load(std::memory_order_relaxed);
    }

    void enqueue(WalkTask task) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_done) {
                return;
            }
            m_queue.push_back(std::move(task));
            ++m_pending;
        }
        m_cv.notify_one();
    }

    bool pop(WalkTask& task) {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_cv.wait(lock, [this] { return m_done || !m_queue.empty(); });
        if (m_done) {
            return false;
        }
        task = std::move(m_queue.front());
        m_queue.pop_front();
        return true;
    }

    void taskFinished() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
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
        m_cv.notify_all();
    }

    void recordError(DWORD error) {
        if (error == ERROR_ACCESS_DENIED || error == ERROR_PRIVILEGE_NOT_HELD) {
            m_permissionDenied.fetch_add(1, std::memory_order_relaxed);
        } else {
            m_readErrors.fetch_add(1, std::memory_order_relaxed);
        }
    }

    [[nodiscard]] const ScanOptions& options() const { return *m_options; }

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
    std::unordered_map<std::wstring, WalkResult> m_results;

private:
    const ScanOptions* m_options = nullptr;
    std::atomic_bool* m_cancelled = nullptr;

    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::deque<WalkTask> m_queue;
    std::size_t m_pending = 0;
    bool m_done = false;
};

/// Windows 7 supports FindExInfoBasic + FIND_FIRST_EX_LARGE_FETCH; older NT,
/// Wine and some filter drivers reject the flags with ERROR_INVALID_PARAMETER.
HANDLE openFindHandle(const std::wstring& pattern, WIN32_FIND_DATAW& data) {
    HANDLE handle = ::FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data,
                                       FindExSearchNameMatch, nullptr,
                                       FIND_FIRST_EX_LARGE_FETCH);
    if (handle != INVALID_HANDLE_VALUE) {
        return handle;
    }
    if (::GetLastError() != ERROR_INVALID_PARAMETER) {
        return INVALID_HANDLE_VALUE;
    }
    handle = ::FindFirstFileExW(pattern.c_str(), FindExInfoStandard, &data,
                                FindExSearchNameMatch, nullptr, 0);
    if (handle != INVALID_HANDLE_VALUE) {
        return handle;
    }
    if (::GetLastError() != ERROR_INVALID_PARAMETER) {
        return INVALID_HANDLE_VALUE;
    }
    return ::FindFirstFileW(pattern.c_str(), &data);
}

void walkDirectory(const WalkTask& task, WalkState& shared, ProgressReporter& progress) {
    if (shared.isCancelled()) {
        return;
    }
    const std::wstring pattern = joinPath(task.path, L"*");
    WIN32_FIND_DATAW data {};
    HANDLE handle = openFindHandle(pattern, data);
    if (handle == INVALID_HANDLE_VALUE) {
        shared.recordError(::GetLastError());
        return;
    }
    shared.m_directories.fetch_add(1, std::memory_order_relaxed);

    const ScanOptions& options = shared.options();
    std::vector<WalkEntry> entries;

    do {
        if (shared.isCancelled()) {
            break;
        }
        if (data.cFileName[0] == L'\0') {
            continue;
        }
        if (data.cFileName[0] == L'.' &&
            (data.cFileName[1] == L'\0' ||
             (data.cFileName[1] == L'.' && data.cFileName[2] == L'\0'))) {
            continue;
        }

        WalkEntry entry;
        entry.name = data.cFileName;
        entry.modifiedAtUnixNs = filetimeToUnixNs(
            (static_cast<std::int64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
            data.ftLastWriteTime.dwLowDateTime);

        if ((data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            // Junctions/symlinks are omissions: descending could loop.
            shared.m_linksAndMounts.fetch_add(1, std::memory_order_relaxed);
            continue;
        }

        const std::wstring childPath = joinPath(task.path, entry.name);
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            if (options.maxDepth != 0 && task.depth + 1 > options.maxDepth) {
                shared.m_excluded.fetch_add(1, std::memory_order_relaxed);
                continue;
            }
            entry.kind = FileKind::Directory;
            shared.m_entries.fetch_add(1, std::memory_order_relaxed);
            entries.push_back(std::move(entry));
            continue;
        }

        entry.kind = FileKind::RegularFile;
        entry.size = (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        DWORD high = 0;
        ::SetLastError(ERROR_SUCCESS);
        const DWORD low = ::GetCompressedFileSizeW(childPath.c_str(), &high);
        if (low == INVALID_FILE_SIZE && ::GetLastError() != ERROR_SUCCESS) {
            entry.allocated = entry.size;
        } else {
            entry.allocated = (static_cast<std::uint64_t>(high) << 32) | low;
        }
        shared.m_logicalBytes.fetch_add(entry.size, std::memory_order_relaxed);
        shared.m_allocatedBytes.fetch_add(entry.allocated, std::memory_order_relaxed);
        shared.m_entries.fetch_add(1, std::memory_order_relaxed);
        entries.push_back(std::move(entry));
    } while (::FindNextFileW(handle, &data) != 0);

    if (::GetLastError() != ERROR_NO_MORE_FILES) {
        shared.m_readErrors.fetch_add(1, std::memory_order_relaxed);
    }
    ::FindClose(handle);

    std::vector<std::wstring> childDirectories;
    childDirectories.reserve(entries.size() / 4 + 1);
    for (const WalkEntry& entry : entries) {
        if (entry.kind == FileKind::Directory) {
            childDirectories.push_back(joinPath(task.path, entry.name));
        }
    }

    {
        std::lock_guard<std::mutex> lock(shared.m_resultsMutex);
        shared.m_results.emplace(task.path, WalkResult{0, std::move(entries)});
    }

    if (!shared.isCancelled()) {
        for (const std::wstring& child : childDirectories) {
            shared.enqueue(WalkTask{child, task.depth + 1});
        }
    }
    progress.report(false, ScanPhase::Enumerating, task.path,
                    shared.m_entries.load(std::memory_order_relaxed),
                    shared.m_allocatedBytes.load(std::memory_order_relaxed));
}

FileNode buildWalkNode(const std::wstring& path, const std::wstring& name,
                       const std::unordered_map<std::wstring, WalkResult>& results,
                       std::uint32_t depth) {
    FileNode node(toUtf8(name), FileKind::Directory);
    node.path = std::filesystem::path(path);
    if (depth > kMaxTreeDepth) {
        return node;
    }
    const auto it = results.find(path);
    if (it == results.end()) {
        return node;
    }
    for (const WalkEntry& entry : it->second.entries) {
        if (entry.kind == FileKind::Directory) {
            node.addChild(buildWalkNode(joinPath(path, entry.name), entry.name, results, depth + 1));
            continue;
        }
        FileNode child(toUtf8(entry.name), entry.kind);
        child.path = std::filesystem::path(joinPath(path, entry.name));
        child.size = entry.size;
        child.allocatedSize = entry.allocated;
        child.modifiedAtUnixNs = entry.modifiedAtUnixNs;
        node.addChild(std::move(child));
    }
    return node;
}

std::uint32_t resolveThreads(const ScanOptions& options) {
    if (options.workerThreads != 0) {
        return std::clamp(options.workerThreads, 1U, kMaxThreads);
    }
    const unsigned hardware = std::thread::hardware_concurrency();
    return std::clamp(hardware == 0 ? kDefaultThreads : hardware, 2U, kMaxThreads);
}

struct UsnScanData {
    std::vector<UsnLink> links;
    std::unordered_map<std::uint64_t, std::vector<std::size_t>> children;
    std::unordered_map<std::uint64_t, std::size_t> firstLink;
    // Compact 64-bit (parent, name) fingerprint; FSCTL_ENUM_USN_DATA normally
    // returns one record per link, but this keeps duplicates out without the
    // O(n^2) sibling scan a very large directory would trigger.
    std::unordered_set<std::uint64_t> seenLinks;
};

std::uint64_t hashName(const wchar_t* name, std::size_t length) {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    for (std::size_t i = 0; i < length; ++i) {
        hash ^= static_cast<std::uint64_t>(name[i]);
        hash *= 0x100000001b3ULL;
    }
    return hash;
}

bool parseUsnBuffer(const std::uint8_t* buffer, DWORD returned, UsnScanData& out,
                    DWORDLONG& nextStart) {
    if (returned < sizeof(DWORDLONG)) {
        return false;
    }
    nextStart = readU64(buffer);
    DWORD offset = sizeof(DWORDLONG);
    while (offset + 60 <= returned) {
        const DWORD recordLength = readU32(buffer + offset);
        if (recordLength < 60 || offset + recordLength > returned) {
            return false;
        }
        const WORD majorVersion = readU16(buffer + offset + 4);
        if (majorVersion == 2) {
            const std::uint64_t fileReference = readU64(buffer + offset + 8);
            const std::uint64_t parentReference = readU64(buffer + offset + 16);
            const std::int64_t timestamp = static_cast<std::int64_t>(readU64(buffer + offset + 32));
            const DWORD attributes = readU32(buffer + offset + 52);
            const WORD nameLength = readU16(buffer + offset + 56);
            const WORD nameOffset = readU16(buffer + offset + 58);

            if (nameLength > 0 && nameLength % 2 == 0 && nameOffset >= 60 &&
                static_cast<DWORD>(nameOffset) + nameLength <= recordLength) {
                UsnLink link;
                link.name.assign(reinterpret_cast<const wchar_t*>(buffer + offset + nameOffset),
                                 nameLength / 2);
                link.fileReference = fileReference;
                link.key = fileReference & kFileReferenceMask;
                link.parentKey = parentReference & kFileReferenceMask;
                link.attributes = attributes;
                link.modifiedAtUnixNs = filetimeToUnixNs(timestamp);

                if (!link.name.empty() && link.name != L"." && link.name != L".." &&
                    link.key != kRootFileReference) {
                    const std::uint64_t nameHash = hashName(link.name.data(), link.name.size());
                    std::uint64_t fingerprint = link.parentKey * 0x9e3779b97f4a7c15ULL;
                    fingerprint ^= nameHash;
                    fingerprint *= 0x100000001b3ULL;
                    if (out.seenLinks.insert(fingerprint).second) {
                        const std::size_t index = out.links.size();
                        const std::uint64_t key = link.key;
                        out.children[link.parentKey].push_back(index);
                        out.links.push_back(std::move(link));
                        out.firstLink.try_emplace(key, index);
                    }
                }
            }
        }
        offset += recordLength;
    }
    return true;
}

FileNode buildUsnNode(std::uint64_t key, const std::wstring& name, std::uint32_t depth,
                      const UsnScanData& data, const std::unordered_map<std::uint64_t, SizeInfo>& sizes,
                      std::unordered_set<std::uint64_t>& consumed,
                      std::unordered_set<std::uint64_t>& ancestry, ScanCoverage& coverage,
                      const ScanOptions& options) {
    FileNode node(toUtf8(name), FileKind::Directory);
    if (depth > kMaxTreeDepth || !ancestry.insert(key).second) {
        return node;
    }
    const auto linkIt = data.firstLink.find(key);
    if (linkIt != data.firstLink.end()) {
        node.modifiedAtUnixNs = data.links[linkIt->second].modifiedAtUnixNs;
    }

    const auto children = data.children.find(key);
    if (children != data.children.end()) {
        for (const std::size_t index : children->second) {
            const UsnLink& link = data.links[index];
            if ((link.attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
                // Junctions and symlinks are skipped, never descended into.
                ++coverage.linksAndMounts;
                continue;
            }
            const bool directory = (link.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (options.maxDepth != 0 && depth >= options.maxDepth) {
                ++coverage.excluded;
                continue;
            }
            if (directory) {
                node.addChild(buildUsnNode(link.key, link.name, depth + 1, data, sizes, consumed,
                                           ancestry, coverage, options));
                continue;
            }
            FileNode child(toUtf8(link.name), FileKind::RegularFile);
            const auto size = sizes.find(link.key);
            if (size != sizes.end() && size->second.valid) {
                child.size = size->second.logical;
                child.allocatedSize = size->second.allocated;
                if (!consumed.insert(link.key).second) {
                    // Extra hardlinks share the inode's bytes.
                    child.size = 0;
                    child.allocatedSize = 0;
                }
            }
            child.modifiedAtUnixNs = link.modifiedAtUnixNs;
            node.addChild(std::move(child));
        }
    }

    ancestry.erase(key);
    return node;
}

std::wstring pathForReference(std::uint64_t key, const std::wstring& mountRoot,
                              const UsnScanData& data) {
    std::vector<std::wstring> parts;
    std::uint64_t current = key;
    for (int guard = 0; guard < 512; ++guard) {
        if (current == kRootFileReference) {
            std::wstring path = mountRoot;
            for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
                path = joinPath(path, *it);
            }
            return path;
        }
        const auto link = data.firstLink.find(current);
        if (link == data.firstLink.end()) {
            return {};
        }
        parts.push_back(data.links[link->second].name);
        current = data.links[link->second].parentKey;
    }
    return {};
}

/// Fast path. Returns false (and leaves result untouched) whenever the volume,
/// privileges, journal or validation do not allow an MFT scan.
bool tryUsnScan(const ScanOptions& options, const IDiskScanner::ProgressCallback& callback,
                std::atomic_bool& cancelled, ScanResult& result) {
    const std::wstring root = absoluteRoot(options.root.wstring());
    std::wstring mountRoot;
    if (!isVolumeRoot(root, mountRoot) || !isNtfsVolume(mountRoot) || !isProcessElevated()) {
        return false;
    }
    const std::wstring devicePath = volumeDevicePath(mountRoot);
    if (devicePath.empty()) {
        return false;
    }

    HANDLE volume = ::CreateFileW(devicePath.c_str(), GENERIC_READ,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                  nullptr);
    if (volume == INVALID_HANDLE_VALUE) {
        return false;
    }
    struct VolumeCloser {
        HANDLE handle;
        ~VolumeCloser() { ::CloseHandle(handle); }
    } closer{volume};

    UsnJournalData journal {};
    DWORD returned = 0;
    if (::DeviceIoControl(volume, FSCTL_QUERY_USN_JOURNAL, nullptr, 0, &journal, sizeof(journal),
                          &returned, nullptr) == 0 ||
        journal.nextUsn <= 0) {
        return false;
    }

    ProgressReporter reporter;
    reporter.configure(callback);
    reporter.report(true, ScanPhase::Enumerating, mountRoot, 0, 0);

    UsnScanData data;
    std::vector<std::uint8_t> buffer(kUsnBufferBytes);
    DWORDLONG start = 0;
    std::uint64_t parsedEntries = 0;
    bool enumerationOk = true;

    for (;;) {
        if (cancelled.load(std::memory_order_relaxed)) {
            break;
        }
        MftEnumData input{start, 0, journal.nextUsn};
        DWORD bytesReturned = 0;
        if (::DeviceIoControl(volume, FSCTL_ENUM_USN_DATA, &input, sizeof(input), buffer.data(),
                              static_cast<DWORD>(buffer.size()), &bytesReturned, nullptr) == 0) {
            if (::GetLastError() == ERROR_HANDLE_EOF) {
                break;
            }
            enumerationOk = false;
            break;
        }
        if (bytesReturned <= sizeof(DWORDLONG)) {
            break;
        }
        DWORDLONG nextStart = 0;
        if (!parseUsnBuffer(buffer.data(), bytesReturned, data, nextStart)) {
            enumerationOk = false;
            break;
        }
        parsedEntries = data.links.size();
        reporter.report(false, ScanPhase::Enumerating, mountRoot, parsedEntries, 0);
        if (nextStart <= start) {
            break;
        }
        start = nextStart;
    }

    if (!enumerationOk || data.links.empty()) {
        return false;
    }
    const auto rootChildren = data.children.find(kRootFileReference);
    if (rootChildren == data.children.end() || rootChildren->second.empty()) {
        return false;
    }

    // One size query per unique inode; hardlinks share the result.
    std::vector<std::pair<std::uint64_t, std::uint64_t>> pending;
    std::unordered_set<std::uint64_t> queued;
    for (const UsnLink& link : data.links) {
        if ((link.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
            (link.attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            continue;
        }
        if (queued.insert(link.key).second) {
            pending.emplace_back(link.key, link.fileReference);
        }
    }

    std::vector<SizeInfo> sizeResults(pending.size());
    std::atomic<std::size_t> cursor{0};
    std::atomic<std::uint64_t> readErrors{0};
    std::atomic<std::uint64_t> allocatedBytes{0};
    std::atomic<std::uint64_t> completed{0};

    const std::uint32_t threadCount =
        std::clamp(std::thread::hardware_concurrency() == 0 ? kDefaultThreads
                                                            : std::thread::hardware_concurrency(),
                   1U, kMaxThreads);
    std::vector<std::thread> workers;
    workers.reserve(threadCount);
    for (std::uint32_t worker = 0; worker < threadCount; ++worker) {
        workers.emplace_back([&] {
            for (;;) {
                if (cancelled.load(std::memory_order_relaxed)) {
                    return;
                }
                const std::size_t index = cursor.fetch_add(1);
                if (index >= pending.size()) {
                    return;
                }
                FILE_ID_DESCRIPTOR descriptor {};
                descriptor.dwSize = sizeof(descriptor);
                descriptor.Type = FileIdType;
                descriptor.FileId.QuadPart = static_cast<LONGLONG>(pending[index].second);
                HANDLE file = ::OpenFileById(volume, &descriptor, FILE_READ_ATTRIBUTES,
                                             FILE_SHARE_READ | FILE_SHARE_WRITE |
                                                 FILE_SHARE_DELETE,
                                             nullptr,
                                             FILE_FLAG_BACKUP_SEMANTICS |
                                                 FILE_FLAG_OPEN_REPARSE_POINT);
                if (file == INVALID_HANDLE_VALUE) {
                    readErrors.fetch_add(1, std::memory_order_relaxed);
                    continue;
                }
                FILE_STANDARD_INFO info {};
                if (::GetFileInformationByHandleEx(file, FileStandardInfo, &info, sizeof(info)) !=
                    0) {
                    sizeResults[index].logical = static_cast<ByteCount>(info.EndOfFile.QuadPart);
                    sizeResults[index].allocated =
                        static_cast<ByteCount>(info.AllocationSize.QuadPart);
                    sizeResults[index].valid = true;
                    allocatedBytes.fetch_add(static_cast<std::uint64_t>(info.AllocationSize.QuadPart),
                                             std::memory_order_relaxed);
                } else {
                    readErrors.fetch_add(1, std::memory_order_relaxed);
                }
                ::CloseHandle(file);
                completed.fetch_add(1, std::memory_order_relaxed);
                reporter.report(false, ScanPhase::Aggregating, mountRoot, parsedEntries,
                                allocatedBytes.load());
            }
        });
    }
    for (std::thread& worker : workers) {
        worker.join();
    }

    std::unordered_map<std::uint64_t, SizeInfo> sizes;
    for (std::size_t i = 0; i < pending.size(); ++i) {
        if (sizeResults[i].valid) {
            sizes.emplace(pending[i].first, sizeResults[i]);
        }
    }

    // Validate the reconstructed paths against the real filesystem before
    // trusting the MFT graph; a mismatch means we fall back to the walker.
    int validated = 0;
    for (const UsnLink& link : data.links) {
        if (validated >= 8) {
            break;
        }
        if ((link.attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0) {
            continue;
        }
        const auto size = sizes.find(link.key);
        if (size == sizes.end() || !size->second.valid) {
            continue;
        }
        const std::wstring path = pathForReference(link.key, mountRoot, data);
        if (path.empty()) {
            return false;
        }
        WIN32_FILE_ATTRIBUTE_DATA info {};
        if (::GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) == 0) {
            return false;
        }
        const std::uint64_t actual =
            (static_cast<std::uint64_t>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
        if (actual != size->second.logical) {
            return false;
        }
        ++validated;
    }
    if (validated == 0) {
        return false;
    }

    ScanCoverage coverage;
    coverage.readErrors = readErrors.load();
    coverage.permissionDenied = 0;
    std::unordered_set<std::uint64_t> consumed;
    std::unordered_set<std::uint64_t> ancestry;
    result.tree = buildUsnNode(kRootFileReference, mountRoot, 0, data, sizes, consumed, ancestry,
                               coverage, options);
    result.tree.recomputeAggregates();
    result.root = options.root;
    result.coverage = coverage;
    result.entriesVisited = data.links.size();
    std::uint64_t directoryCount = 0;
    for (const UsnLink& link : data.links) {
        if ((link.attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            ++directoryCount;
        }
    }
    result.directoriesVisited = directoryCount;
    result.cancelled = cancelled.load(std::memory_order_relaxed);
    result.ok = !result.cancelled;
    reporter.report(true, result.cancelled ? ScanPhase::Cancelled : ScanPhase::Finished, mountRoot,
                    result.entriesVisited, result.tree.allocatedSize);
    return true;
}

ScanResult scanByWalking(const ScanOptions& options,
                         const IDiskScanner::ProgressCallback& callback,
                         std::atomic_bool& cancelled) {
    const auto started = std::chrono::steady_clock::now();
    ScanResult result;
    result.root = options.root;

    const std::wstring root = absoluteRoot(options.root.wstring());
    const DWORD attributes = ::GetFileAttributesW(root.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        result.ok = false;
        result.error = windowsError(::GetLastError(), options.root.wstring());
        result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started);
        return result;
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        result.ok = false;
        result.error = ScanError{"ENOTDIR", toUtf8(root) + " is not a directory"};
        result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started);
        return result;
    }

    WalkState shared;
    shared.configure(options, cancelled, root);
    ProgressReporter reporter;
    reporter.configure(callback);
    reporter.report(true, ScanPhase::Enumerating, root, 0, 0);
    shared.enqueue(WalkTask{root, 0});

    const std::uint32_t threadCount = resolveThreads(options);
    std::vector<std::thread> workers;
    workers.reserve(threadCount);
    for (std::uint32_t i = 0; i < threadCount; ++i) {
        workers.emplace_back([&shared, &reporter] {
            WalkTask task;
            while (shared.pop(task)) {
                walkDirectory(task, shared, reporter);
                shared.taskFinished();
            }
        });
    }
    for (std::thread& worker : workers) {
        worker.join();
    }

    std::wstring rootName = std::filesystem::path(root).filename().wstring();
    if (rootName.empty()) {
        rootName = root;
    }
    result.tree = buildWalkNode(root, rootName, shared.m_results, 0);
    result.tree.recomputeAggregates();

    result.coverage.permissionDenied = shared.m_permissionDenied.load();
    result.coverage.readErrors = shared.m_readErrors.load();
    result.coverage.excluded = shared.m_excluded.load();
    result.coverage.linksAndMounts = shared.m_linksAndMounts.load();
    result.entriesVisited = shared.m_entries.load();
    result.directoriesVisited = shared.m_directories.load();
    result.cancelled = cancelled.load(std::memory_order_relaxed);
    result.ok = !result.cancelled;
    result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    reporter.report(true, result.cancelled ? ScanPhase::Cancelled : ScanPhase::Finished, root,
                    result.entriesVisited, result.tree.allocatedSize);
    return result;
}

}  // namespace

std::string_view WindowsDiskScanner::backendName() const noexcept {
    return "win32/ntfs-usn+findfirstfileex";
}

ScanResult WindowsDiskScanner::scan(const ScanOptions& options, const ProgressCallback& progress,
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

    if (options.root.empty()) {
        result.ok = false;
        result.error = ScanError{"EINVAL", "Scan root is empty"};
        result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started);
        return result;
    }

    if (!tryUsnScan(options, progress, m_cancelled, result)) {
        result = scanByWalking(options, progress, m_cancelled);
    }
    if (result.elapsed.count() == 0) {
        result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started);
    }
    return result;
}

void WindowsDiskScanner::requestCancel() {
    if (m_scanning.load(std::memory_order_relaxed)) {
        m_cancelled.store(true, std::memory_order_relaxed);
    } else {
        m_cancelPending.store(true, std::memory_order_relaxed);
    }
}

bool WindowsDiskScanner::isScanning() const noexcept {
    return m_scanning.load(std::memory_order_relaxed);
}

}  // namespace rivadisk::windows
