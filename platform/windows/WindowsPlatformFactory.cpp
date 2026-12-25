// RivaDisk - GPLv3 - see LICENSE
// Win32 build of the factory. Only this file may include Windows-specific
// headers; core/ and ui/ see IPlatformFactory exclusively.

#include <memory>
#include <string_view>

#include "core/IPlatformFactory.hpp"
#include "platform/windows/WindowsCleanupEngine.hpp"
#include "platform/windows/WindowsDiskScanner.hpp"
#include "platform/windows/WindowsDuplicateFinder.hpp"
#include "platform/windows/WindowsSystemUtils.hpp"

namespace rivadisk {
namespace {

class WindowsPlatformFactory final : public IPlatformFactory {
public:
    [[nodiscard]] std::string_view backendId() const noexcept override { return "windows"; }

    [[nodiscard]] std::string_view displayName() const noexcept override {
        return "Windows / Win32 + NTFS";
    }

    [[nodiscard]] std::unique_ptr<IDiskScanner> createDiskScanner() const override {
        return std::make_unique<windows::WindowsDiskScanner>();
    }

    [[nodiscard]] std::unique_ptr<ICleanupEngine> createCleanupEngine() const override {
        return std::make_unique<windows::WindowsCleanupEngine>();
    }

    [[nodiscard]] std::unique_ptr<IDuplicateFinder> createDuplicateFinder() const override {
        return std::make_unique<windows::WindowsDuplicateFinder>();
    }

    [[nodiscard]] std::unique_ptr<ISystemUtils> createSystemUtils() const override {
        return std::make_unique<windows::WindowsSystemUtils>();
    }
};

}  // namespace

std::unique_ptr<IPlatformFactory> createPlatformFactory() {
    return std::make_unique<WindowsPlatformFactory>();
}

}  // namespace rivadisk
