// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import android.app.AlertDialog
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.TextView
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.recyclerview.widget.DiffUtil
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.ListAdapter
import androidx.recyclerview.widget.RecyclerView

class LargeFilesFragment : Fragment() {
    private val viewModel: ScanViewModel by activityViewModels()
    private lateinit var adapter: LargeFileAdapter
    private lateinit var status: TextView
    private var loadedHandle: Long = 0L

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?,
                              savedInstanceState: Bundle?): View {
        return inflater.inflate(R.layout.fragment_large_files, container, false)
    }

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        status = view.findViewById(R.id.status)
        adapter = LargeFileAdapter { showDetails(it) }
        val list = view.findViewById<RecyclerView>(R.id.list)
        list.layoutManager = LinearLayoutManager(requireContext())
        list.adapter = adapter
        view.findViewById<Button>(R.id.refresh_button).setOnClickListener {
            if (viewModel.currentHandle == 0L) {
                status.setText(R.string.large_empty)
            } else {
                viewModel.loadLargeFiles()
            }
        }

        viewModel.state.observe(viewLifecycleOwner) { state ->
            val summary = state.summary
            if (summary != null && summary.handle != loadedHandle && summary.handle != 0L) {
                loadedHandle = summary.handle
                viewModel.loadLargeFiles()
            }
            adapter.submitList(state.largeFiles)
            when {
                state.largeFilesLoading -> status.setText(R.string.scanning)
                !state.largeFilesError.isNullOrBlank() -> status.text = state.largeFilesError
                state.largeFiles.isEmpty() -> status.setText(R.string.large_empty)
                else -> status.text = "${state.largeFiles.size} files, largest first"
            }
        }
    }

    private fun showDetails(file: NativeLargeFile) {
        val message = "${file.path}\n\n" +
                "${formatByteCount(file.sizeBytes)} logical\n" +
                "${formatByteCount(file.allocatedBytes)} on disk\n" +
                "Category: ${file.category}"
        AlertDialog.Builder(requireContext())
            .setTitle(R.string.file_details)
            .setMessage(message)
            .setPositiveButton(R.string.close, null)
            .show()
    }
}

private class LargeFileAdapter(
    private val onClick: (NativeLargeFile) -> Unit
) : ListAdapter<NativeLargeFile, LargeFileAdapter.Holder>(Diff) {

    class Holder(view: View) : RecyclerView.ViewHolder(view) {
        val name: TextView = view.findViewById(R.id.name)
        val meta: TextView = view.findViewById(R.id.meta)
        val path: TextView = view.findViewById(R.id.path)
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Holder {
        val view = LayoutInflater.from(parent.context)
            .inflate(R.layout.item_large_file, parent, false)
        return Holder(view)
    }

    override fun onBindViewHolder(holder: Holder, position: Int) {
        val file = getItem(position)
        holder.name.text = file.name
        holder.meta.text = "${formatByteCount(file.sizeBytes)} · ${file.category}"
        holder.path.text = file.path
        holder.itemView.setOnClickListener { onClick(file) }
    }

    private object Diff : DiffUtil.ItemCallback<NativeLargeFile>() {
        override fun areItemsTheSame(oldItem: NativeLargeFile, newItem: NativeLargeFile): Boolean =
            oldItem.path == newItem.path

        override fun areContentsTheSame(oldItem: NativeLargeFile,
                                        newItem: NativeLargeFile): Boolean =
            oldItem.path == newItem.path && oldItem.sizeBytes == newItem.sizeBytes &&
                    oldItem.allocatedBytes == newItem.allocatedBytes
    }
}
