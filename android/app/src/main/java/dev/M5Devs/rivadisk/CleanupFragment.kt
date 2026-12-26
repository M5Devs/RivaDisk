// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import android.app.AlertDialog
import android.os.Build
import android.os.Bundle
import android.os.Environment
import android.view.View
import android.widget.Button
import android.widget.CheckBox
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.content.ContextCompat
import androidx.fragment.app.Fragment
import androidx.lifecycle.lifecycleScope
import java.io.File
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

class CleanupFragment : Fragment(R.layout.fragment_cleanup) {
    private lateinit var status: TextView
    private lateinit var targetList: LinearLayout
    private lateinit var deleteButton: Button
    private val selections = linkedMapOf<NativeCleanupTarget, CheckBox>()

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        status = view.findViewById(R.id.status)
        targetList = view.findViewById(R.id.target_list)
        deleteButton = view.findViewById(R.id.delete_button)
        view.findViewById<Button>(R.id.refresh_button).setOnClickListener { scan() }
        deleteButton.setOnClickListener { confirmDelete() }
        scan()
    }

    private fun cacheRoots(): List<String> {
        val context = requireContext()
        val roots = linkedSetOf<File>()
        context.cacheDir?.let(roots::add)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.LOLLIPOP) {
            context.codeCacheDir?.let(roots::add)
        }
        context.externalCacheDir?.let(roots::add)
        if (StoragePermissionHelper.hasStorageAccess(context)) {
            val dataRoot = File(Environment.getExternalStorageDirectory(), "Android/data")
            dataRoot.listFiles()?.asSequence()
                ?.filter { it.isDirectory }
                ?.take(200)
                ?.forEach { appDir -> File(appDir, "cache").let { if (it.isDirectory) roots.add(it) } }
        }
        return roots.filter { it.isDirectory || it.isFile }.map { it.absolutePath }
    }

    private fun scan() {
        selections.clear()
        targetList.removeAllViews()
        deleteButton.isEnabled = false
        status.setText(R.string.cleanup_scanning)
        val roots = cacheRoots()
        if (roots.isEmpty()) {
            status.setText(R.string.cleanup_empty)
            return
        }
        lifecycleScope.launch {
            val found = withContext(Dispatchers.IO) {
                RivaNativeBridge.nativeFindJunk(roots.toTypedArray()) ?: emptyArray()
            }
            if (!isAdded) return@launch
            render(found)
        }
    }

    private fun render(targets: Array<NativeCleanupTarget>) {
        targetList.removeAllViews()
        selections.clear()
        if (targets.isEmpty()) {
            status.setText(R.string.cleanup_empty)
            return
        }
        var total = 0L
        for (target in targets.sortedByDescending { it.bytes }) {
            total += target.bytes
            val row = LinearLayout(requireContext()).apply {
                orientation = LinearLayout.VERTICAL
                setPadding(0, 10, 0, 10)
            }
            val check = CheckBox(requireContext()).apply {
                text = "${target.label} · ${formatByteCount(target.bytes)}"
                isChecked = target.recommended
                setTextColor(ContextCompat.getColor(requireContext(), R.color.riva_text))
                setOnCheckedChangeListener { _, _ -> updateDeleteButton() }
            }
            val detail = TextView(requireContext()).apply {
                text = "${target.fileCount} files\n${target.path}"
                textSize = 12f
                setTextColor(ContextCompat.getColor(requireContext(), R.color.riva_text_muted))
            }
            row.addView(check)
            row.addView(detail)
            targetList.addView(row)
            selections[target] = check
        }
        status.text = "${targets.size} cache locations · ${formatByteCount(total)} reclaimable"
        updateDeleteButton()
    }

    private fun updateDeleteButton() {
        deleteButton.isEnabled = selections.any { it.value.isChecked }
    }

    private fun confirmDelete() {
        val selected = selections.filterValues { it.isChecked }.keys.toList()
        if (selected.isEmpty()) {
            status.setText(R.string.cleanup_nothing_selected)
            return
        }
        val bytes = selected.sumOf { it.bytes }
        AlertDialog.Builder(requireContext())
            .setTitle(R.string.cleanup_confirm_title)
            .setMessage(getString(R.string.cleanup_confirm_message, formatByteCount(bytes)))
            .setNegativeButton(android.R.string.cancel, null)
            .setPositiveButton(R.string.delete) { _, _ -> deleteSelected(selected) }
            .show()
    }

    private fun deleteSelected(targets: List<NativeCleanupTarget>) {
        status.setText(R.string.cleanup_deleting)
        deleteButton.isEnabled = false
        lifecycleScope.launch {
            val result = withContext(Dispatchers.IO) {
                RivaNativeBridge.nativeDeletePaths(targets.map { it.path }.toTypedArray())
            }
            if (!isAdded) return@launch
            status.text = getString(
                R.string.cleanup_deleted,
                result.getOrElse(0) { 0L },
                formatByteCount(result.getOrElse(1) { 0L })
            )
            scan()
        }
    }
}
