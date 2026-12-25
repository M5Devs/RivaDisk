// RivaDisk - GPLv3 - see LICENSE
// Hard safety guards shared by every cleanup backend. These checks are
// intentionally conservative and fail closed.

#pragma once

#include <filesystem>
#include <string_view>

namespace rivadisk::cleanup {

/// Critical OS locations that must never be scanned or deleted as a cleanup
/// root. Descendants of system trees such as /usr or C:\\Windows are also
/// rejected by isProtectedPath().
[[nodiscard]] bool isProtectedPath(const std::filesystem::path& path);

/// Additional guard for roots that are removed as a whole. This rejects the
/// user home, the temporary directory itself and other broad roots even when
/// they are not OS-critical.
[[nodiscard]] bool isProtectedWholeRoot(const std::filesystem::path& path,
                                        const std::filesystem::path& home,
                                        const std::filesystem::path& temp);

/// True when `path` is a symlink or cannot be inspected. Cleanup never follows
/// symlinks, so callers must skip these entries.
[[nodiscard]] bool isSymlinkOrUnknown(const std::filesystem::path& path);

/// True when `child` is lexically inside `root` and contains no `..` escape.
[[nodiscard]] bool isWithin(const std::filesystem::path& root,
                            const std::filesystem::path& child);

/// Normalises a path for comparisons without resolving symlinks.
[[nodiscard]] std::filesystem::path lexicalAbsolute(const std::filesystem::path& path);

/// Case-insensitive comparison on Windows, byte comparison elsewhere.
[[nodiscard]] bool pathEqual(const std::filesystem::path& left,
                             const std::filesystem::path& right);

}  // namespace rivadisk::cleanup
