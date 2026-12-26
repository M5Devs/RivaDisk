// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import android.app.AlertDialog
import android.os.Bundle
import android.os.Environment
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.AdapterView
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.EditText
import android.widget.ProgressBar
import android.widget.Spinner
import android.widget.TextView
import android.widget.Toast
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels

class SpaceAnalysisFragment : Fragment(), TreemapCanvasView.Listener {
    private val viewModel: ScanViewModel by activityViewModels()
    private lateinit var volumeSpinner: Spinner
    private lateinit var pathEdit: EditText
    private lateinit var status: TextView
    private lateinit var progress: ProgressBar
    private lateinit var scanButton: Button
    private lateinit var cancelButton: Button
    private lateinit var upButton: Button
    private lateinit var grantButton: Button
    private lateinit var treemap: TreemapCanvasView
    private var volumes: List<NativeVolume> = emptyList()
    private var shownHandle: Long = 0L

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?,
                              savedInstanceState: Bundle?): View {
        return inflater.inflate(R.layout.fragment_space, container, false)
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        volumeSpinner = view.findViewById(R.id.volume_spinner)
        pathEdit = view.findViewById(R.id.path_edit)
        status = view.findViewById(R.id.status)
        progress = view.findViewById(R.id.progress)
        scanButton = view.findViewById(R.id.scan_button)
        cancelButton = view.findViewById(R.id.cancel_button)
        upButton = view.findViewById(R.id.up_button)
        grantButton = view.findViewById(R.id.grant_access_button)
        treemap = view.findViewById(R.id.treemap)
        treemap.listener = this

        loadVolumes()
        scanButton.setOnClickListener { startScan() }
        cancelButton.setOnClickListener { viewModel.cancel() }
        upButton.setOnClickListener {
            if (!treemap.goUp()) {
                Toast.makeText(requireContext(), R.string.no_scan, Toast.LENGTH_SHORT).show()
            }
        }
        grantButton.setOnClickListener {
            StoragePermissionHelper.requestStorageAccess(requireActivity())
        }

        viewModel.state.observe(viewLifecycleOwner) { state ->
            progress.visibility = if (state.scanning) View.VISIBLE else View.GONE
            scanButton.isEnabled = !state.scanning
            cancelButton.isEnabled = state.scanning
            if (state.error != null) {
                status.text = state.error
            } else if (state.scanning) {
                val path = state.currentPath?.let { shorten(it) } ?: ""
                status.text = getString(R.string.scanning) + "  " +
                        formatByteCount(state.bytesDiscovered) + "  " + path
            } else {
                val summary = state.summary
                if (summary != null) {
                    status.text = summaryText(summary)
                    if (summary.handle != shownHandle && summary.handle != 0L) {
                        shownHandle = summary.handle
                        treemap.setSession(summary.handle, summary.rootPath)
                    }
                } else {
                    status.text = getString(R.string.idle)
                }
            }
            updatePermissionUi()
        }
    }

    override fun onResume() {
        super.onResume()
        updatePermissionUi()
    }

    private fun updatePermissionUi() {
        val granted = StoragePermissionHelper.hasStorageAccess(requireContext())
        grantButton.visibility = if (granted) View.GONE else View.VISIBLE
    }

    private fun loadVolumes() {
        volumes = runCatching { RivaNativeBridge.nativeListVolumes().toList() }
            .getOrElse { emptyList() }
        val labels = volumes.map { volume ->
            "${volume.label}  (${volume.mountPoint})  ${formatByteCount(volume.availableBytes)} free"
        }.toMutableList()
        if (labels.isEmpty()) {
            labels.add(Environment.getExternalStorageDirectory()?.absolutePath ?: "/")
        }
        val adapter = ArrayAdapter(requireContext(), android.R.layout.simple_spinner_item, labels)
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item)
        volumeSpinner.adapter = adapter
        volumeSpinner.onItemSelectedListener = object : AdapterView.OnItemSelectedListener {
            override fun onItemSelected(parent: AdapterView<*>?, view: View?, position: Int,
                                        id: Long) {
                if (position in volumes.indices) pathEdit.setText(volumes[position].mountPoint)
            }

            override fun onNothingSelected(parent: AdapterView<*>?) = Unit
        }
        if (volumes.isEmpty()) {
            pathEdit.setText(labels.first())
        }
    }

    private fun startScan() {
        if (!StoragePermissionHelper.hasStorageAccess(requireContext())) {
            Toast.makeText(requireContext(), R.string.storage_access_needed,
                Toast.LENGTH_LONG).show()
            StoragePermissionHelper.requestStorageAccess(requireActivity())
            return
        }
        val path = pathEdit.text.toString().trim()
        if (path.isEmpty()) {
            Toast.makeText(requireContext(), R.string.path_hint, Toast.LENGTH_SHORT).show()
            return
        }
        shownHandle = 0L
        treemap.clear()
        viewModel.scan(path)
    }

    private fun summaryText(summary: NativeScanSummary): String {
        if (!summary.ok && summary.errorMessage.isNotBlank()) {
            return "${summary.errorCode}: ${summary.errorMessage}"
        }
        return "Scanned ${summary.rootPath}\n" +
                "${summary.entriesVisited} entries · ${summary.directoriesVisited} folders · " +
                "${formatByteCount(summary.allocatedBytes)} on disk · " +
                "${summary.elapsedMs} ms" +
                if (summary.otherOmissions + summary.permissionDenied + summary.readErrors > 0) {
                    "\nOmitted ${summary.permissionDenied + summary.readErrors + summary.excluded +
                        summary.linksAndMounts + summary.otherOmissions} unreadable entries"
                } else ""
    }

    private fun shorten(path: String): String =
        if (path.length <= 90) path else "…" + path.takeLast(89)

    override fun onDirectoryZoom(path: String) {
        status.text = "Zoomed to $path"
    }

    override fun onFileSelected(tile: NativeTreemapTile) {
        showDetails(tile)
    }

    override fun onFileLongPressed(tile: NativeTreemapTile) {
        showDetails(tile)
    }

    private fun showDetails(tile: NativeTreemapTile) {
        val message = "${tile.path}\n\n${formatByteCount(tile.allocatedBytes)} on disk\n" +
                "${formatByteCount(tile.sizeBytes)} logical size" +
                if (tile.directory) "\n${tile.fileCount} files" else ""
        AlertDialog.Builder(requireContext())
            .setTitle(if (tile.directory) "Folder details" else getString(R.string.file_details))
            .setMessage(message)
            .setPositiveButton(R.string.close, null)
            .show()
    }
}
