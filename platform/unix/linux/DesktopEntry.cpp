// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/linux/DesktopEntry.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

namespace rivadisk::linux {
namespace {

std::string trim(std::string value) {
    const auto notSpace = [](unsigned char ch) { return !std::isspace(ch); };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), notSpace));
    value.erase(std::find_if(value.rbegin(), value.rend(), notSpace).base(), value.end());
    return value;
}

bool enabledValue(const std::string& value) {
    std::string lower = value;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return lower == "true" || lower == "1" || lower == "yes";
}

}  // namespace

DesktopEntry DesktopEntry::read(const std::filesystem::path& path) {
    DesktopEntry entry;
    std::ifstream stream(path);
    if (!stream) return entry;
    bool inDesktop = false;
    bool sawDesktopSection = false;
    std::string line;
    while (std::getline(stream, line)) {
        line = trim(line);
        if (line.empty() || line.front() == '#') continue;
        if (line.front() == '[') {
            inDesktop = line == "[Desktop Entry]";
            sawDesktopSection = sawDesktopSection || inDesktop;
            continue;
        }
        if (!inDesktop) continue;
        const auto equals = line.find('=');
        if (equals == std::string::npos) continue;
        entry.m_values[trim(line.substr(0, equals))] = trim(line.substr(equals + 1));
    }
    entry.m_valid = sawDesktopSection;
    return entry;
}

std::string DesktopEntry::get(std::string_view key, std::string_view fallback) const {
    const auto it = m_values.find(std::string(key));
    return it == m_values.end() ? std::string(fallback) : it->second;
}

bool DesktopEntry::boolean(std::string_view key, bool fallback) const {
    const auto it = m_values.find(std::string(key));
    if (it == m_values.end()) return fallback;
    return enabledValue(it->second);
}

std::string desktopExecutable(std::string_view exec) {
    std::string first;
    std::size_t index = 0;
    while (index < exec.size() && std::isspace(static_cast<unsigned char>(exec[index]))) ++index;
    if (index < exec.size() && exec[index] == '"') {
        ++index;
        while (index < exec.size() && exec[index] != '"') first.push_back(exec[index++]);
    } else {
        while (index < exec.size() && !std::isspace(static_cast<unsigned char>(exec[index]))) {
            first.push_back(exec[index++]);
        }
    }
    return first;
}

bool DesktopEntry::setEnabled(const std::filesystem::path& path, bool enabled, std::string* error) {
    std::ifstream input(path);
    if (!input) {
        if (error != nullptr) *error = "cannot read desktop entry";
        return false;
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(input, line)) lines.push_back(line);
    bool inDesktop = false;
    bool sawHidden = false;
    bool sawGnome = false;
    for (auto& current : lines) {
        const std::string stripped = trim(current);
        if (!stripped.empty() && stripped.front() == '[') {
            inDesktop = stripped == "[Desktop Entry]";
            continue;
        }
        if (!inDesktop) continue;
        if (stripped.rfind("Hidden=", 0) == 0) {
            current = std::string("Hidden=") + (enabled ? "false" : "true");
            sawHidden = true;
        } else if (stripped.rfind("X-GNOME-Autostart-enabled=", 0) == 0) {
            current = std::string("X-GNOME-Autostart-enabled=") + (enabled ? "true" : "false");
            sawGnome = true;
        }
    }
    if (!sawHidden || !sawGnome) {
        std::vector<std::string> additions;
        if (!sawHidden) additions.push_back(std::string("Hidden=") + (enabled ? "false" : "true"));
        if (!sawGnome) {
            additions.push_back(std::string("X-GNOME-Autostart-enabled=") +
                                (enabled ? "true" : "false"));
        }
        auto insertAt = lines.begin();
        bool inserted = false;
        for (auto it = lines.begin(); it != lines.end(); ++it) {
            if (trim(*it) == "[Desktop Entry]") {
                insertAt = std::next(it);
                inserted = true;
                break;
            }
        }
        if (!inserted) {
            lines.insert(lines.begin(), "[Desktop Entry]");
            insertAt = std::next(lines.begin());
        }
        lines.insert(insertAt, additions.begin(), additions.end());
    }
    const auto temporary = path.string() + ".rivadisk.tmp";
    std::ofstream output(temporary, std::ios::trunc);
    if (!output) {
        if (error != nullptr) *error = "cannot write desktop entry";
        return false;
    }
    for (const auto& current : lines) output << current << '\n';
    output.close();
    std::error_code renameError;
    std::filesystem::rename(temporary, path, renameError);
    if (renameError) {
        if (error != nullptr) *error = renameError.message();
        std::filesystem::remove(temporary);
        return false;
    }
    return true;
}

}  // namespace rivadisk::linux
