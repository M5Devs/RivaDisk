// RivaDisk - GPLv3 - see LICENSE
// Presentation helpers that must behave identically in the GUI, the CLI and
// exported reports (binary units, stable rounding).

#pragma once

#include <string>
#include <string_view>

#include "core/Types.hpp"

namespace rivadisk {

/// 1024-based formatting: "0 B", "999 B", "1.2 KiB", "3.4 GiB".
/// Uses one suffix past bytes up to EiB; never returns an empty string.
std::string formatByteCount(ByteCount bytes, int precision = 1);

/// Compact percentage ("12.4%"); returns "-" when total is zero.
std::string formatPercent(ByteCount part, ByteCount total, int precision = 1);

std::string_view fileKindName(FileKind kind) noexcept;
std::string_view scanPhaseName(ScanPhase phase) noexcept;

}  // namespace rivadisk
