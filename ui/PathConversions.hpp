// RivaDisk - GPLv3 - see LICENSE
// QString <-> std::filesystem::path without losing non-ASCII names (UTF-16 on
// Windows, UTF-8 on POSIX).

#pragma once

#include <QString>

#include <filesystem>

namespace rivadisk::ui {

inline QString fromPath(const std::filesystem::path& path) {
#if defined(_WIN32)
    return QString::fromStdWString(path.wstring());
#else
    return QString::fromStdString(path.string());
#endif
}

inline std::filesystem::path toPath(const QString& text) {
#if defined(_WIN32)
    return std::filesystem::path(text.toStdWString());
#else
    return std::filesystem::path(text.toStdString());
#endif
}

}  // namespace rivadisk::ui
