package com.localdesk.app

import java.nio.ByteBuffer
import java.nio.ByteOrder

/** Decodes one JPEG rectangle into `w*h` ARGB ints (Android: BitmapFactory; tests: ImageIO). */
interface JpegDecoder {
    fun decode(data: ByteArray, off: Int, len: Int, w: Int, h: Int, out: IntArray): Boolean
}

/**
 * Applies the frame packets of the host to a picture of ARGB ints. `dirty` lists the rectangles (x, y, w, h) that
 * changed in the last `apply`, so the screen can be refreshed cheaply.
 */
class FrameDecoder(private val jpeg: JpegDecoder) {
    var width = 0
        private set
    var height = 0
        private set
    var screen = IntArray(0)
        private set
    var lastFrame = 0L
        private set
    val dirty = ArrayList<IntArray>()
    var jpegRects = 0
        private set

    private var raw = ByteArray(0)
    private var tmp = IntArray(0)

    companion object {
        const val ENC_SOLID = 0
        const val ENC_LZ4 = 1
        const val ENC_JPEG = 2
        const val ENC_RAW = 3
    }

    /** False when the packet is damaged. */
    fun apply(data: ByteArray): Boolean {
        dirty.clear()
        val r = BR(data)
        lastFrame = r.u32()
        val w = r.u16()
        val h = r.u16()
        r.u8()  // flags (bit 0: a full picture)
        val count = r.u16()
        if (!r.ok || w <= 0 || h <= 0) return false
        if (w != width || h != height) {
            width = w; height = h
            screen = IntArray(w * h)
            dirty.add(intArrayOf(0, 0, w, h))
        }
        var o = 11
        for (k in 0 until count) {
            if (data.size - o < 13) return false
            val x = u16(data, o); val y = u16(data, o + 2); val rw = u16(data, o + 4); val rh = u16(data, o + 6)
            val enc = data[o + 8].toInt() and 0xFF
            val len = ((data[o + 9].toInt() and 0xFF) shl 24) or ((data[o + 10].toInt() and 0xFF) shl 16) or ((data[o + 11].toInt() and 0xFF) shl 8) or (data[o + 12].toInt() and 0xFF)
            o += 13
            if (len < 0 || len > data.size - o || rw <= 0 || rh <= 0 || x + rw > w || y + rh > h) return false
            when (enc) {
                ENC_SOLID -> {
                    if (len != 4) return false
                    val c = (data[o].toInt() and 0xFF) or ((data[o + 1].toInt() and 0xFF) shl 8) or ((data[o + 2].toInt() and 0xFF) shl 16) or (0xFF shl 24)
                    for (yy in 0 until rh) java.util.Arrays.fill(screen, (y + yy) * w + x, (y + yy) * w + x + rw, c)
                }
                ENC_LZ4, ENC_RAW -> {
                    val n = rw * rh * 4
                    if (raw.size < n) raw = ByteArray(n)
                    if (enc == ENC_RAW) { if (len != n) return false; System.arraycopy(data, o, raw, 0, n) }
                    else if (!Lz4.decompress(data, o, len, raw, n)) return false
                    if (tmp.size < rw * rh) tmp = IntArray(rw * rh)
                    ByteBuffer.wrap(raw, 0, n).order(ByteOrder.LITTLE_ENDIAN).asIntBuffer().get(tmp, 0, rw * rh)  // B,G,R,A bytes = an ARGB int
                    for (yy in 0 until rh) {
                        val dst = (y + yy) * w + x
                        val src = yy * rw
                        for (xx in 0 until rw) screen[dst + xx] = tmp[src + xx] or (0xFF shl 24)
                    }
                }
                ENC_JPEG -> {
                    jpegRects++
                    if (tmp.size < rw * rh) tmp = IntArray(rw * rh)
                    if (!jpeg.decode(data, o, len, rw, rh, tmp)) return false
                    for (yy in 0 until rh) System.arraycopy(tmp, yy * rw, screen, (y + yy) * w + x, rw)
                }
                else -> return false
            }
            dirty.add(intArrayOf(x, y, rw, rh))
            o += len
        }
        return o == data.size
    }

    private fun u16(b: ByteArray, o: Int) = ((b[o].toInt() and 0xFF) shl 8) or (b[o + 1].toInt() and 0xFF)
}
