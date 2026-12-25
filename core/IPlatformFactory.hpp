// RivaDisk - GPLv3 - see LICENSE
// The single seam between OS-agnostic code and platform/<os>/. Exactly one
// platform library provides createPlatformFactory(); the UI never includes a
// platform header.

#pragma once

#include <memory>
#include <string_view>

#include "core/IAppManager.hpp"
#include "core/ICleanupEngine.hpp"
#include "core/IDiskScanner.hpp"
#include "core/IDuplicateFinder.hpp"
#include "core/IPrivacyCleaner.hpp"
#include "core/IStartupManager.hpp"
#include "core/ISystemUtils.hpp"
#include "core/ITrashService.hpp"

namespace rivadisk {

class IPlatformFactory {
public:
    virtual ~IPlatformFactory() = default;

    /// Stable identifier, e.g. "linux", "windows", "generic-unix".
    [[nodiscard]] virtual std::string_view backendId() const noexcept = 0;
    /// Text for the status bar, e.g. "Linux / POSIX syscalls".
    [[nodiscard]] virtual std::string_view displayName() const noexcept = 0;

    [[nodiscard]] virtual std::unique_ptr<IDiskScanner> createDiskScanner() const = 0;
    [[nodiscard]] virtual std::unique_ptr<ICleanupEngine> createCleanupEngine() const = 0;
    [[nodiscard]] virtual std::unique_ptr<IDuplicateFinder> createDuplicateFinder() const = 0;
    [[nodiscard]] virtual std::unique_ptr<ISystemUtils> createSystemUtils() const = 0;

    // M5 services. Defaults keep older test/fake factories source-compatible.
    [[nodiscard]] virtual std::unique_ptr<ITrashService> createTrashService() const {
        return nullptr;
    }
    [[nodiscard]] virtual std::unique_ptr<IAppManager> createAppManager() const { return nullptr; }
    [[nodiscard]] virtual std::unique_ptr<IStartupManager> createStartupManager() const {
        return nullptr;
    }
    [[nodiscard]] virtual std::unique_ptr<IPrivacyCleaner> createPrivacyCleaner() const {
        return nullptr;
    }
};

/// Implemented by exactly one library: platform/windows/ or platform/unix/.
[[nodiscard]] std::unique_ptr<IPlatformFactory> createPlatformFactory();

}  // namespace rivadisk
