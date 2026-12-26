// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.CheckBox
import android.widget.TextView
import androidx.recyclerview.widget.RecyclerView

/** Flat RecyclerView adapter: one header per group, then its file rows. */
class DuplicateAdapter(
    private val onSelectionChanged: () -> Unit
) : RecyclerView.Adapter<RecyclerView.ViewHolder>() {

    private sealed class Row {
        data class Header(val group: NativeDuplicateGroup) : Row()
        data class FileRow(val file: NativeDuplicateFile) : Row()
    }

    var groups: List<NativeDuplicateGroup> = emptyList()
        private set

    private var rows: List<Row> = emptyList()
    private val selected = mutableSetOf<String>()

    fun setGroups(newGroups: List<NativeDuplicateGroup>) {
        groups = newGroups
        selected.clear()
        rebuildRows()
        notifyDataSetChanged()
        onSelectionChanged()
    }

    fun smartSelect() {
        selected.clear()
        for (group in groups) {
            val keeper = group.entries.firstOrNull { it.keepRecommended }
                ?: group.entries.firstOrNull() ?: continue
            for (entry in group.entries) {
                if (entry.path != keeper.path) selected.add(entry.path)
            }
        }
        notifyDataSetChanged()
        onSelectionChanged()
    }

    fun selectedPaths(): Set<String> = selected.toSet()

    fun selectionBytes(): Long {
        var total = 0L
        for (group in groups) {
            for (entry in group.entries) {
                if (entry.path in selected) total += entry.bytes
            }
        }
        return total
    }

    override fun getItemCount(): Int = rows.size

    override fun getItemViewType(position: Int): Int =
        if (rows[position] is Row.Header) VIEW_HEADER else VIEW_FILE

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): RecyclerView.ViewHolder {
        val inflater = LayoutInflater.from(parent.context)
        return if (viewType == VIEW_HEADER) {
            HeaderHolder(inflater.inflate(R.layout.item_duplicate_header, parent, false))
        } else {
            FileHolder(inflater.inflate(R.layout.item_duplicate_file, parent, false))
        }
    }

    override fun onBindViewHolder(holder: RecyclerView.ViewHolder, position: Int) {
        when (val row = rows[position]) {
            is Row.Header -> (holder as HeaderHolder).bind(row.group)
            is Row.FileRow -> (holder as FileHolder).bind(row.file)
        }
    }

    private fun rebuildRows() {
        val result = ArrayList<Row>()
        for (group in groups) {
            result.add(Row.Header(group))
            for (file in group.entries) result.add(Row.FileRow(file))
        }
        rows = result
    }

    private class HeaderHolder(view: View) : RecyclerView.ViewHolder(view) {
        private val title: TextView = view.findViewById(R.id.title)
        private val meta: TextView = view.findViewById(R.id.meta)

        fun bind(group: NativeDuplicateGroup) {
            title.text = "${group.fileCount} identical copies"
            val fingerprint = if (group.fingerprint.length > 12)
                group.fingerprint.substring(0, 12) + "…" else group.fingerprint
            meta.text = "${formatByteCount(group.bytesPerFile)} each · reclaimable " +
                    "${formatByteCount(group.reclaimableBytes)} · $fingerprint"
        }
    }

    private inner class FileHolder(view: View) : RecyclerView.ViewHolder(view) {
        private val check: CheckBox = view.findViewById(R.id.check)
        private val name: TextView = view.findViewById(R.id.name)
        private val path: TextView = view.findViewById(R.id.path)
        private val keep: TextView = view.findViewById(R.id.keep)

        fun bind(file: NativeDuplicateFile) {
            check.setOnCheckedChangeListener(null)
            check.isChecked = file.path in selected
            name.text = file.name
            path.text = file.path
            keep.visibility = if (file.keepRecommended) View.VISIBLE else View.GONE
            if (file.keepRecommended) keep.text = "KEEP"
            check.setOnCheckedChangeListener { _, isChecked ->
                if (isChecked) selected.add(file.path) else selected.remove(file.path)
                onSelectionChanged()
            }
            itemView.setOnClickListener {
                check.isChecked = !check.isChecked
            }
        }
    }

    private companion object {
        const val VIEW_HEADER = 0
        const val VIEW_FILE = 1
    }
}
