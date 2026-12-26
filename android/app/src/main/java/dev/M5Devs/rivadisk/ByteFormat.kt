// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import java.util.Locale

fun formatByteCount(bytes: Long): String {
    if (bytes < 1024L) return "$bytes B"
    var value = bytes.toDouble()
    val units = arrayOf("B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB")
    var unit = 0
    while (value >= 1024.0 && unit < units.lastIndex) {
        value /= 1024.0
        unit++
    }
    return String.format(Locale.US, "%.1f %s", value, units[unit])
}
