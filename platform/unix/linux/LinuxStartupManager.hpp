// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <atomic>
#include <string_view>

#include "core/IStartupManager.hpp"
#include "platform/unix/linux/LinuxSystemUtils.hpp"

namespace rivadisk::linux {

class LinuxStartupManager final : public IStartupManager {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;
    [[nodiscard]] StartupListResult listEntries() override;
    [[nodiscard]] StartupActionResult setEnabled(const StartupEntry& entry, bool enabled) override;
    void requestCancel() override;

private:
    LinuxSystemUtils m_systemUtils;
    std::atomic_bool m_cancelled{false};
};

}  // namespace rivadisk::linux
