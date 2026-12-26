// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

/**
 * Stable JNI seam. All heavy work stays in the Qt-free C++ core and Linux
 * scanner; Java/Kotlin only renders results and applies confirmed deletions.
 */
public final class RivaNativeBridge {
    static {
        System.loadLibrary("rivadisk_jni");
    }

    private RivaNativeBridge() {}

    public interface ScanProgressCallback {
        void onScanProgress(long entriesVisited, long bytesDiscovered, @Nullable String currentPath,
                            float fraction);
    }

    public interface DuplicateProgressCallback {
        void onDuplicateProgress(long filesScanned, long bytesDiscovered,
                                 @Nullable String currentPath, float fraction);
    }

    @NonNull
    public static native NativeVolume[] nativeListVolumes();

    @NonNull
    public static native NativeScanSummary nativeScanPath(@NonNull String path,
                                                         @Nullable ScanProgressCallback callback);

    public static native void nativeCancelScan();

    @NonNull
    public static native NativeTreemapTile[] nativeGetTreemapRects(long handle,
                                                                  @Nullable String parentPath,
                                                                  int width, int height);

    @NonNull
    public static native NativeLargeFile[] nativeGetLargeFiles(long handle, int maxResults,
                                                               long minSize);

    @NonNull
    public static native NativeDuplicateGroup[] nativeFindDuplicates(
            @NonNull String[] roots, long minSize, @Nullable DuplicateProgressCallback callback);

    public static native void nativeReleaseScan(long handle);

    @Nullable
    public static native NativeCleanupTarget[] nativeFindJunk(@NonNull String[] roots);

    /** Returns [deletedFileCount, reclaimedBytes]. */
    @NonNull
    public static native long[] nativeDeletePaths(@NonNull String[] paths);

    public static native String nativeBackendName();
}
