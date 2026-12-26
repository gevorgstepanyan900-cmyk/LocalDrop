package com.localdesk.app

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.os.SystemClock
import android.text.InputType
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection

/** Shows the PC's screen with its mouse pointer, turns touches into mouse actions and accepts the phone's keyboard. */
class RemoteView(context: Context) : View(context) {
    val viewport = Viewport()
    lateinit var controller: TouchController
    var onText: (String) -> Unit = {}
    var onDelete: (before: Int, after: Int) -> Unit = { _, _ -> }

    private val lock = Any()
    private var bitmap: Bitmap? = null
    private var cursorShape = 0
    private var cursorVisible = true
    private val matrix = Matrix()
    private val bitmapPaint = Paint(Paint.FILTER_BITMAP_FLAG)
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.WHITE; style = Paint.Style.FILL }
    private val line = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.BLACK; style = Paint.Style.STROKE; strokeJoin = Paint.Join.ROUND }
    private val path = Path()
    private val density = resources.displayMetrics.density

    private var touching = false
    private val ticker = object : Runnable {
        override fun run() {
            controller.tick(SystemClock.uptimeMillis())
            if (touching) postDelayed(this, 40)
        }
    }

    init {
        isFocusable = true
        isFocusableInTouchMode = true
        keepScreenOn = true
    }

    // ------------------------------------------------------------------ the picture (called on the network thread)
    fun updateFrame(d: FrameDecoder) {
        var resized = false
        synchronized(lock) {
            var b = bitmap
            if (b == null || b.width != d.width || b.height != d.height) {
                b = Bitmap.createBitmap(d.width, d.height, Bitmap.Config.ARGB_8888)
                b.setPixels(d.screen, 0, d.width, 0, 0, d.width, d.height)
                b.setHasAlpha(false)
                bitmap = b
                resized = true
            } else {
                for (r in d.dirty) b.setPixels(d.screen, r[1] * d.width + r[0], d.width, r[0], r[1], r[2], r[3])
            }
        }
        if (resized) {
            val w = d.width
            val h = d.height
            post { controller.setImage(w, h); invalidate() }
        }
        postInvalidate()
    }

    fun remoteCursor(x: Int, y: Int, shape: Int, visible: Boolean) {
        cursorShape = shape
        cursorVisible = visible
        if (visible) controller.remoteCursor(x, y, SystemClock.uptimeMillis())  // hidden: it is on the other screen
        invalidate()
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        viewport.setView(w, h)
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        canvas.drawColor(0xFF0B0F19.toInt())
        synchronized(lock) {
            val b = bitmap ?: return
            matrix.reset()
            matrix.postScale(viewport.scale, viewport.scale)
            matrix.postTranslate(viewport.left, viewport.top)
            canvas.drawBitmap(b, matrix, bitmapPaint)
        }
        if (cursorVisible) drawCursor(canvas, viewport.toViewX(controller.cursorX), viewport.toViewY(controller.cursorY))
    }

    /** The pointer is drawn by the phone itself: it moves at once, without waiting for the picture. */
    private fun drawCursor(c: Canvas, x: Float, y: Float) {
        val u = density * 1.15f
        line.strokeWidth = 1.4f * u
        fun shape(vararg p: Float) {
            path.reset()
            path.moveTo(x + p[0] * u, y + p[1] * u)
            var i = 2
            while (i < p.size) { path.lineTo(x + p[i] * u, y + p[i + 1] * u); i += 2 }
            path.close()
            c.drawPath(path, fill)
            c.drawPath(path, line)
        }
        fun arrowBoth(dx: Float, dy: Float) {  // a double arrow along (dx, dy), length 9
            val px = -dy
            val py = dx
            val a = 10f; val h = 4f; val t = 1.6f
            shape(
                a * dx, a * dy, (a - 5) * dx + h * px, (a - 5) * dy + h * py, (a - 5) * dx + t * px, (a - 5) * dy + t * py,
                -(a - 5) * dx + t * px, -(a - 5) * dy + t * py, -(a - 5) * dx + h * px, -(a - 5) * dy + h * py, -a * dx, -a * dy,
                -(a - 5) * dx - h * px, -(a - 5) * dy - h * py, -(a - 5) * dx - t * px, -(a - 5) * dy - t * py,
                (a - 5) * dx - t * px, (a - 5) * dy - t * py, (a - 5) * dx - h * px, (a - 5) * dy - h * py
            )
        }
        val d = 0.7071f
        when (cursorShape) {
            1 -> shape(-4f, -9f, 4f, -9f, 4f, -7f, 1f, -7f, 1f, 7f, 4f, 7f, 4f, 9f, -4f, 9f, -4f, 7f, -1f, 7f, -1f, -7f, -4f, -7f)
            2 -> shape(-2f, 0f, 1f, 0f, 1f, 6f, 9f, 8f, 9f, 16f, 7f, 20f, -1f, 20f, -7f, 12f, -5f, 10f, -2f, 13f)
            3 -> { line.color = Color.BLACK; line.strokeWidth = 5f * u; c.drawCircle(x, y, 7f * u, line); line.color = Color.WHITE; line.strokeWidth = 2.4f * u; c.drawCircle(x, y, 7f * u, line); line.color = Color.BLACK }
            4 -> shape(-1f, -10f, 1f, -10f, 1f, -1f, 10f, -1f, 10f, 1f, 1f, 1f, 1f, 10f, -1f, 10f, -1f, 1f, -10f, 1f, -10f, -1f, -1f, -1f)
            5 -> arrowBoth(0f, 1f)
            6 -> arrowBoth(1f, 0f)
            7 -> arrowBoth(d, d)
            8 -> arrowBoth(d, -d)
            9 -> { arrowBoth(0f, 1f); arrowBoth(1f, 0f) }
            10 -> {
                line.color = Color.WHITE; line.strokeWidth = 5f * u; c.drawCircle(x, y, 7f * u, line)
                line.color = 0xFFE5484D.toInt(); line.strokeWidth = 2.6f * u; c.drawCircle(x, y, 7f * u, line); c.drawLine(x - 5 * u, y - 5 * u, x + 5 * u, y + 5 * u, line)
                line.color = Color.BLACK
            }
            else -> shape(0f, 0f, 0f, 16f, 4f, 12.5f, 6.8f, 18.5f, 9.6f, 17.2f, 6.8f, 11.4f, 12f, 11.4f)
        }
    }

    // ------------------------------------------------------------------ touches
    override fun onTouchEvent(e: MotionEvent): Boolean {
        val t = e.eventTime
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val i = e.actionIndex
                controller.down(e.getPointerId(i), e.getX(i), e.getY(i), t)
                if (!touching) {
                    touching = true
                    removeCallbacks(ticker)
                    postDelayed(ticker, 40)
                }
            }
            MotionEvent.ACTION_MOVE -> {
                val list = ArrayList<Pointer>(e.pointerCount)
                for (i in 0 until e.pointerCount) list.add(Pointer(e.getPointerId(i), e.getX(i), e.getY(i)))
                controller.move(list, t)
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                controller.up(e.getPointerId(e.actionIndex), t)
                if (e.actionMasked == MotionEvent.ACTION_UP) { touching = false; removeCallbacks(ticker) }
            }
            MotionEvent.ACTION_CANCEL -> { controller.cancel(); touching = false; removeCallbacks(ticker) }
        }
        invalidate()
        return true
    }

    // ------------------------------------------------------------------ the phone's keyboard
    override fun onCheckIsTextEditor() = true

    override fun onCreateInputConnection(outAttrs: EditorInfo): InputConnection {
        outAttrs.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
        outAttrs.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI or EditorInfo.IME_FLAG_NO_FULLSCREEN or EditorInfo.IME_ACTION_NONE
        return object : BaseInputConnection(this, false) {
            private var composing = ""  // some keyboards "compose" a word: only the difference is sent

            private fun apply(next: String) {
                var same = 0
                while (same < composing.length && same < next.length && composing[same] == next[same]) same++
                val remove = composing.codePointCount(same, composing.length)
                if (remove > 0) onDelete(remove, 0)
                if (same < next.length) onText(next.substring(same))
            }

            override fun commitText(text: CharSequence, newCursorPosition: Int): Boolean {
                apply(text.toString())
                composing = ""
                return true
            }

            override fun setComposingText(text: CharSequence, newCursorPosition: Int): Boolean {
                apply(text.toString())
                composing = text.toString()
                return true
            }

            override fun finishComposingText(): Boolean {
                composing = ""
                return true
            }

            override fun deleteSurroundingText(beforeLength: Int, afterLength: Int): Boolean {
                onDelete(beforeLength, afterLength)
                return true
            }

            override fun performEditorAction(actionCode: Int): Boolean {
                onText("\n")
                return true
            }

            override fun sendKeyEvent(event: KeyEvent): Boolean {
                composing = ""
                return super.sendKeyEvent(event)  // goes to the activity's key handling
            }
        }
    }
}
