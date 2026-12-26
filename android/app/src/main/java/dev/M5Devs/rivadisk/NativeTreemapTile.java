// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk;

import androidx.annotation.NonNull;

/** One direct child of the currently zoomed treemap folder. */
public final class NativeTreemapTile {
    @NonNull public final String path;
    @NonNull public final String name;
    public final boolean directory;
    public final long sizeBytes;
    public final long allocatedBytes;
    public final long fileCount;
    public final double x;
    public final double y;
    public final double width;
    public final double height;

    public NativeTreemapTile(@NonNull String path, @NonNull String name, boolean directory,
                             long sizeBytes, long allocatedBytes, long fileCount, double x,
                             double y, double width, double height) {
        this.path = path;
        this.name = name;
        this.directory = directory;
        this.sizeBytes = sizeBytes;
        this.allocatedBytes = allocatedBytes;
        this.fileCount = fileCount;
        this.x = x;
        this.y = y;
        this.width = width;
        this.height = height;
    }
}
