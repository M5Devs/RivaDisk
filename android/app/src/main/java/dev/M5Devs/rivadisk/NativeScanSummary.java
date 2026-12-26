// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk;

import androidx.annotation.NonNull;

/** Result metadata for a native scan. The handle owns the tree until released. */
public final class NativeScanSummary {
    public final long handle;
    public final boolean ok;
    public final boolean cancelled;
    public final boolean truncated;
    @NonNull public final String rootPath;
    public final long totalBytes;
    public final long allocatedBytes;
    public final long entriesVisited;
    public final long directoriesVisited;
    public final long elapsedMs;
    public final long permissionDenied;
    public final long readErrors;
    public final long excluded;
    public final long linksAndMounts;
    public final long otherOmissions;
    @NonNull public final String errorCode;
    @NonNull public final String errorMessage;
    @NonNull public final String backendName;

    public NativeScanSummary(long handle, boolean ok, boolean cancelled, boolean truncated,
                             @NonNull String rootPath, long totalBytes, long allocatedBytes,
                             long entriesVisited, long directoriesVisited, long elapsedMs,
                             long permissionDenied, long readErrors, long excluded,
                             long linksAndMounts, long otherOmissions, @NonNull String errorCode,
                             @NonNull String errorMessage, @NonNull String backendName) {
        this.handle = handle;
        this.ok = ok;
        this.cancelled = cancelled;
        this.truncated = truncated;
        this.rootPath = rootPath;
        this.totalBytes = totalBytes;
        this.allocatedBytes = allocatedBytes;
        this.entriesVisited = entriesVisited;
        this.directoriesVisited = directoriesVisited;
        this.elapsedMs = elapsedMs;
        this.permissionDenied = permissionDenied;
        this.readErrors = readErrors;
        this.excluded = excluded;
        this.linksAndMounts = linksAndMounts;
        this.otherOmissions = otherOmissions;
        this.errorCode = errorCode;
        this.errorMessage = errorMessage;
        this.backendName = backendName;
    }
}
