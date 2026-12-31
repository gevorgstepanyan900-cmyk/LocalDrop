package com.localdesk.app

import kotlin.math.abs
import kotlin.math.hypot

/** What the fingers do, as mouse actions. */
interface TouchOutput {
    fun mouseAbs(x: Int, y: Int)
    fun mouseButton(button: Int, down: Boolean)
    fun wheel(dx: Int, dy: Int)
    fun viewChanged()
    fun feedback()  // a short vibration (long press)
}

class Pointer(val id: Int, val x: Float, val y: Float)

/**
 * Turns touches into mouse actions. Pure Kotlin (times are passed in), so every gesture is tested on the JVM.
 *
 * Touchpad mode (default, like a laptop):  drag = move the pointer;  tap = click;  double tap and hold, then drag = drag;
 *   hold still = right click;  two-finger tap = right click;  three-finger tap = middle click;
 *   two fingers up/down/left/right = scroll;  two fingers apart/together = zoom.
 * Direct mode (like a touch screen):  tap = click there;  drag = drag from there;  hold = right click there; two fingers as above.
 */
class TouchController(private val view: Viewport, private val out: TouchOutput, density: Float) {
    var direct = false
    var sensitivity = 1.4f

    /** The pointer in picture coordinates: predicted at once on the phone, corrected by the PC when the finger rests. */
    var cursorX = 0f; private set
    var cursorY = 0f; private set

    private val slop = 8f * density
    private val scrollStep = 3f * density   // view pixels of finger travel per 30/120 of a wheel notch
    private val followMargin = 48f * density

    private class Finger(val id: Int, val x0: Float, val y0: Float, var x: Float, var y: Float)
    private val fingers = ArrayList<Finger>()
    private var maxFingers = 0
    private var downAt = 0L
    private var moved = false
    private var dragging = false
    private var longDone = false
    private var lastTapAt = -10_000L
    private var lastTapX = 0f
    private var lastTapY = 0f
    private var secondTap = false
    private var lastUserMove = -10_000L

    private var twoMode = 0  // 0 undecided, 1 scroll, 2 zoom
    private var startSpread = 0f
    private var lastSpread = 0f
    private var lastCx = 0f
    private var lastCy = 0f
    private var startCx = 0f
    private var startCy = 0f
    private var wheelX = 0f
    private var wheelY = 0f

    fun setImage(w: Int, h: Int) {
        view.setImage(w, h)
        cursorX = cursorX.coerceIn(0f, w - 1f)
        cursorY = cursorY.coerceIn(0f, h - 1f)
    }

    /** The PC says where its pointer is (someone may use the mouse there). Ignored while our finger moves it. */
    fun remoteCursor(x: Int, y: Int, now: Long) {
        if (now - lastUserMove < 250) return
        cursorX = x.toFloat()
        cursorY = y.toFloat()
    }

    private fun moveTo(x: Float, y: Float, now: Long) {
        cursorX = x.coerceIn(0f, view.imgW - 1f)
        cursorY = y.coerceIn(0f, view.imgH - 1f)
        lastUserMove = now
        out.mouseAbs(cursorX.toInt(), cursorY.toInt())
        view.ensureVisible(cursorX, cursorY, followMargin)
        out.viewChanged()
    }

    // the PC's pointer may be elsewhere (someone used its mouse, or it is on another screen): say where first
    private fun here() = out.mouseAbs(cursorX.toInt(), cursorY.toInt())

    private fun click(button: Int) {
        here()
        out.mouseButton(button, true)
        out.mouseButton(button, false)
    }

    fun down(id: Int, x: Float, y: Float, now: Long) {
        if (fingers.isEmpty()) {
            maxFingers = 0; moved = false; dragging = false; longDone = false; twoMode = 0
            downAt = now
            secondTap = !direct && now - lastTapAt < DOUBLE_TAP_MS && hypot(x - lastTapX, y - lastTapY) < slop * 4
        }
        fingers.add(Finger(id, x, y, x, y))
        maxFingers = maxOf(maxFingers, fingers.size)
        if (fingers.size == 2) {
            if (dragging) { out.mouseButton(0, false); dragging = false }
            val (a, b) = Pair(fingers[0], fingers[1])
            startSpread = hypot(a.x - b.x, a.y - b.y); lastSpread = startSpread
            startCx = (a.x + b.x) / 2; startCy = (a.y + b.y) / 2
            lastCx = startCx; lastCy = startCy
            wheelX = 0f; wheelY = 0f
        }
    }

    fun move(pointers: List<Pointer>, now: Long) {
        var oneDx = 0f
        var oneDy = 0f
        for (p in pointers) {
            val f = fingers.firstOrNull { it.id == p.id } ?: continue
            if (fingers.size == 1) { oneDx = p.x - f.x; oneDy = p.y - f.y }
            f.x = p.x; f.y = p.y
            if (!moved && hypot(f.x - f.x0, f.y - f.y0) > slop) {
                moved = true
                if (fingers.size == 1) {
                    if (direct && maxFingers == 1 && !longDone) {  // a drag on the touch screen: press where it began
                        moveTo(view.toImageX(f.x0), view.toImageY(f.y0), now)
                        out.mouseButton(0, true); dragging = true
                    } else if (secondTap) {
                        here(); out.mouseButton(0, true); dragging = true
                    }
                    oneDx = f.x - f.x0; oneDy = f.y - f.y0  // the whole way counts
                }
            }
        }
        if (fingers.size == 1 && maxFingers == 1 && moved && !longDone) {
            val f = fingers[0]
            if (direct) moveTo(view.toImageX(f.x), view.toImageY(f.y), now)
            else moveTo(cursorX + oneDx * sensitivity / view.scale, cursorY + oneDy * sensitivity / view.scale, now)
        } else if (fingers.size >= 2 && maxFingers == 2) {
            two(now)
        }
    }

    private fun two(now: Long) {
        val a = fingers[0]
        val b = fingers[1]
        val spread = hypot(a.x - b.x, a.y - b.y)
        val cx = (a.x + b.x) / 2
        val cy = (a.y + b.y) / 2
        if (twoMode == 0) {
            val spreadChange = abs(spread - startSpread)
            val travel = hypot(cx - startCx, cy - startCy)
            if (spreadChange > slop * 2.5f && spreadChange > travel) twoMode = 2
            else if (travel > slop) twoMode = 1
            if (twoMode != 0) moved = true
        }
        if (twoMode == 2) {
            if (lastSpread > 1f) view.zoomAt(spread / lastSpread, cx, cy)
            view.pan(cx - lastCx, cy - lastCy)
            out.viewChanged()
        } else if (twoMode == 1) {
            wheelX += cx - lastCx
            wheelY += cy - lastCy
            val stepsX = (wheelX / scrollStep).toInt()
            val stepsY = (wheelY / scrollStep).toInt()
            if (stepsX != 0 || stepsY != 0) {
                wheelX -= stepsX * scrollStep
                wheelY -= stepsY * scrollStep
                // the content follows the fingers: fingers down = wheel up; fingers left = scroll right
                here()
                out.wheel(-stepsX * 30, stepsY * 30)
            }
        }
        lastSpread = spread
        lastCx = cx
        lastCy = cy
    }

    fun up(id: Int, now: Long) {
        val f = fingers.firstOrNull { it.id == id } ?: return
        fingers.remove(f)
        if (fingers.isNotEmpty()) return
        val quick = now - downAt < TAP_MS
        if (dragging) {
            out.mouseButton(0, false)
            dragging = false
        } else if (!moved && !longDone && quick) {
            when (maxFingers) {
                1 -> {
                    if (direct) moveTo(view.toImageX(f.x), view.toImageY(f.y), now)
                    click(0)
                    lastTapAt = now; lastTapX = f.x; lastTapY = f.y
                    if (secondTap) lastTapAt = -10_000L  // a double click is complete
                }
                2 -> click(1)
                3 -> click(2)
            }
        }
    }

    fun cancel() {
        if (dragging) { out.mouseButton(0, false); dragging = false }
        fingers.clear()
    }

    /** Called a few times a second while touching: a finger held still is a right click. */
    fun tick(now: Long) {
        if (fingers.size != 1 || maxFingers != 1 || moved || longDone || now - downAt < LONG_MS) return
        longDone = true
        val f = fingers[0]
        if (direct) moveTo(view.toImageX(f.x), view.toImageY(f.y), now)
        out.feedback()
        click(1)
    }

    companion object {
        const val TAP_MS = 260L
        const val LONG_MS = 450L
        const val DOUBLE_TAP_MS = 320L
    }
}
