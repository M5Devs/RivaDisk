// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk;

import androidx.annotation.NonNull;

/** One member of a native duplicate group. */
public final class NativeDuplicateFile {
    @NonNull public final String path;
    @NonNull public final String name;
    public final long bytes;
    public final long allocatedBytes;
    public final long modifiedAtUnixNs;
    public final boolean keepRecommended;

    public NativeDuplicateFile(@NonNull String path, @NonNull String name, long bytes,
                               long allocatedBytes, long modifiedAtUnixNs,
                               boolean keepRecommended) {
        this.path = path;
        this.name = name;
        this.bytes = bytes;
        this.allocatedBytes = allocatedBytes;
        this.modifiedAtUnixNs = modifiedAtUnixNs;
        this.keepRecommended = keepRecommended;
    }
}
