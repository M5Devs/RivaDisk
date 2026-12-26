// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk;

import androidx.annotation.NonNull;

/** A row from core/LargeFiles. */
public final class NativeLargeFile {
    @NonNull public final String path;
    @NonNull public final String name;
    public final long sizeBytes;
    public final long allocatedBytes;
    public final long modifiedAtUnixNs;
    @NonNull public final String category;

    public NativeLargeFile(@NonNull String path, @NonNull String name, long sizeBytes,
                           long allocatedBytes, long modifiedAtUnixNs, @NonNull String category) {
        this.path = path;
        this.name = name;
        this.sizeBytes = sizeBytes;
        this.allocatedBytes = allocatedBytes;
        this.modifiedAtUnixNs = modifiedAtUnixNs;
        this.category = category;
    }
}
