// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import androidx.lifecycle.LiveData
import androidx.lifecycle.MutableLiveData
import androidx.lifecycle.ViewModel
import androidx.lifecycle.viewModelScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

data class ScanUiState(
    val scanning: Boolean = false,
    val entriesVisited: Long = 0,
    val bytesDiscovered: Long = 0,
    val currentPath: String? = null,
    val fraction: Float = -1f,
    val summary: NativeScanSummary? = null,
    val error: String? = null,
    val largeFiles: List<NativeLargeFile> = emptyList(),
    val largeFilesLoading: Boolean = false,
    val largeFilesError: String? = null,
    val duplicatesRunning: Boolean = false,
    val duplicateGroups: List<NativeDuplicateGroup> = emptyList(),
    val duplicateError: String? = null,
    val duplicateBytesScanned: Long = 0
)

/**
 * Owns the native scan handle and runs all blocking native calls away from the
 * main thread. Fragments share this activity-scoped view model, so switching
 * tabs never restarts a scan.
 */
class ScanViewModel : ViewModel() {
    private val stateLock = Any()
    private var snapshot = ScanUiState()
    private val mutableState = MutableLiveData(snapshot)
    val state: LiveData<ScanUiState> = mutableState

    private var handle: Long = 0L
    private var scanJob: Job? = null
    private var duplicateJob: Job? = null
    @Volatile private var closed = false

    val currentHandle: Long
        get() = handle

    private val scanProgress = object : RivaNativeBridge.ScanProgressCallback {
        override fun onScanProgress(entriesVisited: Long, bytesDiscovered: Long,
                                   currentPath: String?, fraction: Float) {
            publish {
                it.copy(
                    scanning = true,
                    entriesVisited = entriesVisited,
                    bytesDiscovered = bytesDiscovered,
                    currentPath = currentPath,
                    fraction = fraction
                )
            }
        }
    }

    private val duplicateProgress = object : RivaNativeBridge.DuplicateProgressCallback {
        override fun onDuplicateProgress(filesScanned: Long, bytesDiscovered: Long,
                                         currentPath: String?, fraction: Float) {
            publish {
                it.copy(
                    duplicatesRunning = true,
                    entriesVisited = filesScanned,
                    duplicateBytesScanned = bytesDiscovered,
                    currentPath = currentPath,
                    fraction = fraction
                )
            }
        }
    }

    private fun publish(transform: (ScanUiState) -> ScanUiState) {
        synchronized(stateLock) {
            snapshot = transform(snapshot)
            mutableState.postValue(snapshot)
        }
    }

    private fun publishMain(value: ScanUiState) {
        synchronized(stateLock) {
            snapshot = value
            mutableState.value = value
        }
    }

    fun scan(path: String) {
        if (path.isBlank()) return
        synchronized(stateLock) {
            if (snapshot.scanning) return
        }
        scanJob?.cancel()
        releaseHandle()
        val initial = ScanUiState(scanning = true, currentPath = path)
        synchronized(stateLock) {
            snapshot = initial
            mutableState.value = initial
        }
        scanJob = viewModelScope.launch(Dispatchers.IO) {
            try {
                val summary = RivaNativeBridge.nativeScanPath(path, scanProgress)
                withContext(Dispatchers.Main.immediate) {
                    if (closed) {
                        RivaNativeBridge.nativeReleaseScan(summary.handle)
                        return@withContext
                    }
                    handle = summary.handle
                    publishMain(
                        ScanUiState(
                            summary = summary,
                            largeFiles = emptyList(),
                            duplicateGroups = emptyList()
                        )
                    )
                }
            } catch (error: Throwable) {
                withContext(Dispatchers.Main.immediate) {
                    publishMain(ScanUiState(error = error.message ?: "Scan failed"))
                }
            }
        }
    }

    fun cancel() {
        RivaNativeBridge.nativeCancelScan()
        publish { it.copy(scanning = true) }
    }

    fun loadLargeFiles() {
        val current = handle
        if (current == 0L) return
        publish { it.copy(largeFilesLoading = true, largeFilesError = null) }
        viewModelScope.launch(Dispatchers.IO) {
            try {
                val files = RivaNativeBridge.nativeGetLargeFiles(current, 500, 0L).toList()
                withContext(Dispatchers.Main.immediate) {
                    publishMain(
                        (snapshotOrInitial()).copy(
                            largeFiles = files,
                            largeFilesLoading = false,
                            largeFilesError = null
                        )
                    )
                }
            } catch (error: Throwable) {
                withContext(Dispatchers.Main.immediate) {
                    publishMain(
                        (snapshotOrInitial()).copy(
                            largeFilesLoading = false,
                            largeFilesError = error.message ?: "Could not read large files"
                        )
                    )
                }
            }
        }
    }

    fun findDuplicates() {
        val summary = synchronized(stateLock) { snapshot.summary } ?: return
        if (summary.rootPath.isBlank()) return
        duplicateJob?.cancel()
        publish {
            it.copy(
                duplicatesRunning = true,
                duplicateGroups = emptyList(),
                duplicateError = null,
                duplicateBytesScanned = 0
            )
        }
        val root = summary.rootPath
        duplicateJob = viewModelScope.launch(Dispatchers.IO) {
            try {
                val groups = RivaNativeBridge.nativeFindDuplicates(
                    arrayOf(root), 1L, duplicateProgress
                ).toList()
                withContext(Dispatchers.Main.immediate) {
                    publishMain(
                        (snapshotOrInitial()).copy(
                            duplicatesRunning = false,
                            duplicateGroups = groups,
                            duplicateError = null
                        )
                    )
                }
            } catch (error: Throwable) {
                withContext(Dispatchers.Main.immediate) {
                    publishMain(
                        (snapshotOrInitial()).copy(
                            duplicatesRunning = false,
                            duplicateError = error.message ?: "Duplicate scan failed"
                        )
                    )
                }
            }
        }
    }

    fun cancelDuplicates() {
        RivaNativeBridge.nativeCancelScan()
    }

    private fun snapshotOrInitial(): ScanUiState = synchronized(stateLock) { snapshot }

    private fun releaseHandle() {
        val old = handle
        handle = 0L
        if (old != 0L) RivaNativeBridge.nativeReleaseScan(old)
    }

    override fun onCleared() {
        closed = true
        RivaNativeBridge.nativeCancelScan()
        scanJob?.cancel()
        duplicateJob?.cancel()
        releaseHandle()
        super.onCleared()
    }
}
