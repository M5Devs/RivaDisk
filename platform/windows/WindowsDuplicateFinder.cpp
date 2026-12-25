// RivaDisk - GPLv3 - see LICENSE

#include "platform/windows/WindowsDuplicateFinder.hpp"

namespace rivadisk::windows {

std::string_view WindowsDuplicateFinder::backendName() const noexcept {
    return "win32/duplicates";
}

DuplicateScanResult WindowsDuplicateFinder::scan(const DuplicateScanOptions& options,
                             const ProgressCallback& progress) {
    return m_finder.scan(options, progress);
}

void WindowsDuplicateFinder::requestCancel() {
    m_finder.requestCancel();
}

}  // namespace rivadisk
