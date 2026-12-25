// RivaDisk - GPLv3 - see LICENSE
// Minimal, Qt-free .desktop reader/writer for app and autostart discovery.

#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>

namespace rivadisk::linux {

class DesktopEntry {
public:
    [[nodiscard]] static DesktopEntry read(const std::filesystem::path& path);
    [[nodiscard]] std::string get(std::string_view key, std::string_view fallback = {}) const;
    [[nodiscard]] bool boolean(std::string_view key, bool fallback) const;
    [[nodiscard]] bool valid() const noexcept { return m_valid; }

    /// Writes Hidden= and X-GNOME-Autostart-enabled= into [Desktop Entry].
    static bool setEnabled(const std::filesystem::path& path, bool enabled, std::string* error);

private:
    std::map<std::string, std::string> m_values;
    bool m_valid = false;
};

/// First executable token from an Exec= line, removing desktop field codes.
[[nodiscard]] std::string desktopExecutable(std::string_view exec);

}  // namespace rivadisk::linux
