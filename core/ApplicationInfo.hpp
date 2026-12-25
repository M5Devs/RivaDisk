// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <string_view>

#ifndef RIVADISK_VERSION
#define RIVADISK_VERSION "0.1.0"
#endif

namespace rivadisk {

inline constexpr std::string_view kApplicationName = "RivaDisk";
inline constexpr std::string_view kApplicationVersion = RIVADISK_VERSION;
inline constexpr std::string_view kApplicationLicense = "GPL-3.0-or-later";
inline constexpr std::string_view kUpstreamProject = "MangoDisk";
inline constexpr std::string_view kUpstreamUrl = "https://github.com/harry0703/MangoDisk";

}  // namespace rivadisk
