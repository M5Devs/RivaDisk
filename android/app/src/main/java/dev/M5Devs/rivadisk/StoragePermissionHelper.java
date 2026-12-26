// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.Settings;

import androidx.annotation.NonNull;
import androidx.core.app.ActivityCompat;
import androidx.core.content.ContextCompat;

/**
 * Storage access rules for the whole KitKat-to-Android-15 range.
 *
 * <p>API 19-22: install-time manifest grants provide direct filesystem access.
 * API 23-29: request READ (and WRITE through API 28) at runtime.
 * API 30+: arbitrary filesystem traversal requires the special
 * MANAGE_EXTERNAL_STORAGE app-access grant; media-only permissions are not
 * enough for a disk analyzer.</p>
 */
public final class StoragePermissionHelper {
    public static final int REQUEST_STORAGE_PERMISSION = 1901;

    private StoragePermissionHelper() {}

    public static boolean hasStorageAccess(@NonNull Context context) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            return Environment.isExternalStorageManager();
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            final boolean read = ContextCompat.checkSelfPermission(
                    context, Manifest.permission.READ_EXTERNAL_STORAGE)
                    == PackageManager.PERMISSION_GRANTED;
            if (Build.VERSION.SDK_INT <= Build.VERSION_CODES.P) {
                final boolean write = ContextCompat.checkSelfPermission(
                        context, Manifest.permission.WRITE_EXTERNAL_STORAGE)
                        == PackageManager.PERMISSION_GRANTED;
                return read && write;
            }
            return read;
        }
        // KitKat and Lollipop have install-time grants. If external storage is
        // absent, the app can still deliberately scan the readable root.
        return true;
    }

    public static boolean needsStorageAccess(@NonNull Context context) {
        return !hasStorageAccess(context);
    }

    /**
     * Launches the right system flow. API 30+ opens the per-app All files
     * access page; older versions either show the runtime prompt or do
     * nothing because the permission was granted at install time.
     */
    public static void requestStorageAccess(@NonNull Activity activity) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            if (Environment.isExternalStorageManager()) {
                return;
            }
            final Intent appIntent = new Intent(
                    Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                    Uri.parse("package:" + activity.getPackageName()));
            try {
                activity.startActivity(appIntent);
                return;
            } catch (Exception ignored) {
                // Some OEMs only expose the global list.
            }
            try {
                activity.startActivity(new Intent(
                        Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            } catch (Exception ignored) {
                // Nothing else we can do without a settings activity.
            }
            return;
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            final boolean needsWrite = Build.VERSION.SDK_INT <= Build.VERSION_CODES.P;
            if (needsWrite) {
                ActivityCompat.requestPermissions(activity, new String[]{
                        Manifest.permission.READ_EXTERNAL_STORAGE,
                        Manifest.permission.WRITE_EXTERNAL_STORAGE
                }, REQUEST_STORAGE_PERMISSION);
            } else {
                ActivityCompat.requestPermissions(activity, new String[]{
                        Manifest.permission.READ_EXTERNAL_STORAGE
                }, REQUEST_STORAGE_PERMISSION);
            }
        }
    }

    @NonNull
    public static String describe(@NonNull Context context) {
        if (hasStorageAccess(context)) {
            return "Storage access granted";
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            return "Grant All files access to scan shared storage";
        }
        return "Grant storage permission to scan shared storage";
    }
}
