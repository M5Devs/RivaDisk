// RivaDisk - GPLv3 - see LICENSE
// The only translation unit that exports createPlatformFactory() for POSIX
// builds. Adding macOS later means adding a darwin subclass next to this file,
// not touching core/ or ui/.

#include <memory>
#include <string_view>

#include "core/IPlatformFactory.hpp"
#include "platform/unix/UnixCleanupEngine.hpp"
#include "platform/unix/UnixDiskScanner.hpp"
#include "platform/unix/UnixDuplicateFinder.hpp"
#include "platform/unix/UnixSystemUtils.hpp"

namespace rivadisk {
namespace {

class UnixPlatformFactory final : public IPlatformFactory {
public:
    [[nodiscard]] std::string_view backendId() const noexcept override { return "unix"; }

    [[nodiscard]] std::string_view displayName() const noexcept override {
        return "Linux / POSIX syscalls";
    }

    [[nodiscard]] std::unique_ptr<IDiskScanner> createDiskScanner() const override {
        return std::make_unique<unix::UnixDiskScanner>();
    }

    [[nodiscard]] std::unique_ptr<ICleanupEngine> createCleanupEngine() const override {
        return std::make_unique<unix::UnixCleanupEngine>();
    }

    [[nodiscard]] std::unique_ptr<IDuplicateFinder> createDuplicateFinder() const override {
        return std::make_unique<unix::UnixDuplicateFinder>();
    }

    [[nodiscard]] std::unique_ptr<ISystemUtils> createSystemUtils() const override {
        return std::make_unique<unix::UnixSystemUtils>();
    }
};

}  // namespace

std::unique_ptr<IPlatformFactory> createPlatformFactory() {
    return std::make_unique<UnixPlatformFactory>();
}

}  // namespace rivadisk
