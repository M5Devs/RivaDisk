// RivaDisk - GPLv3 - see LICENSE
package dev.M5Devs.rivadisk

import android.content.Context
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Typeface
import android.util.TypedValue
import android.util.AttributeSet
import android.view.GestureDetector
import android.view.MotionEvent
import android.view.View
import java.util.ArrayDeque
import kotlin.math.abs

/**
 * Native treemap renderer. Geometry comes from core/TreemapLayout through
 * RivaNativeBridge; this View only paints rectangles and handles gestures.
 */
class TreemapCanvasView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null,
    defStyleAttr: Int = 0
) : View(context, attrs, defStyleAttr) {

    interface Listener {
        fun onDirectoryZoom(path: String)
        fun onFileSelected(tile: NativeTreemapTile)
        fun onFileLongPressed(tile: NativeTreemapTile)
    }

    var listener: Listener? = null

    var sessionHandle: Long = 0L
        private set
    private var rootPath: String = ""
    private var currentPath: String = ""
    private val parentStack = ArrayDeque<String>()
    private var tiles: List<NativeTreemapTile> = emptyList()

    private val fillPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { style = Paint.Style.FILL }
    private val strokePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeWidth = 1f
        color = Color.argb(120, 255, 255, 255)
    }
    private val textPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.WHITE
        textSize = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 11f, resources.displayMetrics)
        typeface = Typeface.create(Typeface.DEFAULT, Typeface.BOLD)
    }
    private val emptyPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = Color.rgb(169, 183, 198)
        textSize = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 14f, resources.displayMetrics)
        textAlign = Paint.Align.CENTER
    }

    private val gestureDetector = GestureDetector(context,
        object : GestureDetector.SimpleOnGestureListener() {
            override fun onDown(e: MotionEvent): Boolean = true

            override fun onSingleTapUp(e: MotionEvent): Boolean {
                val tile = tileAt(e.x, e.y) ?: return true
                performClick()
                if (tile.directory) {
                    zoomInto(tile)
                } else {
                    listener?.onFileSelected(tile)
                }
                return true
            }

            override fun onLongPress(e: MotionEvent) {
                tileAt(e.x, e.y)?.let { listener?.onFileLongPressed(it) }
            }
        })

    init {
        isClickable = true
        isFocusable = true
    }

    fun setSession(handle: Long, root: String) {
        sessionHandle = handle
        rootPath = root
        currentPath = root
        parentStack.clear()
        tiles = emptyList()
        if (width > 0 && height > 0) loadTiles()
        invalidate()
    }

    fun clear() {
        sessionHandle = 0L
        rootPath = ""
        currentPath = ""
        parentStack.clear()
        tiles = emptyList()
        invalidate()
    }

    fun goUp(): Boolean {
        if (sessionHandle == 0L) return false
        currentPath = if (parentStack.isNotEmpty()) parentStack.removeLast() else rootPath
        loadTiles()
        return true
    }

    fun refresh() {
        if (sessionHandle != 0L) loadTiles()
    }

    val shownPath: String
        get() = currentPath

    private fun zoomInto(tile: NativeTreemapTile) {
        if (sessionHandle == 0L) return
        parentStack.addLast(currentPath)
        currentPath = tile.path
        loadTiles()
        listener?.onDirectoryZoom(tile.path)
    }

    private fun loadTiles() {
        if (sessionHandle == 0L || width <= 0 || height <= 0) return
        tiles = try {
            RivaNativeBridge.nativeGetTreemapRects(sessionHandle, currentPath, width, height)
                .toList()
        } catch (_: Throwable) {
            emptyList()
        }
        invalidate()
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        loadTiles()
    }

    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas)
        if (tiles.isEmpty()) {
            canvas.drawText(
                if (sessionHandle == 0L) "Scan a folder to see its treemap."
                else "This folder has no measurable children.",
                width / 2f, height / 2f, emptyPaint
            )
            return
        }
        for (tile in tiles) {
            val left = tile.x.toFloat()
            val top = tile.y.toFloat()
            val right = (tile.x + tile.width).toFloat()
            val bottom = (tile.y + tile.height).toFloat()
            if (right - left < 1f || bottom - top < 1f) continue
            val rect = RectF(left, top, right, bottom)
            fillPaint.color = tileColor(tile)
            canvas.drawRect(rect, fillPaint)
            canvas.drawRect(rect, strokePaint)
            if (rect.width() > 45f && rect.height() > 20f) {
                canvas.save()
                canvas.clipRect(rect)
                val label = if (tile.name.length > 32) tile.name.substring(0, 31) + "…"
                else tile.name
                canvas.drawText(label, rect.left + 4f, rect.top + textPaint.textSize + 2f,
                    textPaint)
                canvas.restore()
            }
        }
    }

    private fun tileColor(tile: NativeTreemapTile): Int {
        if (!tile.directory) return Color.rgb(55, 65, 84)
        val hue = abs(tile.path.hashCode()) % 360
        return Color.HSVToColor(floatArrayOf(hue.toFloat(), 0.32f, 0.58f))
    }

    private fun tileAt(x: Float, y: Float): NativeTreemapTile? {
        for (tile in tiles.asReversed()) {
            if (x >= tile.x && x <= tile.x + tile.width &&
                y >= tile.y && y <= tile.y + tile.height) return tile
        }
        return null
    }

    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (gestureDetector.onTouchEvent(event)) return true
        return super.onTouchEvent(event)
    }

    override fun performClick(): Boolean {
        super.performClick()
        return true
    }
}
