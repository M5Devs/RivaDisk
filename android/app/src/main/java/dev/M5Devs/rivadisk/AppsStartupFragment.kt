// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import android.app.AlertDialog
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Bundle
import android.view.View
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.ListView
import android.widget.TextView
import androidx.fragment.app.Fragment
import androidx.lifecycle.lifecycleScope
import java.io.File
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

class AppsStartupFragment : Fragment(R.layout.fragment_apps_startup) {
    private data class AppRow(
        val label: String,
        val packageName: String,
        val version: String,
        val apkBytes: Long,
        val system: Boolean
    )

    private lateinit var status: TextView
    private lateinit var adapter: ArrayAdapter<String>
    private val rows = mutableListOf<AppRow>()

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        status = view.findViewById(R.id.status)
        adapter = ArrayAdapter(requireContext(), android.R.layout.simple_list_item_1,
            mutableListOf<String>())
        val list = view.findViewById<ListView>(R.id.apps_list)
        list.adapter = adapter
        list.setOnItemClickListener { _, _, position, _ ->
            rows.getOrNull(position)?.let(::showApp)
        }
        view.findViewById<Button>(R.id.boot_button).setOnClickListener { showBootReceivers() }

        lifecycleScope.launch {
            val loaded = withContext(Dispatchers.IO) { loadApps() }
            if (!isAdded) return@launch
            rows.clear()
            rows.addAll(loaded)
            adapter.clear()
            adapter.addAll(rows.map {
                "${it.label}\n${it.packageName} · ${formatByteCount(it.apkBytes)}"
            })
            status.text = if (rows.isEmpty()) {
                getString(R.string.apps_empty)
            } else {
                "${rows.size} launchable apps"
            }
        }
    }

    private fun loadApps(): List<AppRow> {
        val manager = requireContext().packageManager
        val result = mutableListOf<AppRow>()
        val seen = mutableSetOf<String>()
        for (info in manager.getInstalledPackages(0)) {
            val app = info.applicationInfo ?: continue
            if (!seen.add(info.packageName)) continue
            if (manager.getLaunchIntentForPackage(info.packageName) == null) continue
            val source = app.publicSourceDir ?: app.sourceDir
            if (source == null) continue
            val apk = File(source)
            result.add(AppRow(
                label = manager.getApplicationLabel(app).toString(),
                packageName = info.packageName,
                version = info.versionName ?: "",
                apkBytes = apk.length(),
                system = (app.flags and android.content.pm.ApplicationInfo.FLAG_SYSTEM) != 0
            ))
        }
        return result.sortedWith(compareBy(String.CASE_INSENSITIVE_ORDER) { it.label })
    }

    private fun showApp(app: AppRow) {
        AlertDialog.Builder(requireContext())
            .setTitle(app.label)
            .setMessage(
                "${app.packageName}\nVersion ${app.version.ifEmpty { "unknown" }}\n" +
                    "APK ${formatByteCount(app.apkBytes)}\n" +
                    if (app.system) "System app" else "User app"
            )
            .setPositiveButton(R.string.close, null)
            .show()
    }

    private fun showBootReceivers() {
        status.setText(R.string.apps_loading)
        lifecycleScope.launch {
            val receivers = withContext(Dispatchers.IO) {
                val manager = requireContext().packageManager
                val intent = Intent(Intent.ACTION_BOOT_COMPLETED)
                manager.queryBroadcastReceivers(intent, PackageManager.GET_RECEIVERS)
                    .mapNotNull { it.activityInfo?.packageName }
                    .distinct()
                    .sorted()
            }
            if (!isAdded) return@launch
            status.text = if (receivers.isEmpty()) {
                getString(R.string.startup_empty)
            } else {
                getString(R.string.startup_hint)
            }
            if (receivers.isEmpty()) return@launch
            AlertDialog.Builder(requireContext())
                .setTitle(R.string.startup_title)
                .setMessage(receivers.joinToString("\n"))
                .setPositiveButton(R.string.close, null)
                .show()
        }
    }
}
