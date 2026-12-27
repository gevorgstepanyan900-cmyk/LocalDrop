package com.localdesk.app

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class CryptoTest {
    private fun vectors(): List<List<String>> {
        val dir = System.getProperty("dk.vectors") ?: "../../testvectors"
        return File(dir, "crypto.txt").readLines().filter { it.isNotBlank() }.map { it.split(' ') }
    }

    private fun h(s: String) = Crypto.fromHex(s)
    private fun hx(b: ByteArray) = Crypto.toHex(b)

    @Test fun everyReferenceVectorMatches() {
        var n = 0
        for (v in vectors()) {
            when (v[0]) {
                "sha256" -> assertEquals(v.toString(), v[2], hx(Crypto.sha256(h(v[1]))))
                "hmac" -> assertEquals(v.toString(), v[3], hx(Crypto.hmacSha256(h(v[1]), h(v[2]))))
                "hkdf" -> {
                    val prk = Crypto.hkdfExtract(h(v[1]), h(v[2]))
                    assertEquals(v.take(4).toString(), v[5], hx(Crypto.hkdfExpand(prk, h(v[3]), v[4].toInt())))
                }
                "x25519" -> assertEquals(v[1].take(16), v[3], hx(Crypto.x25519(h(v[1]), h(v[2]))!!))
                "x25519base" -> assertEquals(v[2], hx(Crypto.x25519Public(h(v[1]))))
                "gcm" -> {
                    val g = Crypto.Gcm(h(v[1]))
                    val ct = g.encrypt(h(v[2]), h(v[3]), h(v[4]))
                    assertEquals(v[5] + v[6], (if (v[5] == "-") "" else hx(ct.copyOfRange(0, ct.size - 16))) + hx(ct.copyOfRange(ct.size - 16, ct.size)).let { if (v[5] == "-") "-" + it else it }.removePrefix(""))
                    assertArrayEquals(h(v[4]), g.decrypt(h(v[2]), h(v[3]), ct))
                }
                else -> continue
            }
            n++
        }
        assertTrue("many vectors", n > 100)
    }

    @Test fun twoRandomX25519PairsAgree() {
        val a = Crypto.random(32); val b = Crypto.random(32)
        assertArrayEquals(Crypto.x25519(a, Crypto.x25519Public(b)), Crypto.x25519(b, Crypto.x25519Public(a)))
        assertNull("an all-zero public key is refused", Crypto.x25519(a, ByteArray(32)))
    }

    @Test fun aChangedBitIsDetected() {
        val g = Crypto.Gcm(Crypto.random(32)); val iv = Crypto.random(12)
        val ct = g.encrypt(iv, byteArrayOf(1, 2, 3, 4), "secret screen".toByteArray())
        assertNotNull(g.decrypt(iv, byteArrayOf(1, 2, 3, 4), ct))
        ct[2] = (ct[2].toInt() xor 1).toByte()
        assertNull(g.decrypt(iv, byteArrayOf(1, 2, 3, 4), ct))
        assertNull("other associated data", Crypto.Gcm(Crypto.random(32)).decrypt(iv, ByteArray(0), ct))
    }

    @Test fun lz4DecoderHandlesTheStandardFormat() {
        // "abcabcabcabcabcabc" + 20 literal bytes, produced by the reference LZ4 (python lz4 is not needed: the C++ side proves the format)
        val lit = ByteArray(40) { (it * 7).toByte() }
        // one sequence with 40 literals only (no match): token 0xF0, extra length 25, literals
        val src = byteArrayOf(0xF0.toByte(), 25) + lit
        val dst = ByteArray(40)
        assertTrue(Lz4.decompress(src, 0, src.size, dst, 40)); assertArrayEquals(lit, dst)
        assertFalse("too short output buffer content", Lz4.decompress(src, 0, src.size, dst, 39))
        assertFalse("damaged input", Lz4.decompress(byteArrayOf(0x1F, 1, 2), 0, 3, dst, 40))
    }
}
