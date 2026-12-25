// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/linux/LinuxDuplicateFinder.hpp"

namespace rivadisk::linux {

std::string_view LinuxDuplicateFinder::backendName() const noexcept {
    return "unix/duplicates";
}

DuplicateScanResult LinuxDuplicateFinder::scan(const DuplicateScanOptions& options,
                           const ProgressCallback& progress) {
    return m_finder.scan(options, progress);
}

void LinuxDuplicateFinder::requestCancel() {
    m_finder.requestCancel();
}

}  // namespace rivadisk
