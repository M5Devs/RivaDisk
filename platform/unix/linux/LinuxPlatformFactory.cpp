// RivaDisk - GPLv3 - see LICENSE
// The only translation unit that exports createPlatformFactory() for POSIX
// builds. Adding macOS later means adding a darwin subclass next to this file,
// not touching core/ or ui/.

#include <memory>
#include <string_view>

#include "core/IPlatformFactory.hpp"
#include "platform/unix/linux/LinuxAppManager.hpp"
#include "platform/unix/linux/LinuxCleanupEngine.hpp"
#include "platform/unix/linux/LinuxDiskScanner.hpp"
#include "platform/unix/linux/LinuxDuplicateFinder.hpp"
#include "platform/unix/linux/LinuxPrivacyCleaner.hpp"
#include "platform/unix/linux/LinuxStartupManager.hpp"
#include "platform/unix/linux/LinuxSystemUtils.hpp"
#include "platform/unix/linux/LinuxTrashService.hpp"

namespace rivadisk {
namespace {

class LinuxPlatformFactory final : public IPlatformFactory {
public:
    [[nodiscard]] std::string_view backendId() const noexcept override { return "unix"; }

    [[nodiscard]] std::string_view displayName() const noexcept override {
        return "Linux / POSIX syscalls";
    }

    [[nodiscard]] std::unique_ptr<IDiskScanner> createDiskScanner() const override {
        return std::make_unique<linux::LinuxDiskScanner>();
    }

    [[nodiscard]] std::unique_ptr<ICleanupEngine> createCleanupEngine() const override {
        return std::make_unique<linux::LinuxCleanupEngine>();
    }

    [[nodiscard]] std::unique_ptr<IDuplicateFinder> createDuplicateFinder() const override {
        return std::make_unique<linux::LinuxDuplicateFinder>();
    }

    [[nodiscard]] std::unique_ptr<ISystemUtils> createSystemUtils() const override {
        return std::make_unique<linux::LinuxSystemUtils>();
    }

    [[nodiscard]] std::unique_ptr<ITrashService> createTrashService() const override {
        return std::make_unique<linux::LinuxTrashService>();
    }

    [[nodiscard]] std::unique_ptr<IAppManager> createAppManager() const override {
        return std::make_unique<linux::LinuxAppManager>();
    }

    [[nodiscard]] std::unique_ptr<IStartupManager> createStartupManager() const override {
        return std::make_unique<linux::LinuxStartupManager>();
    }

    [[nodiscard]] std::unique_ptr<IPrivacyCleaner> createPrivacyCleaner() const override {
        return std::make_unique<linux::LinuxPrivacyCleaner>();
    }
};

}  // namespace

std::unique_ptr<IPlatformFactory> createPlatformFactory() {
    return std::make_unique<LinuxPlatformFactory>();
}

}  // namespace rivadisk
