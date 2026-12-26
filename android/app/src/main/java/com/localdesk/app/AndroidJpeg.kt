package com.localdesk.app

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.os.Build

/** JPEG rectangles decoded by Android (fast native code); one bitmap is reused to avoid garbage. */
class AndroidJpeg : JpegDecoder {
    private var reuse: Bitmap? = null

    override fun decode(data: ByteArray, off: Int, len: Int, w: Int, h: Int, out: IntArray): Boolean {
        val o = BitmapFactory.Options()
        o.inPreferredConfig = Bitmap.Config.ARGB_8888
        o.inMutable = true
        if (Build.VERSION.SDK_INT >= 19) o.inBitmap = reuse
        val b: Bitmap = try {
            BitmapFactory.decodeByteArray(data, off, len, o)
        } catch (e: IllegalArgumentException) {  // the old bitmap could not be reused
            o.inBitmap = null
            BitmapFactory.decodeByteArray(data, off, len, o)
        } ?: return false
        if (b.width != w || b.height != h) return false
        b.getPixels(out, 0, w, 0, 0, w, h)
        reuse = b
        return true
    }
}
