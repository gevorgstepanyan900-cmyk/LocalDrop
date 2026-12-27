package com.localdesk.app

/** LZ4 block decoder (the standard format; the PC side writes it). */
object Lz4 {
    /** Decodes src[off, off+len) into dst; true when exactly `expected` bytes were produced. */
    fun decompress(src: ByteArray, off: Int, len: Int, dst: ByteArray, expected: Int): Boolean {
        var ip = off
        val iend = off + len
        var op = 0
        if (expected > dst.size) return false
        while (ip < iend) {
            val token = src[ip++].toInt() and 0xFF
            var lit = token ushr 4
            if (lit == 15) {
                var s: Int
                do {
                    if (ip >= iend) return false
                    s = src[ip++].toInt() and 0xFF
                    lit += s
                } while (s == 255)
            }
            if (lit > iend - ip || lit > expected - op) return false
            System.arraycopy(src, ip, dst, op, lit)
            ip += lit
            op += lit
            if (ip >= iend) break  // the last sequence has literals only
            if (iend - ip < 2) return false
            val offset = (src[ip].toInt() and 0xFF) or ((src[ip + 1].toInt() and 0xFF) shl 8)
            ip += 2
            if (offset == 0 || offset > op) return false
            var ml = token and 15
            if (ml == 15) {
                var s: Int
                do {
                    if (ip >= iend) return false
                    s = src[ip++].toInt() and 0xFF
                    ml += s
                } while (s == 255)
            }
            ml += 4
            if (ml > expected - op) return false
            var m = op - offset
            if (offset >= ml) {
                System.arraycopy(dst, m, dst, op, ml)
                op += ml
            } else {
                for (i in 0 until ml) dst[op++] = dst[m++]  // overlapping copy: byte by byte
            }
        }
        return op == expected
    }
}
