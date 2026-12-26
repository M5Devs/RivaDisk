// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk;

import androidx.annotation.NonNull;

/** A content-identical group from core/DuplicateFinder. */
public final class NativeDuplicateGroup {
    @NonNull public final String id;
    @NonNull public final String fingerprint;
    public final long bytesPerFile;
    public final long fileCount;
    public final long reclaimableBytes;
    @NonNull public final NativeDuplicateFile[] entries;

    public NativeDuplicateGroup(@NonNull String id, @NonNull String fingerprint, long bytesPerFile,
                                long fileCount, long reclaimableBytes,
                                @NonNull NativeDuplicateFile[] entries) {
        this.id = id;
        this.fingerprint = fingerprint;
        this.bytesPerFile = bytesPerFile;
        this.fileCount = fileCount;
        this.reclaimableBytes = reclaimableBytes;
        this.entries = entries;
    }
}
