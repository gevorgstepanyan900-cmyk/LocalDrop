package com.localdesk.app

/** Where the PC's picture is shown on the phone: fit to the view, pinch to zoom, pan; pure arithmetic. */
class Viewport {
    var viewW = 1f; private set
    var viewH = 1f; private set
    var imgW = 1f; private set
    var imgH = 1f; private set
    var zoom = 1f; private set
    private var offX = 0f  // pan, in view pixels, relative to the centred position
    private var offY = 0f

    fun setView(w: Int, h: Int) { viewW = maxOf(1, w).toFloat(); viewH = maxOf(1, h).toFloat(); clamp() }
    fun setImage(w: Int, h: Int) { imgW = maxOf(1, w).toFloat(); imgH = maxOf(1, h).toFloat(); clamp() }

    val scale: Float get() = minOf(viewW / imgW, viewH / imgH) * zoom
    val left: Float get() = (viewW - imgW * scale) / 2f + offX
    val top: Float get() = (viewH - imgH * scale) / 2f + offY

    fun toImageX(vx: Float) = (vx - left) / scale
    fun toImageY(vy: Float) = (vy - top) / scale
    fun toViewX(ix: Float) = left + ix * scale
    fun toViewY(iy: Float) = top + iy * scale

    /** Zooms by `factor` keeping the picture point under (cx, cy) where it is. */
    fun zoomAt(factor: Float, cx: Float, cy: Float) {
        val ix = toImageX(cx)
        val iy = toImageY(cy)
        zoom = (zoom * factor).coerceIn(1f, MAX_ZOOM)
        offX = cx - ix * scale - (viewW - imgW * scale) / 2f
        offY = cy - iy * scale - (viewH - imgH * scale) / 2f
        clamp()
    }

    fun pan(dx: Float, dy: Float) { offX += dx; offY += dy; clamp() }

    fun reset() { zoom = 1f; offX = 0f; offY = 0f }

    /** When zoomed in, moves the picture so that the point stays visible with a margin (the view follows the pointer). */
    fun ensureVisible(ix: Float, iy: Float, margin: Float) {
        val x = toViewX(ix)
        val y = toViewY(iy)
        if (x < margin) offX += margin - x
        if (x > viewW - margin) offX -= x - (viewW - margin)
        if (y < margin) offY += margin - y
        if (y > viewH - margin) offY -= y - (viewH - margin)
        clamp()
    }

    private fun clamp() {
        val s = scale
        val w = imgW * s
        val h = imgH * s
        offX = if (w <= viewW) 0f else offX.coerceIn(-(w - viewW) / 2f, (w - viewW) / 2f)
        offY = if (h <= viewH) 0f else offY.coerceIn(-(h - viewH) / 2f, (h - viewH) / 2f)
    }

    companion object { const val MAX_ZOOM = 6f }
}
