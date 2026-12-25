// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <QString>

namespace rivadisk::ui {

/// Neutral dark palette in the spirit of MangoDisk: quiet chrome, one blue
/// accent, large cards. Kept in one string so a light theme can be added later.
[[nodiscard]] QString applicationStyleSheet();

}  // namespace rivadisk::ui
