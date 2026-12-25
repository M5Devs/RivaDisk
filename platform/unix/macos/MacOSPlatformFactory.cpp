// RivaDisk - GPLv3 - see LICENSE
// The only translation unit that exports createPlatformFactory() for macOS
// builds. CMake compiles this file only when APPLE is set.

#include <memory>
#include <string_view>

#include "core/IPlatformFactory.hpp"
#include "platform/unix/macos/MacOSCleanupEngine.hpp"
#include "platform/unix/macos/MacOSDiskScanner.hpp"
#include "platform/unix/macos/MacOSDuplicateFinder.hpp"
#include "platform/unix/macos/MacOSSystemUtils.hpp"

namespace rivadisk {
namespace {

class MacOSPlatformFactory final : public IPlatformFactory {
public:
    [[nodiscard]] std::string_view backendId() const noexcept override { return "macos"; }

    [[nodiscard]] std::string_view displayName() const noexcept override {
        return "macOS / Darwin";
    }

    [[nodiscard]] std::unique_ptr<IDiskScanner> createDiskScanner() const override {
        return std::make_unique<macos::MacOSDiskScanner>();
    }

    [[nodiscard]] std::unique_ptr<ICleanupEngine> createCleanupEngine() const override {
        return std::make_unique<macos::MacOSCleanupEngine>();
    }

    [[nodiscard]] std::unique_ptr<IDuplicateFinder> createDuplicateFinder() const override {
        return std::make_unique<macos::MacOSDuplicateFinder>();
    }

    [[nodiscard]] std::unique_ptr<ISystemUtils> createSystemUtils() const override {
        return std::make_unique<macos::MacOSSystemUtils>();
    }
};

}  // namespace

std::unique_ptr<IPlatformFactory> createPlatformFactory() {
    return std::make_unique<MacOSPlatformFactory>();
}

}  // namespace rivadisk
