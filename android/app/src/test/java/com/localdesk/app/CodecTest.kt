package com.localdesk.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.DataInputStream
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.zip.CRC32

/** Real packets of the Windows encoder (testvectors/frames.bin) must give exactly the Windows picture. */
class CodecTest {
    private fun load(): Triple<List<ByteArray>, IntArray, Long> {
        val dir = System.getProperty("dk.vectors") ?: "../../testvectors"
        DataInputStream(File(dir, "frames.bin").inputStream().buffered()).use { i ->
            val frames = List(i.readInt()) { val b = ByteArray(i.readInt()); i.readFully(b); b }
            val size = intArrayOf(i.readInt(), i.readInt())
            return Triple(frames, size, i.readInt().toLong() and 0xFFFFFFFFL)
        }
    }

    /** JPEG tiles are replaced by exact ones at the end, so their pixels do not matter for the final picture. */
    private class NoJpeg : JpegDecoder {
        var seen = 0
        override fun decode(data: ByteArray, off: Int, len: Int, w: Int, h: Int, out: IntArray): Boolean {
            seen++
            out.fill(0, 0, w * h)
            return data[off] == 0xFF.toByte() && data[off + 1] == 0xD8.toByte()  // a real JPEG
        }
    }

    @Test fun windowsPacketsGiveExactlyTheWindowsPicture() {
        val (frames, size, crc) = load()
        val jpeg = NoJpeg()
        val d = FrameDecoder(jpeg)
        for (f in frames) assertTrue(d.apply(f))
        assertEquals(size[0], d.width); assertEquals(size[1], d.height)
        assertTrue("the test contains JPEG tiles", jpeg.seen > 0)
        val bytes = ByteBuffer.allocate(d.width * d.height * 4).order(ByteOrder.LITTLE_ENDIAN)
        bytes.asIntBuffer().put(d.screen)
        val c = CRC32(); c.update(bytes.array())
        // the host's buffer has alpha 255 in the synthetic screen, the decoder always sets 255
        assertEquals(crc, c.value)
    }

    @Test fun damagedPacketsAreRefusedNotCrashing() {
        val (frames, _, _) = load()
        val first = frames[0]
        val d = FrameDecoder(NoJpeg())
        for (cut in intArrayOf(0, 5, 11, 20, first.size / 2, first.size - 1)) assertFalse("cut at $cut", d.apply(first.copyOf(cut)))
        val r = java.util.Random(7)
        repeat(400) {
            val bad = first.copyOf()
            bad[r.nextInt(bad.size)] = r.nextInt().toByte()
            try { d.apply(bad) } catch (e: Exception) { throw AssertionError("decoder threw on damaged input", e) }
        }
    }
}
