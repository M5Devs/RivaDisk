// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

/** Immutable volume information returned by the native backend. */
public final class NativeVolume {
    @NonNull public final String id;
    @NonNull public final String label;
    @NonNull public final String mountPoint;
    @NonNull public final String fileSystem;
    @NonNull public final String device;
    public final long totalBytes;
    public final long freeBytes;
    public final long availableBytes;
    public final boolean removable;
    public final boolean rootVolume;

    public NativeVolume(@NonNull String id, @NonNull String label, @NonNull String mountPoint,
                        @NonNull String fileSystem, @NonNull String device, long totalBytes,
                        long freeBytes, long availableBytes, boolean removable,
                        boolean rootVolume) {
        this.id = id;
        this.label = label;
        this.mountPoint = mountPoint;
        this.fileSystem = fileSystem;
        this.device = device;
        this.totalBytes = totalBytes;
        this.freeBytes = freeBytes;
        this.availableBytes = availableBytes;
        this.removable = removable;
        this.rootVolume = rootVolume;
    }
}
