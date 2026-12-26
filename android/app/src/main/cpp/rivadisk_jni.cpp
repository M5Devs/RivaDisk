// RivaDisk - GPLv3 - see LICENSE
//
// JNI bridge for the Android front end. All scanning, tree construction,
// treemap geometry, large-file selection and duplicate discovery stay in the
// shared Qt-free C++ core and platform/unix/linux backend. This file only
// converts values and owns short-lived scan handles used by the UI.

#include <jni.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <sys/statvfs.h>

#ifdef __ANDROID__
#include <android/log.h>
#define RIVADISK_LOG_I(...) __android_log_print(ANDROID_LOG_INFO, "RivaDiskJNI", __VA_ARGS__)
#define RIVADISK_LOG_E(...) __android_log_print(ANDROID_LOG_ERROR, "RivaDiskJNI", __VA_ARGS__)
#else
#define RIVADISK_LOG_I(...) ((void)0)
#define RIVADISK_LOG_E(...) ((void)0)
#endif

#include "core/DuplicateFinder.hpp"
#include "core/FileCategories.hpp"
#include "core/LargeFiles.hpp"
#include "core/SystemTypes.hpp"
#include "core/TreemapLayout.hpp"
#include "core/Types.hpp"
#include "platform/unix/linux/LinuxDiskScanner.hpp"
#include "platform/unix/linux/LinuxDuplicateFinder.hpp"
#include "platform/unix/linux/LinuxSystemUtils.hpp"

namespace {

constexpr const char* kVolumeClass = "dev/M5Devs/rivadisk/NativeVolume";
constexpr const char* kSummaryClass = "dev/M5Devs/rivadisk/NativeScanSummary";
constexpr const char* kTileClass = "dev/M5Devs/rivadisk/NativeTreemapTile";
constexpr const char* kLargeFileClass = "dev/M5Devs/rivadisk/NativeLargeFile";
constexpr const char* kDuplicateFileClass = "dev/M5Devs/rivadisk/NativeDuplicateFile";
constexpr const char* kDuplicateGroupClass = "dev/M5Devs/rivadisk/NativeDuplicateGroup";
constexpr const char* kCleanupTargetClass = "dev/M5Devs/rivadisk/NativeCleanupTarget";

std::atomic<jlong> g_nextHandle{1};
std::mutex g_sessionsMutex;
std::unordered_map<jlong, std::shared_ptr<struct ScanSession>> g_sessions;

std::mutex g_activeMutex;
rivadisk::linux::LinuxDiskScanner* g_activeScanner = nullptr;
rivadisk::linux::LinuxDuplicateFinder* g_activeFinder = nullptr;
JavaVM* g_vm = nullptr;

struct ScanSession {
    rivadisk::ScanResult result;
    std::string root;
    std::string backend;
    std::string errorCode;
    std::string errorMessage;
};

struct ActiveScannerGuard {
    explicit ActiveScannerGuard(rivadisk::linux::LinuxDiskScanner* scanner) {
        std::lock_guard<std::mutex> lock(g_activeMutex);
        g_activeScanner = scanner;
        g_activeFinder = nullptr;
    }
    ~ActiveScannerGuard() {
        std::lock_guard<std::mutex> lock(g_activeMutex);
        if (g_activeScanner != nullptr) g_activeScanner = nullptr;
    }
    ActiveScannerGuard(const ActiveScannerGuard&) = delete;
    ActiveScannerGuard& operator=(const ActiveScannerGuard&) = delete;
};

struct ActiveFinderGuard {
    explicit ActiveFinderGuard(rivadisk::linux::LinuxDuplicateFinder* finder) {
        std::lock_guard<std::mutex> lock(g_activeMutex);
        g_activeFinder = finder;
        g_activeScanner = nullptr;
    }
    ~ActiveFinderGuard() {
        std::lock_guard<std::mutex> lock(g_activeMutex);
        if (g_activeFinder != nullptr) g_activeFinder = nullptr;
    }
    ActiveFinderGuard(const ActiveFinderGuard&) = delete;
    ActiveFinderGuard& operator=(const ActiveFinderGuard&) = delete;
};

void throwJava(JNIEnv* env, const char* message) {
    if (env == nullptr || env->ExceptionCheck()) return;
    jclass exception = env->FindClass("java/lang/IllegalStateException");
    if (exception != nullptr) {
        env->ThrowNew(exception, message);
        env->DeleteLocalRef(exception);
    }
}

std::string fromJString(JNIEnv* env, jstring value) {
    if (env == nullptr || value == nullptr) return {};
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (chars == nullptr) return {};
    std::string result(chars);
    env->ReleaseStringUTFChars(value, chars);
    return result;
}

std::u16string utf8ToUtf16(std::string_view text) {
    std::u16string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        const unsigned char first = static_cast<unsigned char>(text[i]);
        std::uint32_t codePoint = 0xFFFD;
        std::size_t consumed = 1;
        if (first < 0x80) {
            codePoint = first;
        } else if ((first & 0xE0) == 0xC0 && i + 1 < text.size()) {
            const unsigned char second = static_cast<unsigned char>(text[i + 1]);
            if ((second & 0xC0) == 0x80) {
                codePoint = ((first & 0x1F) << 6) | (second & 0x3F);
                consumed = 2;
                if (codePoint < 0x80) codePoint = 0xFFFD;
            }
        } else if ((first & 0xF0) == 0xE0 && i + 2 < text.size()) {
            const unsigned char second = static_cast<unsigned char>(text[i + 1]);
            const unsigned char third = static_cast<unsigned char>(text[i + 2]);
            if ((second & 0xC0) == 0x80 && (third & 0xC0) == 0x80) {
                codePoint = ((first & 0x0F) << 12) | ((second & 0x3F) << 6) | (third & 0x3F);
                consumed = 3;
                if (codePoint < 0x800 || (codePoint >= 0xD800 && codePoint <= 0xDFFF)) {
                    codePoint = 0xFFFD;
                }
            }
        } else if ((first & 0xF8) == 0xF0 && i + 3 < text.size()) {
            const unsigned char second = static_cast<unsigned char>(text[i + 1]);
            const unsigned char third = static_cast<unsigned char>(text[i + 2]);
            const unsigned char fourth = static_cast<unsigned char>(text[i + 3]);
            if ((second & 0xC0) == 0x80 && (third & 0xC0) == 0x80 &&
                (fourth & 0xC0) == 0x80) {
                codePoint = ((first & 0x07) << 18) | ((second & 0x3F) << 12) |
                            ((third & 0x3F) << 6) | (fourth & 0x3F);
                consumed = 4;
                if (codePoint < 0x10000 || codePoint > 0x10FFFF) codePoint = 0xFFFD;
            }
        }

        if (codePoint <= 0xFFFF) {
            out.push_back(static_cast<char16_t>(codePoint));
        } else {
            codePoint -= 0x10000;
            out.push_back(static_cast<char16_t>(0xD800 + (codePoint >> 10)));
            out.push_back(static_cast<char16_t>(0xDC00 + (codePoint & 0x3FF)));
        }
        i += consumed;
    }
    return out;
}

jstring toJString(JNIEnv* env, std::string_view text) {
    if (env == nullptr) return nullptr;
    const std::u16string utf16 = utf8ToUtf16(text);
    return env->NewString(reinterpret_cast<const jchar*>(utf16.data()),
                          static_cast<jsize>(utf16.size()));
}

jlong toJLong(std::uint64_t value) {
    return value > static_cast<std::uint64_t>(LLONG_MAX) ? LLONG_MAX
                                                          : static_cast<jlong>(value);
}

std::string pathText(const std::filesystem::path& path) {
    return path.string();
}

std::string fileName(const std::filesystem::path& path) {
    const std::string name = path.filename().string();
    return name.empty() ? path.string() : name;
}

jint attachCurrentThread(JavaVM* vm, JNIEnv** env) {
#if defined(__ANDROID__)
    return vm->AttachCurrentThread(env, nullptr);
#else
    return vm->AttachCurrentThread(reinterpret_cast<void**>(env), nullptr);
#endif
}

class ProgressCallback {
public:
    ProgressCallback(JNIEnv* env, jobject callback, const char* methodName, const char* signature)
        : vm_(g_vm), callback_(nullptr), method_(nullptr) {
        if (env == nullptr || callback == nullptr || vm_ == nullptr) return;
        callback_ = env->NewGlobalRef(callback);
        if (callback_ == nullptr) return;
        jclass klass = env->GetObjectClass(callback);
        if (klass == nullptr) return;
        method_ = env->GetMethodID(klass, methodName, signature);
        env->DeleteLocalRef(klass);
    }

    ~ProgressCallback() {
        if (callback_ == nullptr || vm_ == nullptr) return;
        JNIEnv* env = nullptr;
        bool attached = false;
        if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
            if (attachCurrentThread(vm_, &env) != JNI_OK) return;
            attached = true;
        }
        env->DeleteGlobalRef(callback_);
        if (attached) vm_->DetachCurrentThread();
    }

    ProgressCallback(const ProgressCallback&) = delete;
    ProgressCallback& operator=(const ProgressCallback&) = delete;

    void call(std::uint64_t entries, std::uint64_t bytes, const std::string& currentPath,
              float fraction) const {
        if (callback_ == nullptr || method_ == nullptr || vm_ == nullptr) return;
        JNIEnv* env = nullptr;
        bool attached = false;
        if (vm_->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
            if (attachCurrentThread(vm_, &env) != JNI_OK) return;
            attached = true;
        }
        jstring path = toJString(env, currentPath);
        env->CallVoidMethod(callback_, method_, toJLong(entries), toJLong(bytes), path,
                            static_cast<jfloat>(fraction));
        if (path != nullptr) env->DeleteLocalRef(path);
        // A Java UI callback must not tear down or abort native work.
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (attached) vm_->DetachCurrentThread();
    }

private:
    JavaVM* vm_;
    jobject callback_;
    jmethodID method_;
};

struct CleanupStats {
    std::uint64_t files = 0;
    std::uint64_t bytes = 0;
};

void collectCleanupStats(const std::filesystem::path& path, CleanupStats& stats, int depth) {
    if (depth > 64) return;
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error || !std::filesystem::exists(status) || std::filesystem::is_symlink(status)) return;
    if (std::filesystem::is_regular_file(status)) {
        const auto size = std::filesystem::file_size(path, error);
        if (!error) stats.bytes += static_cast<std::uint64_t>(size);
        ++stats.files;
        return;
    }
    if (!std::filesystem::is_directory(status)) return;
    std::filesystem::directory_iterator iterator(
        path, std::filesystem::directory_options::skip_permission_denied, error);
    if (error) return;
    for (const auto& entry : iterator) {
        collectCleanupStats(entry.path(), stats, depth + 1);
    }
}

jobject makeCleanupTarget(JNIEnv* env, jclass klass, const std::filesystem::path& path,
                          const CleanupStats& stats) {
    const std::string full = path.string();
    std::string label = path.filename().string();
    if (label == "cache" && path.has_parent_path()) {
        label = path.parent_path().filename().string() + "/cache";
    }
    if (label.empty()) label = full;
    const jstring jpath = toJString(env, full);
    const jstring jlabel = toJString(env, label);
    const jstring jcategory = toJString(env, "App cache and temporary files");
    const jobject result = env->NewObject(
        klass,
        env->GetMethodID(klass, "<init>",
                         "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;JJZ)V"),
        jpath, jlabel, jcategory, static_cast<jlong>(stats.bytes),
        static_cast<jlong>(stats.files), static_cast<jboolean>(JNI_TRUE));
    if (jpath != nullptr) env->DeleteLocalRef(jpath);
    if (jlabel != nullptr) env->DeleteLocalRef(jlabel);
    if (jcategory != nullptr) env->DeleteLocalRef(jcategory);
    return result;
}

jobject makeVolume(JNIEnv* env, jclass klass, const rivadisk::VolumeInfo& volume) {
    jmethodID ctor = env->GetMethodID(
            klass, "<init>",
            "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;"
            "Ljava/lang/String;JJJZZ)V");
    if (ctor == nullptr) return nullptr;
    jstring id = toJString(env, volume.id);
    jstring label = toJString(env, volume.label);
    jstring mount = toJString(env, pathText(volume.mountPoint));
    jstring fs = toJString(env, volume.fileSystem);
    jstring device = toJString(env, volume.device);
    jobject object = env->NewObject(klass, ctor, id, label, mount, fs, device,
                                    toJLong(volume.totalBytes), toJLong(volume.freeBytes),
                                    toJLong(volume.availableBytes),
                                    volume.removable ? JNI_TRUE : JNI_FALSE,
                                    volume.isRootVolume ? JNI_TRUE : JNI_FALSE);
    if (id != nullptr) env->DeleteLocalRef(id);
    if (label != nullptr) env->DeleteLocalRef(label);
    if (mount != nullptr) env->DeleteLocalRef(mount);
    if (fs != nullptr) env->DeleteLocalRef(fs);
    if (device != nullptr) env->DeleteLocalRef(device);
    return object;
}

jobject makeSummary(JNIEnv* env, jclass klass, jlong handle, const ScanSession& session) {
    jmethodID ctor = env->GetMethodID(
            klass, "<init>",
            "(JZZZLjava/lang/String;JJJJJJJJJJLjava/lang/String;Ljava/lang/String;"
            "Ljava/lang/String;)V");
    if (ctor == nullptr) return nullptr;
    const rivadisk::ScanResult& result = session.result;
    jstring root = toJString(env, session.root.empty() ? pathText(result.root) : session.root);
    jstring errorCode = toJString(env, session.errorCode);
    jstring errorMessage = toJString(env, session.errorMessage);
    jstring backend = toJString(env, session.backend);
    jobject object = env->NewObject(
            klass, ctor, handle, result.ok ? JNI_TRUE : JNI_FALSE,
            result.cancelled ? JNI_TRUE : JNI_FALSE, result.truncated ? JNI_TRUE : JNI_FALSE,
            root, toJLong(result.tree.size), toJLong(result.tree.allocatedSize),
            toJLong(result.entriesVisited), toJLong(result.directoriesVisited),
            static_cast<jlong>(result.elapsed.count()),
            toJLong(result.coverage.permissionDenied), toJLong(result.coverage.readErrors),
            toJLong(result.coverage.excluded), toJLong(result.coverage.linksAndMounts),
            toJLong(result.coverage.other), errorCode, errorMessage, backend);
    if (root != nullptr) env->DeleteLocalRef(root);
    if (errorCode != nullptr) env->DeleteLocalRef(errorCode);
    if (errorMessage != nullptr) env->DeleteLocalRef(errorMessage);
    if (backend != nullptr) env->DeleteLocalRef(backend);
    return object;
}

jobject makeTile(JNIEnv* env, jclass klass, const rivadisk::FileNode& node,
                 const rivadisk::TreemapRect& rect) {
    jmethodID ctor = env->GetMethodID(
            klass, "<init>",
            "(Ljava/lang/String;Ljava/lang/String;ZJJJDDDD)V");
    if (ctor == nullptr) return nullptr;
    jstring path = toJString(env, pathText(node.path));
    jstring name = toJString(env, node.name.empty() ? fileName(node.path) : node.name);
    jobject object = env->NewObject(
            klass, ctor, path, name, node.isDirectory() ? JNI_TRUE : JNI_FALSE,
            toJLong(node.size), toJLong(node.allocatedSize), toJLong(node.fileCount),
            static_cast<jdouble>(rect.x), static_cast<jdouble>(rect.y),
            static_cast<jdouble>(rect.width), static_cast<jdouble>(rect.height));
    if (path != nullptr) env->DeleteLocalRef(path);
    if (name != nullptr) env->DeleteLocalRef(name);
    return object;
}

jobject makeLargeFile(JNIEnv* env, jclass klass, const rivadisk::LargeFileEntry& entry) {
    jmethodID ctor = env->GetMethodID(
            klass, "<init>", "(Ljava/lang/String;Ljava/lang/String;JJJLjava/lang/String;)V");
    if (ctor == nullptr) return nullptr;
    jstring path = toJString(env, pathText(entry.path));
    jstring name = toJString(env, entry.name.empty() ? fileName(entry.path) : entry.name);
    jstring category = toJString(env, rivadisk::fileCategoryName(entry.category));
    jobject object = env->NewObject(klass, ctor, path, name, toJLong(entry.size),
                                    toJLong(entry.allocatedSize),
                                    static_cast<jlong>(entry.modifiedAtUnixNs), category);
    if (path != nullptr) env->DeleteLocalRef(path);
    if (name != nullptr) env->DeleteLocalRef(name);
    if (category != nullptr) env->DeleteLocalRef(category);
    return object;
}

jobject makeDuplicateEntry(JNIEnv* env, jclass klass, const rivadisk::DuplicateFileEntry& entry) {
    jmethodID ctor = env->GetMethodID(
            klass, "<init>", "(Ljava/lang/String;Ljava/lang/String;JJJZ)V");
    if (ctor == nullptr) return nullptr;
    jstring path = toJString(env, pathText(entry.path));
    jstring name = toJString(env, entry.name.empty() ? fileName(entry.path) : entry.name);
    jobject object = env->NewObject(klass, ctor, path, name, toJLong(entry.bytes),
                                    toJLong(entry.allocatedBytes),
                                    static_cast<jlong>(entry.modifiedAtUnixNs),
                                    entry.keepRecommended ? JNI_TRUE : JNI_FALSE);
    if (path != nullptr) env->DeleteLocalRef(path);
    if (name != nullptr) env->DeleteLocalRef(name);
    return object;
}

jobject makeDuplicateGroup(JNIEnv* env, jclass klass, jclass entryClass,
                           const rivadisk::DuplicateGroup& group) {
    jmethodID ctor = env->GetMethodID(
            klass, "<init>",
            "(Ljava/lang/String;Ljava/lang/String;JJJ[Ldev/M5Devs/rivadisk/"
            "NativeDuplicateFile;)V");
    if (ctor == nullptr) return nullptr;
    jobjectArray entries = env->NewObjectArray(static_cast<jsize>(group.entries.size()),
                                               entryClass, nullptr);
    if (entries == nullptr) return nullptr;
    for (std::size_t i = 0; i < group.entries.size(); ++i) {
        jobject entry = makeDuplicateEntry(env, entryClass, group.entries[i]);
        if (entry == nullptr) continue;
        env->SetObjectArrayElement(entries, static_cast<jsize>(i), entry);
        env->DeleteLocalRef(entry);
    }
    jstring id = toJString(env, group.id);
    jstring fingerprint = toJString(env, group.fingerprint);
    jobject object = env->NewObject(klass, ctor, id, fingerprint,
                                    toJLong(group.bytesPerFile), toJLong(group.fileCount),
                                    toJLong(group.reclaimableBytes), entries);
    if (id != nullptr) env->DeleteLocalRef(id);
    if (fingerprint != nullptr) env->DeleteLocalRef(fingerprint);
    env->DeleteLocalRef(entries);
    return object;
}

std::shared_ptr<ScanSession> sessionFor(jlong handle) {
    std::lock_guard<std::mutex> lock(g_sessionsMutex);
    const auto iterator = g_sessions.find(handle);
    return iterator == g_sessions.end() ? nullptr : iterator->second;
}

const rivadisk::FileNode* findNode(const rivadisk::FileNode& node, const std::string& wanted) {
    if (pathText(node.path) == wanted) return &node;
    for (const rivadisk::FileNode& child : node.children) {
        if (const rivadisk::FileNode* found = findNode(child, wanted); found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

bool containsMount(const std::vector<rivadisk::VolumeInfo>& volumes, const std::string& path) {
    return std::any_of(volumes.begin(), volumes.end(), [&path](const rivadisk::VolumeInfo& volume) {
        return pathText(volume.mountPoint) == path;
    });
}

void appendReadableVolume(std::vector<rivadisk::VolumeInfo>& volumes, const std::string& path,
                          const std::string& label, bool removable) {
    if (path.empty() || containsMount(volumes, path)) return;
    std::error_code error;
    if (!std::filesystem::is_directory(path, error) || error) return;
    struct statvfs stats {};
    if (::statvfs(path.c_str(), &stats) != 0) return;
    const std::uint64_t fragment = stats.f_frsize != 0 ? stats.f_frsize : stats.f_bsize;
    const std::uint64_t total = static_cast<std::uint64_t>(stats.f_blocks) * fragment;
    if (total == 0) return;
    rivadisk::VolumeInfo volume;
    volume.id = "android:" + path;
    volume.label = label;
    volume.mountPoint = std::filesystem::path(path);
    volume.fileSystem = "android";
    volume.device = path;
    volume.removable = removable;
    volume.ready = true;
    volume.totalBytes = total;
    volume.freeBytes = static_cast<std::uint64_t>(stats.f_bfree) * fragment;
    volume.availableBytes = static_cast<std::uint64_t>(stats.f_bavail) * fragment;
    volume.isRootVolume = path == "/";
    volumes.push_back(std::move(volume));
}

void appendAndroidVolumes(std::vector<rivadisk::VolumeInfo>& volumes) {
    appendReadableVolume(volumes, "/storage/emulated/0", "Internal shared storage", false);
    appendReadableVolume(volumes, "/sdcard", "Shared storage alias", false);
    appendReadableVolume(volumes, "/data", "Internal data", false);

    std::error_code error;
    const std::filesystem::path storageRoot("/storage");
    std::filesystem::directory_iterator iterator(storageRoot, error);
    const std::filesystem::directory_iterator end;
    while (!error && iterator != end) {
        const std::filesystem::path candidate = iterator->path();
        const std::string name = candidate.filename().string();
        if (name != "emulated" && name != "self" && name != "sdcard") {
            std::error_code isDirError;
            if (iterator->is_directory(isDirError) && !isDirError) {
                appendReadableVolume(volumes, candidate.string(), "Removable storage " + name,
                                     true);
            }
        }
        iterator.increment(error);
    }
}

}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    g_vm = vm;
    RIVADISK_LOG_I("RivaDisk JNI loaded");
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT void JNICALL JNI_OnUnload(JavaVM*, void*) {
    g_vm = nullptr;
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_dev_M5Devs_rivadisk_RivaNativeBridge_nativeListVolumes(JNIEnv* env, jclass) {
    std::vector<rivadisk::VolumeInfo> volumes;
    try {
        rivadisk::linux::LinuxSystemUtils systemUtils;
        volumes = systemUtils.volumes();
        appendAndroidVolumes(volumes);
    } catch (const std::exception& error) {
        RIVADISK_LOG_E("volume enumeration failed: %s", error.what());
        throwJava(env, "Could not enumerate storage volumes");
        return nullptr;
    }
    jclass klass = env->FindClass(kVolumeClass);
    if (klass == nullptr) return nullptr;
    jobjectArray result = env->NewObjectArray(static_cast<jsize>(volumes.size()), klass, nullptr);
    if (result == nullptr) {
        env->DeleteLocalRef(klass);
        return nullptr;
    }
    for (std::size_t i = 0; i < volumes.size(); ++i) {
        jobject volume = makeVolume(env, klass, volumes[i]);
        if (volume == nullptr) continue;
        env->SetObjectArrayElement(result, static_cast<jsize>(i), volume);
        env->DeleteLocalRef(volume);
    }
    env->DeleteLocalRef(klass);
    return result;
}

extern "C" JNIEXPORT jobject JNICALL
Java_dev_M5Devs_rivadisk_RivaNativeBridge_nativeScanPath(
        JNIEnv* env, jclass, jstring jpath, jobject jcallback) {
    const std::string path = fromJString(env, jpath);
    if (path.empty()) {
        throwJava(env, "Scan path is empty");
        return nullptr;
    }

    auto session = std::make_shared<ScanSession>();
    session->root = path;
    rivadisk::linux::LinuxDiskScanner scanner;
    session->backend = std::string(scanner.backendName());
    ProgressCallback callback(env, jcallback, "onScanProgress", "(JJLjava/lang/String;F)V");

    rivadisk::ScanOptions options;
    options.root = std::filesystem::path(path);
    options.followSymlinks = false;
    options.stayOnOneFileSystem = true;
    options.includeHidden = true;

    try {
        ActiveScannerGuard active(&scanner);
        session->result = scanner.scan(
                options, [&callback](const rivadisk::ScanProgress& progress) {
                    callback.call(progress.entriesVisited, progress.bytesDiscovered,
                                  pathText(progress.currentPath),
                                  static_cast<float>(progress.fraction));
                });
    } catch (const std::exception& error) {
        session->result.ok = false;
        session->errorCode = "E_JNI_SCAN";
        session->errorMessage = error.what();
        RIVADISK_LOG_E("scan failed: %s", error.what());
    }

    if (session->result.error) {
        session->errorCode = session->result.error.code;
        session->errorMessage = session->result.error.message;
    } else if (!session->result.ok && !session->result.cancelled && session->errorCode.empty()) {
        session->errorCode = "E_SCAN";
        session->errorMessage = "Scan did not complete";
    }

    const jlong handle = g_nextHandle.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(g_sessionsMutex);
        g_sessions[handle] = session;
    }

    jclass klass = env->FindClass(kSummaryClass);
    if (klass == nullptr) return nullptr;
    jobject summary = makeSummary(env, klass, handle, *session);
    env->DeleteLocalRef(klass);
    return summary;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_M5Devs_rivadisk_RivaNativeBridge_nativeCancelScan(JNIEnv*, jclass) {
    std::lock_guard<std::mutex> lock(g_activeMutex);
    if (g_activeScanner != nullptr) g_activeScanner->requestCancel();
    if (g_activeFinder != nullptr) g_activeFinder->requestCancel();
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_dev_M5Devs_rivadisk_RivaNativeBridge_nativeGetTreemapRects(
        JNIEnv* env, jclass, jlong handle, jstring jparent, jint width, jint height) {
    const std::shared_ptr<ScanSession> session = sessionFor(handle);
    if (session == nullptr) {
        throwJava(env, "Unknown or released scan handle");
        return nullptr;
    }
    if (width <= 0 || height <= 0) {
        jclass emptyClass = env->FindClass(kTileClass);
        if (emptyClass == nullptr) return nullptr;
        jobjectArray empty = env->NewObjectArray(0, emptyClass, nullptr);
        env->DeleteLocalRef(emptyClass);
        return empty;
    }

    const std::string parentPath = fromJString(env, jparent);
    const rivadisk::FileNode* parent = &session->result.tree;
    if (!parentPath.empty()) {
        const rivadisk::FileNode* found = findNode(session->result.tree, parentPath);
        if (found != nullptr) parent = found;
    }

    std::vector<const rivadisk::FileNode*> children;
    std::vector<double> values;
    children.reserve(parent->children.size());
    values.reserve(parent->children.size());
    for (const rivadisk::FileNode& child : parent->children) {
        children.push_back(&child);
        const std::uint64_t raw = child.allocatedSize != 0 ? child.allocatedSize : child.size;
        values.push_back(static_cast<double>(std::max<std::uint64_t>(raw, 1U)));
    }

    const rivadisk::TreemapRect bounds{0.0, 0.0, static_cast<double>(width),
                                       static_cast<double>(height)};
    const std::vector<rivadisk::TreemapPlacement> placements =
            rivadisk::squarify(values, bounds);

    jclass tileClass = env->FindClass(kTileClass);
    if (tileClass == nullptr) return nullptr;
    jobjectArray result = env->NewObjectArray(static_cast<jsize>(placements.size()), tileClass,
                                              nullptr);
    if (result == nullptr) {
        env->DeleteLocalRef(tileClass);
        return nullptr;
    }
    for (std::size_t i = 0; i < placements.size(); ++i) {
        const rivadisk::TreemapPlacement& placement = placements[i];
        if (placement.index >= children.size()) continue;
        jobject tile = makeTile(env, tileClass, *children[placement.index], placement.rect);
        if (tile == nullptr) continue;
        env->SetObjectArrayElement(result, static_cast<jsize>(i), tile);
        env->DeleteLocalRef(tile);
    }
    env->DeleteLocalRef(tileClass);
    return result;
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_dev_M5Devs_rivadisk_RivaNativeBridge_nativeGetLargeFiles(
        JNIEnv* env, jclass, jlong handle, jint maxResults, jlong minSize) {
    const std::shared_ptr<ScanSession> session = sessionFor(handle);
    if (session == nullptr) {
        throwJava(env, "Unknown or released scan handle");
        return nullptr;
    }
    rivadisk::LargeFileOptions options;
    options.maxResults = static_cast<std::size_t>(std::max(1, static_cast<int>(maxResults)));
    options.minSize = minSize > 0 ? static_cast<rivadisk::ByteCount>(minSize) : 0;
    const std::vector<rivadisk::LargeFileEntry> entries =
            rivadisk::findLargestFiles(session->result.tree, options);

    jclass klass = env->FindClass(kLargeFileClass);
    if (klass == nullptr) return nullptr;
    jobjectArray result = env->NewObjectArray(static_cast<jsize>(entries.size()), klass, nullptr);
    if (result == nullptr) {
        env->DeleteLocalRef(klass);
        return nullptr;
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        jobject entry = makeLargeFile(env, klass, entries[i]);
        if (entry == nullptr) continue;
        env->SetObjectArrayElement(result, static_cast<jsize>(i), entry);
        env->DeleteLocalRef(entry);
    }
    env->DeleteLocalRef(klass);
    return result;
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_dev_M5Devs_rivadisk_RivaNativeBridge_nativeFindDuplicates(
        JNIEnv* env, jclass, jobjectArray jroots, jlong minSize, jobject jcallback) {
    if (jroots == nullptr) {
        throwJava(env, "Duplicate roots are missing");
        return nullptr;
    }
    rivadisk::DuplicateScanOptions options;
    options.matchMode = rivadisk::DuplicateMatchMode::SameContent;
    options.minimumFileSize = minSize > 0 ? static_cast<rivadisk::ByteCount>(minSize) : 1;
    options.stayOnOneFileSystem = false;
    options.includeHidden = true;
    const jsize rootCount = env->GetArrayLength(jroots);
    for (jsize i = 0; i < rootCount; ++i) {
        jobject root = env->GetObjectArrayElement(jroots, i);
        const std::string rootPath = fromJString(env, static_cast<jstring>(root));
        if (root != nullptr) env->DeleteLocalRef(root);
        if (!rootPath.empty()) {
            options.locations.push_back({std::filesystem::path(rootPath),
                                         rivadisk::ScanLocationMode::Include});
        }
    }
    if (options.locations.empty()) {
        throwJava(env, "Duplicate roots are empty");
        return nullptr;
    }

    rivadisk::linux::LinuxDuplicateFinder finder;
    ProgressCallback callback(env, jcallback, "onDuplicateProgress",
                              "(JJLjava/lang/String;F)V");
    rivadisk::DuplicateScanResult scanResult;
    try {
        ActiveFinderGuard active(&finder);
        scanResult = finder.scan(options, [&callback](const rivadisk::ScanProgress& progress) {
            callback.call(progress.entriesVisited, progress.bytesDiscovered,
                          pathText(progress.currentPath),
                          static_cast<float>(progress.fraction));
        });
    } catch (const std::exception& error) {
        scanResult.ok = false;
        scanResult.error.code = "E_JNI_DUPLICATES";
        scanResult.error.message = error.what();
        RIVADISK_LOG_E("duplicate scan failed: %s", error.what());
    }

    jclass groupClass = env->FindClass(kDuplicateGroupClass);
    jclass entryClass = env->FindClass(kDuplicateFileClass);
    if (groupClass == nullptr || entryClass == nullptr) return nullptr;
    jobjectArray result = env->NewObjectArray(static_cast<jsize>(scanResult.groups.size()),
                                              groupClass, nullptr);
    if (result == nullptr) {
        env->DeleteLocalRef(groupClass);
        env->DeleteLocalRef(entryClass);
        return nullptr;
    }
    for (std::size_t i = 0; i < scanResult.groups.size(); ++i) {
        jobject group = makeDuplicateGroup(env, groupClass, entryClass, scanResult.groups[i]);
        if (group == nullptr) continue;
        env->SetObjectArrayElement(result, static_cast<jsize>(i), group);
        env->DeleteLocalRef(group);
    }
    env->DeleteLocalRef(groupClass);
    env->DeleteLocalRef(entryClass);
    return result;
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_dev_M5Devs_rivadisk_RivaNativeBridge_nativeFindJunk(
        JNIEnv* env, jclass, jobjectArray jroots) {
    jclass klass = env->FindClass(kCleanupTargetClass);
    if (klass == nullptr) return nullptr;
    if (jroots == nullptr) {
        jobjectArray empty = env->NewObjectArray(0, klass, nullptr);
        env->DeleteLocalRef(klass);
        return empty;
    }
    std::vector<std::filesystem::path> roots;
    const jsize count = env->GetArrayLength(jroots);
    for (jsize i = 0; i < count; ++i) {
        jobject value = env->GetObjectArrayElement(jroots, i);
        const std::string path = fromJString(env, static_cast<jstring>(value));
        if (value != nullptr) env->DeleteLocalRef(value);
        if (!path.empty()) roots.emplace_back(path);
    }
    std::vector<jobject> targets;
    for (const auto& root : roots) {
        CleanupStats stats;
        collectCleanupStats(root, stats, 0);
        if (stats.files == 0) continue;
        jobject target = makeCleanupTarget(env, klass, root, stats);
        if (target != nullptr) targets.push_back(target);
    }
    jobjectArray result = env->NewObjectArray(static_cast<jsize>(targets.size()), klass, nullptr);
    if (result != nullptr) {
        for (std::size_t i = 0; i < targets.size(); ++i) {
            env->SetObjectArrayElement(result, static_cast<jsize>(i), targets[i]);
        }
    }
    for (jobject target : targets) env->DeleteLocalRef(target);
    env->DeleteLocalRef(klass);
    return result;
}

extern "C" JNIEXPORT jlongArray JNICALL
Java_dev_M5Devs_rivadisk_RivaNativeBridge_nativeDeletePaths(
        JNIEnv* env, jclass, jobjectArray jpaths) {
    jlong values[2] = {0, 0};
    if (jpaths == nullptr) {
        jlongArray result = env->NewLongArray(2);
        if (result != nullptr) env->SetLongArrayRegion(result, 0, 2, values);
        return result;
    }
    const jsize count = env->GetArrayLength(jpaths);
    for (jsize i = 0; i < count; ++i) {
        jobject value = env->GetObjectArrayElement(jpaths, i);
        const std::string path = fromJString(env, static_cast<jstring>(value));
        if (value != nullptr) env->DeleteLocalRef(value);
        if (path.empty()) continue;
        CleanupStats stats;
        collectCleanupStats(path, stats, 0);
        std::error_code error;
        const auto removed = std::filesystem::remove_all(path, error);
        if (!error && removed > 0) {
            values[0] += static_cast<jlong>(stats.files);
            values[1] += static_cast<jlong>(stats.bytes);
        }
    }
    jlongArray result = env->NewLongArray(2);
    if (result != nullptr) env->SetLongArrayRegion(result, 0, 2, values);
    return result;
}

extern "C" JNIEXPORT void JNICALL
Java_dev_M5Devs_rivadisk_RivaNativeBridge_nativeReleaseScan(JNIEnv*, jclass, jlong handle) {
    std::lock_guard<std::mutex> lock(g_sessionsMutex);
    g_sessions.erase(handle);
}

extern "C" JNIEXPORT jstring JNICALL
Java_dev_M5Devs_rivadisk_RivaNativeBridge_nativeBackendName(JNIEnv* env, jclass) {
    rivadisk::linux::LinuxSystemUtils systemUtils;
    return toJString(env, systemUtils.backendName());
}
