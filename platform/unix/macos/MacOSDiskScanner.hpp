// RivaDisk - GPLv3 - see LICENSE
// macOS scanner: getattrlistbulk(2) directory enumeration with APFS
// firmlink/dataless awareness. Strictly guarded by __APPLE__; the build only
// compiles this directory on APPLE, so Linux/Android/Windows are untouched.

#pragma once

#if defined(__APPLE__)

#include <atomic>
#include <string_view>

#include "core/IDiskScanner.hpp"

namespace rivadisk::macos {

class MacOSDiskScanner final : public IDiskScanner {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;

    ScanResult scan(const ScanOptions& options, const ProgressCallback& progress = {},
                    const PartialResultCallback& partial = {}) override;

    void requestCancel() override;
    [[nodiscard]] bool isScanning() const noexcept override;

private:
    std::atomic_bool m_cancelled{false};
    std::atomic_bool m_cancelPending{false};
    std::atomic_bool m_scanning{false};
};

}  // namespace rivadisk::macos

#endif  // __APPLE__
