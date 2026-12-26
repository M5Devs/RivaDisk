// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk;

import androidx.annotation.NonNull;

/** A cache or temporary directory that the native cleaner can reclaim. */
public final class NativeCleanupTarget {
    public final String path;
    public final String label;
    public final String category;
    public final long bytes;
    public final long fileCount;
    public final boolean recommended;

    public NativeCleanupTarget(@NonNull String path, @NonNull String label,
                               @NonNull String category, long bytes, long fileCount,
                               boolean recommended) {
        this.path = path;
        this.label = label;
        this.category = category;
        this.bytes = bytes;
        this.fileCount = fileCount;
        this.recommended = recommended;
    }
}
