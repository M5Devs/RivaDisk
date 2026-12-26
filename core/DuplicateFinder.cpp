// RivaDisk - GPLv3 - see LICENSE

#include "core/DuplicateFinder.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#if defined(_WIN32)
#include <fstream>
#else
#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>
#endif
#include <iomanip>
#include <map>
#include <sstream>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <vector>

#define XXH_INLINE_ALL
#include "xxHash/xxhash.h"

namespace rivadisk {
namespace {

constexpr std::size_t kPartialBytes = 4096;
constexpr std::size_t kReadChunk = 1U << 20;

struct FileRecord {
    std::filesystem::path path;
    ByteCount bytes = 0;
    std::int64_t modifiedNs = 0;
};

std::int64_t modifiedNs(const std::filesystem::path& path) {
    std::error_code error;
    const auto stamp = std::filesystem::last_write_time(path, error);
    if (error) return 0;
    return std::chrono::duration_cast<std::chrono::nanoseconds>(stamp.time_since_epoch()).count();
}

bool lexicalWithin(const std::filesystem::path& root, const std::filesystem::path& path) {
    const auto relative = path.lexically_relative(root);
    return !relative.empty() && *relative.begin() != "..";
}

#if !defined(_WIN32)
int openForRead(const std::filesystem::path& path) {
    int flags = O_RDONLY;
#if defined(O_CLOEXEC)
    flags |= O_CLOEXEC;
#endif
#if defined(O_LARGEFILE)
    flags |= O_LARGEFILE;
#endif
    return ::open(path.c_str(), flags);
}

bool preadAll(int fd, char* data, std::size_t count, std::uint64_t offset,
              std::size_t& got) {
    got = 0;
    while (got < count) {
        const ssize_t result =
            ::pread(fd, data + got, count - got, static_cast<off_t>(offset + got));
        if (result < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (result == 0) break;
        got += static_cast<std::size_t>(result);
    }
    return true;
}
#endif

bool readRange(const std::filesystem::path& path, std::uint64_t offset, std::size_t count,
               std::vector<char>& buffer) {
#if defined(_WIN32)
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return false;
    stream.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!stream) return false;
    buffer.resize(count);
    stream.read(buffer.data(), static_cast<std::streamsize>(count));
    buffer.resize(static_cast<std::size_t>(stream.gcount()));
    return true;
#else
    const int fd = openForRead(path);
    if (fd < 0) return false;
    buffer.resize(count);
    std::size_t got = 0;
    const bool ok = preadAll(fd, buffer.data(), count, offset, got);
    ::close(fd);
    buffer.resize(got);
    return ok;
#endif
}

bool partialHash(const FileRecord& record, std::uint64_t& hash) {
    std::vector<char> data;
    if (record.bytes <= kPartialBytes * 2) {
        if (!readRange(record.path, 0, static_cast<std::size_t>(record.bytes), data)) return false;
    } else {
        std::vector<char> first;
        std::vector<char> last;
        if (!readRange(record.path, 0, kPartialBytes, first)) return false;
        if (!readRange(record.path, record.bytes - kPartialBytes, kPartialBytes, last)) return false;
        data.reserve(first.size() + last.size());
        data.insert(data.end(), first.begin(), first.end());
        data.insert(data.end(), last.begin(), last.end());
    }
    hash = XXH64(data.data(), data.size(), 0x9E3779B185EBCA87ULL);
    return true;
}

bool fullHash(const FileRecord& record, std::uint64_t& hash) {
    XXH64_state_t* state = XXH64_createState();
    if (state == nullptr) return false;
    XXH64_reset(state, 0);
    std::vector<char> buffer(kReadChunk);
    std::uint64_t remaining = record.bytes;
#if defined(_WIN32)
    std::ifstream stream(record.path, std::ios::binary);
    if (!stream) {
        XXH64_freeState(state);
        return false;
    }
    while (remaining > 0) {
        const std::size_t wanted =
            static_cast<std::size_t>(std::min<std::uint64_t>(remaining, buffer.size()));
        stream.read(buffer.data(), static_cast<std::streamsize>(wanted));
        const auto got = static_cast<std::size_t>(stream.gcount());
        if (got != wanted) {
            XXH64_freeState(state);
            return false;
        }
        XXH64_update(state, buffer.data(), got);
        remaining -= got;
    }
#else
    const int fd = openForRead(record.path);
    if (fd < 0) {
        XXH64_freeState(state);
        return false;
    }
    std::uint64_t offset = 0;
    while (remaining > 0) {
        const std::size_t wanted =
            static_cast<std::size_t>(std::min<std::uint64_t>(remaining, buffer.size()));
        std::size_t got = 0;
        if (!preadAll(fd, buffer.data(), wanted, offset, got) || got != wanted) {
            ::close(fd);
            XXH64_freeState(state);
            return false;
        }
        XXH64_update(state, buffer.data(), got);
        remaining -= got;
        offset += got;
    }
    ::close(fd);
#endif
    hash = XXH64_digest(state);
    XXH64_freeState(state);
    return true;
}

bool filesEqual(const std::filesystem::path& left, const std::filesystem::path& right) {
#if defined(_WIN32)
    std::ifstream a(left, std::ios::binary);
    std::ifstream b(right, std::ios::binary);
    if (!a || !b) return false;
    std::array<char, 64 * 1024> leftBuffer{};
    std::array<char, 64 * 1024> rightBuffer{};
    while (a && b) {
        a.read(leftBuffer.data(), leftBuffer.size());
        b.read(rightBuffer.data(), rightBuffer.size());
        const auto leftRead = a.gcount();
        const auto rightRead = b.gcount();
        if (leftRead != rightRead) return false;
        if (!std::equal(leftBuffer.begin(), leftBuffer.begin() + leftRead, rightBuffer.begin())) {
            return false;
        }
    }
    return a.eof() && b.eof();
#else
    const int leftFd = openForRead(left);
    const int rightFd = openForRead(right);
    if (leftFd < 0 || rightFd < 0) {
        if (leftFd >= 0) ::close(leftFd);
        if (rightFd >= 0) ::close(rightFd);
        return false;
    }
    std::array<char, 64 * 1024> leftBuffer{};
    std::array<char, 64 * 1024> rightBuffer{};
    std::uint64_t offset = 0;
    bool equal = true;
    for (;;) {
        std::size_t leftRead = 0;
        std::size_t rightRead = 0;
        if (!preadAll(leftFd, leftBuffer.data(), leftBuffer.size(), offset, leftRead) ||
            !preadAll(rightFd, rightBuffer.data(), rightBuffer.size(), offset, rightRead)) {
            equal = false;
            break;
        }
        if (leftRead != rightRead) {
            equal = false;
            break;
        }
        if (leftRead == 0) break;
        if (!std::equal(leftBuffer.begin(), leftBuffer.begin() + leftRead, rightBuffer.begin())) {
            equal = false;
            break;
        }
        offset += leftRead;
    }
    ::close(leftFd);
    ::close(rightFd);
    return equal;
#endif
}

void reportProgress(const IDuplicateFinder::ProgressCallback& callback, ScanPhase phase,
                    const std::filesystem::path& path, std::uint64_t entries, ByteCount bytes) {
    if (!callback) return;
    ScanProgress event;
    event.phase = phase;
    event.currentPath = path;
    event.entriesVisited = entries;
    event.bytesDiscovered = bytes;
    callback(event);
}

}  // namespace

std::string_view DuplicateFinder::backendName() const noexcept {
    return "core/duplicates-3stage";
}

void DuplicateFinder::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

void applySmartSelection(DuplicateGroup& group, DuplicateKeepStrategy strategy) {
    if (group.entries.empty()) return;
    std::size_t keep = 0;
    for (std::size_t i = 1; i < group.entries.size(); ++i) {
        const auto& candidate = group.entries[i];
        const auto& current = group.entries[keep];
        bool better = false;
        switch (strategy) {
            case DuplicateKeepStrategy::Newest:
                better = candidate.modifiedAtUnixNs > current.modifiedAtUnixNs;
                break;
            case DuplicateKeepStrategy::Oldest:
                better = candidate.modifiedAtUnixNs < current.modifiedAtUnixNs;
                break;
            case DuplicateKeepStrategy::ShortestPath:
                better = candidate.path.string().size() < current.path.string().size();
                break;
        }
        if (!better && candidate.modifiedAtUnixNs == current.modifiedAtUnixNs &&
            candidate.path.string().size() == current.path.string().size()) {
            better = candidate.path.string() < current.path.string();
        }
        if (better) keep = i;
    }
    for (std::size_t i = 0; i < group.entries.size(); ++i) {
        group.entries[i].keepRecommended = i == keep;
    }
}

bool hasRemainingCopy(const DuplicateGroup& group,
                      const std::vector<std::filesystem::path>& selected) {
    for (const auto& entry : group.entries) {
        if (std::find(selected.begin(), selected.end(), entry.path) == selected.end()) return true;
    }
    return false;
}

std::string duplicateFingerprintHex(std::uint64_t hash) {
    std::ostringstream out;
    out << std::hex << std::setw(16) << std::setfill('0') << hash;
    return out.str();
}

DuplicateScanResult DuplicateFinder::scan(const DuplicateScanOptions& options,
                                          const ProgressCallback& progressCallback) {
    m_cancelled.store(false, std::memory_order_relaxed);
    DuplicateScanResult result;

    std::vector<std::filesystem::path> excludes;
    for (const auto& location : options.locations) {
        if (location.mode == ScanLocationMode::Exclude) excludes.push_back(location.path);
    }

    std::unordered_map<ByteCount, std::vector<FileRecord>> bySize;
    std::uint64_t visited = 0;
    for (const auto& location : options.locations) {
        if (location.mode != ScanLocationMode::Include) continue;
        std::error_code error;
        const auto rootStatus = std::filesystem::symlink_status(location.path, error);
        if (error || std::filesystem::is_symlink(rootStatus)) {
            result.problems.push_back("cannot scan " + location.path.string() + ": " +
                                      (error ? error.message() : "symlink"));
            continue;
        }
        std::vector<std::filesystem::path> stack;
        if (std::filesystem::is_directory(rootStatus)) {
            stack.push_back(location.path);
        } else if (std::filesystem::is_regular_file(rootStatus)) {
            const auto size = std::filesystem::file_size(location.path, error);
            if (!error && size >= options.minimumFileSize && size > 0) {
                bySize[size].push_back(FileRecord{location.path, size, modifiedNs(location.path)});
                ++result.scannedFiles;
            }
            continue;
        }
        while (!stack.empty() && !m_cancelled.load(std::memory_order_relaxed)) {
            const auto directory = std::move(stack.back());
            stack.pop_back();
            std::error_code iterateError;
            for (std::filesystem::directory_iterator iterator(
                     directory, std::filesystem::directory_options::skip_permission_denied,
                     iterateError),
                 end;
                 iterator != end; iterator.increment(iterateError)) {
                if (iterateError) {
                    result.problems.push_back("cannot read " + directory.string() + ": " +
                                              iterateError.message());
                    break;
                }
                if (m_cancelled.load(std::memory_order_relaxed)) break;
                std::error_code statusError;
                const auto status = iterator->symlink_status(statusError);
                if (statusError || std::filesystem::is_symlink(status)) continue;
                const auto path = iterator->path();
                if (std::any_of(excludes.begin(), excludes.end(), [&](const auto& excluded) {
                        return path == excluded || lexicalWithin(excluded, path);
                    })) {
                    continue;
                }
                if (std::filesystem::is_directory(status)) {
                    stack.push_back(path);
                    continue;
                }
                if (!std::filesystem::is_regular_file(status)) continue;
                std::error_code sizeError;
                const auto size = std::filesystem::file_size(path, sizeError);
                if (sizeError || size == 0 || size < options.minimumFileSize) continue;
                bySize[size].push_back(FileRecord{path, size, modifiedNs(path)});
                ++result.scannedFiles;
                ++visited;
                if ((visited & 0x3ff) == 0) {
                    reportProgress(progressCallback, ScanPhase::Enumerating, path, visited, 0);
                }
            }
        }
    }

    if (m_cancelled.load(std::memory_order_relaxed)) {
        result.cancelled = true;
        reportProgress(progressCallback, ScanPhase::Cancelled, {}, visited, 0);
        return result;
    }

    reportProgress(progressCallback, ScanPhase::Hashing, {}, visited, 0);
    std::size_t groupIndex = 0;
    for (auto& [size, records] : bySize) {
        if (records.size() < 2) continue;
        if (m_cancelled.load(std::memory_order_relaxed)) break;

        std::map<std::uint64_t, std::vector<FileRecord>> partialBuckets;
        for (const auto& record : records) {
            if (options.matchMode == DuplicateMatchMode::SameNameAndSize) {
                partialBuckets[0].push_back(record);
                continue;
            }
            std::uint64_t hash = 0;
            if (partialHash(record, hash)) partialBuckets[hash].push_back(record);
        }

        for (auto& [partial, partialRecords] : partialBuckets) {
            (void)partial;
            if (partialRecords.size() < 2) continue;
            std::map<std::uint64_t, std::vector<FileRecord>> fullBuckets;
            if (options.matchMode == DuplicateMatchMode::SameNameAndSize) {
                for (const auto& record : partialRecords) {
                    if (record.path.filename() == partialRecords.front().path.filename()) {
                        fullBuckets[0].push_back(record);
                    }
                }
            } else {
                for (const auto& record : partialRecords) {
                    std::uint64_t hash = 0;
                    if (fullHash(record, hash)) fullBuckets[hash].push_back(record);
                }
            }

            for (auto& [fingerprint, fullRecords] : fullBuckets) {
                if (fullRecords.size() < 2) continue;
                std::vector<FileRecord> verified;
                for (const auto& candidate : fullRecords) {
                    bool matched = false;
                    for (const auto& existing : verified) {
                        if (options.matchMode == DuplicateMatchMode::SameNameAndSize ||
                            filesEqual(existing.path, candidate.path)) {
                            matched = true;
                            break;
                        }
                    }
                    if (matched || verified.empty()) verified.push_back(candidate);
                }
                if (verified.size() < 2) continue;

                DuplicateGroup group;
                group.id = "duplicate-" + std::to_string(++groupIndex);
                group.matchMode = options.matchMode;
                group.fingerprint = options.matchMode == DuplicateMatchMode::SameContent
                                        ? duplicateFingerprintHex(fingerprint)
                                        : std::string{};
                group.bytesPerFile = size;
                group.fileCount = verified.size();
                group.reclaimableBytes = size * (verified.size() - 1);
                for (const auto& record : verified) {
                    DuplicateFileEntry entry;
                    entry.name = record.path.filename().string();
                    entry.path = record.path;
                    entry.bytes = record.bytes;
                    entry.allocatedBytes = record.bytes;
                    entry.modifiedAtUnixNs = record.modifiedNs;
                    group.entries.push_back(std::move(entry));
                }
                applySmartSelection(group, DuplicateKeepStrategy::Oldest);
                result.duplicateFiles += group.fileCount;
                result.duplicateBytes += group.bytesPerFile * group.fileCount;
                result.reclaimableBytes += group.reclaimableBytes;
                result.groups.push_back(std::move(group));
            }
        }
        if (m_cancelled.load(std::memory_order_relaxed)) break;
    }

    std::sort(result.groups.begin(), result.groups.end(), [](const auto& left, const auto& right) {
        return left.reclaimableBytes > right.reclaimableBytes;
    });
    result.ok = true;
    result.cancelled = m_cancelled.load(std::memory_order_relaxed);
    reportProgress(progressCallback,
                   result.cancelled ? ScanPhase::Cancelled : ScanPhase::Finished, {}, visited,
                   result.reclaimableBytes);
    return result;
}

}  // namespace rivadisk
