// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import android.app.AlertDialog
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.ProgressBar
import android.widget.TextView
import android.widget.Toast
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import java.io.File

class DuplicatesFragment : Fragment() {
    private val viewModel: ScanViewModel by activityViewModels()
    private lateinit var adapter: DuplicateAdapter
    private lateinit var status: TextView
    private lateinit var progress: ProgressBar
    private lateinit var findButton: Button
    private lateinit var smartButton: Button
    private lateinit var deleteButton: Button
    private var shownGroupsKey: String = ""

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?,
                              savedInstanceState: Bundle?): View {
        return inflater.inflate(R.layout.fragment_duplicates, container, false)
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        status = view.findViewById(R.id.status)
        progress = view.findViewById(R.id.progress)
        findButton = view.findViewById(R.id.find_button)
        smartButton = view.findViewById(R.id.smart_button)
        deleteButton = view.findViewById(R.id.delete_button)
        val rootTitle = view.findViewById<TextView>(R.id.root)
        adapter = DuplicateAdapter { updateDeleteButton() }
        val list = view.findViewById<RecyclerView>(R.id.list)
        list.layoutManager = LinearLayoutManager(requireContext())
        list.adapter = adapter

        findButton.setOnClickListener {
            if (viewModel.currentHandle == 0L) {
                Toast.makeText(requireContext(), R.string.no_scan, Toast.LENGTH_SHORT).show()
            } else {
                shownGroupsKey = ""
                adapter.setGroups(emptyList())
                viewModel.findDuplicates()
            }
        }
        smartButton.setOnClickListener {
            adapter.smartSelect()
            status.text = "Smart select keeps one copy per group."
            updateDeleteButton()
        }
        deleteButton.setOnClickListener { confirmDeletion() }

        viewModel.state.observe(viewLifecycleOwner) { state ->
            val summary = state.summary
            rootTitle.text = if (summary != null) {
                "Duplicates under ${summary.rootPath}"
            } else {
                getString(R.string.duplicates_title)
            }
            progress.visibility = if (state.duplicatesRunning) View.VISIBLE else View.GONE
            findButton.isEnabled = !state.duplicatesRunning && summary != null
            val groupsKey = state.duplicateGroups.joinToString("|") { it.id }
            if (!state.duplicatesRunning && groupsKey != shownGroupsKey) {
                shownGroupsKey = groupsKey
                adapter.setGroups(state.duplicateGroups)
            }
            status.text = when {
                state.duplicateError != null -> state.duplicateError
                state.duplicatesRunning -> getString(R.string.duplicate_scan) + "  " +
                        formatByteCount(state.duplicateBytesScanned)
                summary == null -> getString(R.string.no_scan)
                state.duplicateGroups.isEmpty() -> getString(R.string.duplicate_empty)
                else -> {
                    val reclaimable = state.duplicateGroups.sumOf { it.reclaimableBytes }
                    "${state.duplicateGroups.size} groups · " +
                            "${formatByteCount(reclaimable)} reclaimable"
                }
            }
            updateDeleteButton()
        }
    }

    private fun updateDeleteButton() {
        deleteButton.isEnabled = adapter.groups.isNotEmpty() &&
                adapter.selectedPaths().isNotEmpty()
        smartButton.isEnabled = adapter.groups.isNotEmpty()
    }

    private fun confirmDeletion() {
        val selected = adapter.selectedPaths()
        if (selected.isEmpty()) {
            Toast.makeText(requireContext(), R.string.no_duplicates_selected,
                Toast.LENGTH_SHORT).show()
            return
        }
        // Never let a group lose every copy, even if the user checks all boxes.
        val allCopiesSelected = adapter.groups.any { group ->
            group.entries.isNotEmpty() && group.entries.all { it.path in selected }
        }
        if (allCopiesSelected) {
            Toast.makeText(requireContext(), R.string.delete_all_blocked,
                Toast.LENGTH_LONG).show()
            return
        }
        val bytes = adapter.selectionBytes()
        AlertDialog.Builder(requireContext())
            .setTitle(R.string.delete_confirm_title)
            .setMessage(getString(R.string.delete_confirm_message, selected.size,
                formatByteCount(bytes)))
            .setNegativeButton(R.string.cancel, null)
            .setPositiveButton(R.string.delete) { _, _ -> deleteFiles(selected) }
            .show()
    }

    private fun deleteFiles(selected: Set<String>) {
        var failed = 0
        for (path in selected) {
            if (!File(path).delete()) failed++
        }
        if (failed > 0) {
            Toast.makeText(requireContext(), getString(R.string.delete_some_failed, failed),
                Toast.LENGTH_LONG).show()
        }
        shownGroupsKey = ""
        adapter.setGroups(emptyList())
        viewModel.findDuplicates()
    }
}
