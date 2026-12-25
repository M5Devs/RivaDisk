// RivaDisk - GPLv3 - see LICENSE

#include "core/CleanupSafety.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace rivadisk::cleanup {
namespace {

bool isCriticalExact(const std::filesystem::path& path) {
#ifdef _WIN32
    std::vector<std::filesystem::path> exact{
        "C:\\Windows", "C:\\Windows\\System32", "C:\\Program Files",
        "C:\\Program Files (x86)", "C:\\ProgramData", "C:\\Recovery",
        "C:\\$Recycle.Bin",
    };
    if (path == path.root_path()) {
        return true;
    }
    const std::string value = path.string();
    for (const auto& candidate : exact) {
        if (pathEqual(path, candidate)) return true;
    }
    (void)value;
    return false;
#else
    static const std::vector<std::filesystem::path> exact{
        "/", "/usr", "/bin", "/sbin", "/lib", "/lib32", "/lib64", "/libx32",
        "/boot", "/etc", "/dev", "/proc", "/sys", "/System", "/Library",
        "/Applications", "/private", "/cores", "/var", "/home", "/Users",
        "/root",
    };
    return std::find(exact.begin(), exact.end(), path) != exact.end();
#endif
}

bool isSystemTree(const std::filesystem::path& path) {
#ifdef _WIN32
    static const std::vector<std::filesystem::path> trees{
        "C:\\Windows", "C:\\Program Files", "C:\\Program Files (x86)",
        "C:\\ProgramData", "C:\\Recovery",
    };
    for (const auto& tree : trees) {
        const auto relative = path.lexically_relative(tree);
        if (!relative.empty() && *relative.begin() != "..") return true;
    }
    return false;
#else
    static const std::vector<std::filesystem::path> trees{
        "/usr", "/bin", "/sbin", "/lib", "/lib32", "/lib64", "/libx32",
        "/boot", "/etc", "/dev", "/proc", "/sys", "/System", "/Library",
        "/Applications", "/private", "/cores",
    };
    for (const auto& tree : trees) {
        const auto relative = path.lexically_relative(tree);
        if (!relative.empty() && *relative.begin() != "..") return true;
    }
    return false;
#endif
}

}  // namespace

std::filesystem::path lexicalAbsolute(const std::filesystem::path& path) {
    if (path.empty()) {
        return {};
    }
    std::error_code error;
    std::filesystem::path absolute = std::filesystem::absolute(path, error);
    if (error) {
        absolute = path;
    }
    return absolute.lexically_normal();
}

bool pathEqual(const std::filesystem::path& left, const std::filesystem::path& right) {
#ifdef _WIN32
    const std::string leftText = left.string();
    const std::string rightText = right.string();
    return leftText.size() == rightText.size() &&
           std::equal(leftText.begin(), leftText.end(), rightText.begin(),
                      [](char a, char b) {
                          return std::tolower(static_cast<unsigned char>(a)) ==
                                 std::tolower(static_cast<unsigned char>(b));
                      });
#else
    return left == right;
#endif
}

bool isProtectedPath(const std::filesystem::path& path) {
    const std::filesystem::path normalized = lexicalAbsolute(path);
    if (normalized.empty() || normalized.is_relative()) {
        return true;
    }
    return isCriticalExact(normalized) || isSystemTree(normalized);
}

bool isProtectedWholeRoot(const std::filesystem::path& path,
                          const std::filesystem::path& home,
                          const std::filesystem::path& temp) {
    const std::filesystem::path normalized = lexicalAbsolute(path);
    if (isProtectedPath(normalized)) {
        return true;
    }
    const std::filesystem::path normalizedHome = lexicalAbsolute(home);
    const std::filesystem::path normalizedTemp = lexicalAbsolute(temp);
    if (!normalizedHome.empty() && pathEqual(normalized, normalizedHome)) {
        return true;
    }
    if (!normalizedTemp.empty() && pathEqual(normalized, normalizedTemp)) {
        return true;
    }
#ifndef _WIN32
    if (normalized == "/var/tmp" || normalized == "/tmp") {
        return true;
    }
#endif
    return false;
}

bool isSymlinkOrUnknown(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::symlink_status(path, error);
    return error || std::filesystem::is_symlink(status) || status.type() ==
                                                               std::filesystem::file_type::not_found;
}

bool isWithin(const std::filesystem::path& root, const std::filesystem::path& child) {
    const std::filesystem::path normalizedRoot = lexicalAbsolute(root);
    const std::filesystem::path normalizedChild = lexicalAbsolute(child);
    if (normalizedRoot.empty() || normalizedChild.empty()) {
        return false;
    }
    const auto relative = normalizedChild.lexically_relative(normalizedRoot);
    if (relative.empty()) {
        return pathEqual(normalizedRoot, normalizedChild);
    }
    const auto first = relative.begin();
    return first != relative.end() && *first != "..";
}

}  // namespace rivadisk::cleanup
