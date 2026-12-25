// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/linux/LinuxStartupManager.hpp"

#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <system_error>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

#include "platform/unix/linux/DesktopEntry.hpp"

namespace rivadisk::linux {
namespace {

std::vector<StartupEntry> readAutostartDirectory(const std::filesystem::path& directory,
                                                 StartupScope scope, bool userWritable,
                                                 std::atomic_bool& cancelled) {
    std::vector<StartupEntry> entries;
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error)) return entries;
    for (std::filesystem::directory_iterator iterator(
             directory, std::filesystem::directory_options::skip_permission_denied, error),
         end;
         iterator != end; iterator.increment(error)) {
        if (cancelled.load(std::memory_order_relaxed)) break;
        if (error) break;
        if (!iterator->is_regular_file(error) || iterator->path().extension() != ".desktop") {
            continue;
        }
        const DesktopEntry desktop = DesktopEntry::read(iterator->path());
        if (!desktop.valid()) continue;
        const bool hidden = desktop.boolean("Hidden", false);
        const bool gnomeEnabled = desktop.boolean("X-GNOME-Autostart-enabled", true);
        StartupEntry entry;
        entry.id = "xdg:" + iterator->path().string();
        entry.name = desktop.get("Name", iterator->path().stem().string());
        entry.command = desktop.get("Exec");
        entry.kind = StartupKind::XdgAutostart;
        entry.scope = scope;
        entry.sourcePath = iterator->path();
        entry.enabled = !hidden && gnomeEnabled;
        entry.canToggle = userWritable;
        entry.description = desktop.get("Comment");
        entries.push_back(std::move(entry));
    }
    return entries;
}

bool runSystemctl(bool enable, const std::string& unit, std::string& error) {
    const pid_t pid = ::fork();
    if (pid < 0) {
        error = "fork failed";
        return false;
    }
    if (pid == 0) {
        ::execlp("systemctl", "systemctl", "--user", enable ? "enable" : "disable", "--now",
                 unit.c_str(), static_cast<char*>(nullptr));
        ::_exit(127);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            error = "waitpid failed";
            return false;
        }
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        error = "systemctl exited with status " +
                std::to_string(WIFEXITED(status) ? WEXITSTATUS(status) : -1);
        return false;
    }
    return true;
}

}  // namespace

std::string_view LinuxStartupManager::backendName() const noexcept {
    return "linux/xdg-autostart+systemd-user";
}

void LinuxStartupManager::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

StartupListResult LinuxStartupManager::listEntries() {
    m_cancelled.store(false, std::memory_order_relaxed);
    StartupListResult result;
    const auto home = m_systemUtils.homeDirectory();
    const auto configTemplate = m_systemUtils.resolvePathTemplate("${user_config}");
    const auto configHome = configTemplate.empty() ? home / ".config" : configTemplate;
    auto append = [&](const std::filesystem::path& directory, StartupScope scope,
                      bool writable) {
        auto entries = readAutostartDirectory(directory, scope, writable, m_cancelled);
        result.entries.insert(result.entries.end(), entries.begin(), entries.end());
    };
    append(configHome / "autostart", StartupScope::User, true);
    append("/etc/xdg/autostart", StartupScope::System, false);
    append("/usr/local/etc/xdg/autostart", StartupScope::System, false);

    // systemd --user units. Toggle support uses systemctl --user; system units
    // are surfaced read-only.
    std::error_code error;
    for (const auto& directory : {configHome / "systemd/user",
                                  std::filesystem::path("/etc/systemd/user"),
                                  std::filesystem::path("/usr/lib/systemd/user")}) {
        if (!std::filesystem::is_directory(directory, error)) continue;
        for (std::filesystem::directory_iterator iterator(
                 directory, std::filesystem::directory_options::skip_permission_denied, error),
             end;
             iterator != end; iterator.increment(error)) {
            if (m_cancelled.load(std::memory_order_relaxed)) break;
            if (error) break;
            if (!iterator->is_regular_file(error) || iterator->path().extension() != ".service") {
                continue;
            }
            StartupEntry entry;
            entry.id = "systemd:" + iterator->path().filename().string();
            entry.name = iterator->path().stem().string();
            entry.command = "systemctl --user status " + iterator->path().filename().string();
            entry.kind = StartupKind::SystemdUser;
            entry.scope = directory.string().rfind(configHome.string(), 0) == 0
                              ? StartupScope::User
                              : StartupScope::System;
            entry.sourcePath = iterator->path();
            entry.enabled = true;
            entry.canToggle = entry.scope == StartupScope::User;
            entry.description = "systemd --user service";
            result.entries.push_back(std::move(entry));
        }
    }

    std::sort(result.entries.begin(), result.entries.end(),
              [](const auto& left, const auto& right) { return left.name < right.name; });
    result.ok = true;
    return result;
}

StartupActionResult LinuxStartupManager::setEnabled(const StartupEntry& entry, bool enabled) {
    StartupActionResult result;
    if (!entry.canToggle) {
        result.error = ScanError{"E_READ_ONLY", "system-scope startup entry is read-only"};
        return result;
    }
    if (entry.kind == StartupKind::XdgAutostart) {
        std::string error;
        if (!DesktopEntry::setEnabled(entry.sourcePath, enabled, &error)) {
            result.error = ScanError{"E_WRITE", error};
            return result;
        }
        result.ok = true;
        return result;
    }
    if (entry.kind == StartupKind::SystemdUser) {
        // systemctl is intentionally invoked with a validated unit filename and
        // no shell, so no user-controlled command text reaches a shell.
        const std::string unit = entry.sourcePath.filename().string();
        if (unit.empty() || unit.find('/') != std::string::npos ||
            unit.find('\\') != std::string::npos) {
            result.error = ScanError{"E_UNIT", "invalid systemd unit name"};
            return result;
        }
        std::string error;
        if (!runSystemctl(enabled, unit, error)) {
            result.error = ScanError{"E_SYSTEMCTL", error};
            return result;
        }
        result.ok = true;
        return result;
    }
    result.error = ScanError{"E_UNSUPPORTED", "unsupported startup entry kind"};
    return result;
}

}  // namespace rivadisk::linux
