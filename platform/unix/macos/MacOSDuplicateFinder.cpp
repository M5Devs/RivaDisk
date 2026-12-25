// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/macos/MacOSDuplicateFinder.hpp"

namespace rivadisk::macos {

std::string_view MacOSDuplicateFinder::backendName() const noexcept {
    return "macos/duplicates";
}

DuplicateScanResult MacOSDuplicateFinder::scan(const DuplicateScanOptions& options,
                           const ProgressCallback& progress) {
    return m_finder.scan(options, progress);
}

void MacOSDuplicateFinder::requestCancel() {
    m_finder.requestCancel();
}

}  // namespace rivadisk
