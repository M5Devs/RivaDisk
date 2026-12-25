// RivaDisk - GPLv3 - see LICENSE
// The single seam between OS-agnostic code and platform/<os>/. Exactly one
// platform library provides createPlatformFactory(); the UI never includes a
// platform header.

#pragma once

#include <memory>
#include <string_view>

#include "core/ICleanupEngine.hpp"
#include "core/IDiskScanner.hpp"
#include "core/IDuplicateFinder.hpp"
#include "core/ISystemUtils.hpp"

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
};

/// Implemented by exactly one library: platform/windows/ or platform/unix/.
[[nodiscard]] std::unique_ptr<IPlatformFactory> createPlatformFactory();

}  // namespace rivadisk
