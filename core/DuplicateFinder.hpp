// RivaDisk - GPLv3 - see LICENSE
// Three-stage duplicate pipeline shared by every platform:
// exact size -> 8 KiB partial hash -> full streaming hash + byte check.

#pragma once

#include <atomic>
#include <string_view>

#include "core/IDuplicateFinder.hpp"

namespace rivadisk {

class DuplicateFinder final : public IDuplicateFinder {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;

    DuplicateScanResult scan(const DuplicateScanOptions& options,
                             const ProgressCallback& progress = {}) override;

    void requestCancel() override;

private:
    std::atomic_bool m_cancelled{false};
};

/// Marks exactly one entry in every group as the keeper. The helper can never
/// produce a group with zero keepers, which is the core deletion invariant.
void applySmartSelection(DuplicateGroup& group, DuplicateKeepStrategy strategy);

/// Returns false when deleting `selected` would remove every copy in `group`.
[[nodiscard]] bool hasRemainingCopy(const DuplicateGroup& group,
                                    const std::vector<std::filesystem::path>& selected);

[[nodiscard]] std::string duplicateFingerprintHex(std::uint64_t hash);

}  // namespace rivadisk
