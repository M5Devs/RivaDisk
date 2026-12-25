// RivaDisk - GPLv3 - see LICENSE

#include "core/FileCategories.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace rivadisk {
namespace {

std::string extensionOf(std::string_view name) {
    const std::size_t slash = name.find_last_of("/\\");
    const std::string_view base = slash == std::string_view::npos ? name : name.substr(slash + 1);
    const std::size_t dot = base.find_last_of('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= base.size()) {
        return {};
    }
    std::string extension(base.substr(dot + 1));
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return extension;
}

bool inList(const std::string& extension, std::initializer_list<std::string_view> candidates) {
    return std::any_of(candidates.begin(), candidates.end(),
                       [&extension](std::string_view candidate) { return extension == candidate; });
}

}  // namespace

std::string_view fileCategoryName(FileCategory category) noexcept {
    switch (category) {
        case FileCategory::Archive:
            return "Archives";
        case FileCategory::Video:
            return "Videos";
        case FileCategory::DiskImage:
            return "Disk Images";
        case FileCategory::AiModel:
            return "AI Models";
        case FileCategory::Executable:
            return "Executables";
        case FileCategory::Other:
            return "Other";
    }
    return "Other";
}

FileCategory classifyFile(std::string_view fileName) noexcept {
    const std::string extension = extensionOf(fileName);
    if (extension.empty()) {
        return FileCategory::Other;
    }

    if (inList(extension, {"gguf", "safetensors", "onnx", "pt", "pth", "ckpt", "tflite",
                           "mlmodel", "mlpackage"})) {
        return FileCategory::AiModel;
    }
    if (inList(extension, {"iso", "img", "dmg", "vhd", "vhdx", "vmdk", "vdi", "qcow", "qcow2",
                           "raw", "sparseimage", "toast"})) {
        return FileCategory::DiskImage;
    }
    if (inList(extension, {"zip", "7z", "rar", "tar", "gz", "tgz", "bz2", "tbz", "tbz2", "xz",
                           "zst", "zstd", "zipx", "cab", "deb", "rpm", "apk", "jar", "war", "ear",
                           "lz4", "lzma"})) {
        return FileCategory::Archive;
    }
    if (inList(extension, {"mp4", "mkv", "avi", "mov", "wmv", "webm", "flv", "m4v", "mpg",
                           "mpeg", "ts", "m2ts", "3gp", "ogv"})) {
        return FileCategory::Video;
    }
    if (inList(extension, {"exe", "dll", "so", "dylib", "msi", "appimage", "com", "bat", "cmd",
                           "elf"})) {
        return FileCategory::Executable;
    }
    return FileCategory::Other;
}

}  // namespace rivadisk
