package com.localdrop.app

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.util.zip.CRC32

class ProtocolTest {
    private fun dev(seed: Int, name: String, platform: Char) =
        DeviceInfo(ByteArray(16) { (seed + it).toByte() }, name, platform)

    private fun vectors(name: String): List<String> {
        val dir = System.getProperty("ld.vectors") ?: "../../testvectors"
        val text = File(dir, name).readText(Charsets.UTF_8)
        val lines = text.split("\n").toMutableList()
        if (lines.isNotEmpty() && lines.last().isEmpty()) lines.removeAt(lines.size - 1)  // the last line break
        return lines
    }

    @Test fun crc32IsTheStandardOne() {
        val c = CRC32(); c.update("123456789".toByteArray())
        assertEquals(0xCBF43926L, c.value)
    }

    @Test fun hexRoundTrip() {
        val b = byteArrayOf(0x00, 0xAB.toByte(), 0x7F, 0xFF.toByte())
        assertEquals("00ab7fff", toHex(b))
        assertArrayEquals(b, fromHex("00AB7fFF", 4))
        assertNull(fromHex("00ab7f", 4)); assertNull(fromHex("zzab7fff", 4))
    }

    @Test fun numbersAreBigEndian() {
        val w = Wr(); w.u8(1); w.u16(0x0203); w.u32(0x04050607); w.u64(0x08090A0B0C0D0E0FL); w.str("h\u00e9")
        val expect = byteArrayOf(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0, 3, 'h'.code.toByte(), 0xC3.toByte(), 0xA9.toByte())
        assertArrayEquals(expect, w.bytes())
        val r = Rd(w.bytes().copyOf(w.bytes().size - 1)); r.u8(); r.u16(); r.u32(); r.u64(); r.str()
        assertFalse("reading past the end is detected", r.ok)
    }

    @Test fun sanitizeRules() {
        assertEquals("a_b_c_d_e_f_g_h", sanitizeComponent("a<b>c:d\"e|f?g*h"))
        assertEquals("a_b", sanitizeComponent("a\\b"))
        assertEquals("_CON", sanitizeComponent("CON")); assertEquals("_con.txt", sanitizeComponent("con.txt")); assertEquals("_Nul", sanitizeComponent("Nul"))
        assertEquals("_COM1", sanitizeComponent("COM1")); assertEquals("_lpt9.log", sanitizeComponent("lpt9.log"))
        assertEquals("COM10", sanitizeComponent("COM10")); assertEquals("COM0", sanitizeComponent("COM0"))
        assertEquals("name", sanitizeComponent("name. . ")); assertEquals("lead", sanitizeComponent("  lead"))
        assertEquals("_", sanitizeComponent("")); assertEquals("_", sanitizeComponent("..."))
        assertEquals("a_b", sanitizeComponent("a\u0001b"))
        val cut = sanitizeComponent("\u0561".repeat(150))
        val bytes = cut.toByteArray(Charsets.UTF_8)
        assertTrue(bytes.size <= 200 && bytes.size % 2 == 0 && cut.all { it == '\u0561' })
    }

    @Test fun safePathRules() {
        assertEquals(listOf("a", "b", "c.txt"), safePath("a/b/c.txt"))
        assertNull(safePath("/etc/passwd")); assertNull(safePath("//server/share")); assertNull(safePath("../x")); assertNull(safePath("a/../b")); assertNull(safePath("a/.."))
        assertNull(safePath("a//b")); assertNull(safePath("a/./b")); assertNull(safePath("a/b/")); assertNull(safePath(""))
        assertNull(safePath("a\u0000b"))
        assertEquals("C_", safePath("C:/Windows/x")!![0])
        assertEquals(1, safePath("..\\..\\x")!!.size)
        assertEquals("_CON", safePath("dir/CON")!![1])
        assertNull(safePath("d/".repeat(65) + "f")); assertNull(safePath("x".repeat(1025)))
    }

    @Test fun helloRoundTrip() {
        val d = dev(9, "My|Phone\n", 'A')
        val back = decodeHello(encodeHello(d))!!
        assertEquals(d, back); assertEquals("My_Phone_", back.name); assertEquals('A', back.platform)
        val bad = encodeHello(d); bad[0] = 'X'.code.toByte()
        val badVer = encodeHello(d); badVer[4] = 2
        assertNull(decodeHello(bad)); assertNull(decodeHello(badVer)); assertNull(decodeHello(encodeHello(d).copyOf(10)))
    }

    @Test fun offerRoundTripAndAttacks() {
        val es = listOf(Entry(true, "Dir", 0, 0), Entry(false, "Dir/a.txt", 5, 1700000000123L), Entry(false, "b.bin", 7, -5))
        val o = decodeOffer(encodeOffer(42, es))!!
        assertEquals(42L, o.transferId); assertEquals(12L, o.totalBytes); assertEquals(3, o.entries.size)
        assertEquals(1700000000123L, o.entries[1].mtimeMs); assertTrue(o.entries[0].isDir)
        assertNull("'..'", decodeOffer(encodeOffer(1, listOf(Entry(false, "../evil", 1, 0)))))
        val raw = encodeOffer(1, es); raw[12] = (raw[12].toInt() xor 1).toByte()
        assertNull("wrong total", decodeOffer(raw))
        assertNull("trailing bytes", decodeOffer(encodeOffer(1, es) + byteArrayOf(0)))
        val w = Wr(); w.u64(1); w.u32(0x7FFFFFFFL); w.u64(0)
        assertNull("billions of entries", decodeOffer(w.bytes()))
        assertNull("overflow", decodeOffer(encodeOffer(1, listOf(Entry(false, "x", Long.MAX_VALUE, 0), Entry(false, "y", 10, 0)))))
        assertNull("negative size", decodeOffer(encodeOffer(1, listOf(Entry(false, "x", -1, 0)))))
    }

    @Test fun discoveryLines() {
        val d = dev(3, "Anna's PC", 'W')
        val line = makeDiscovery(d, 47812)
        val (back, port) = parseDiscovery(line)!!
        assertTrue(line.startsWith("LDRP1|")); assertEquals(d, back); assertEquals(47812, port); assertEquals("Anna's PC", back.name)
        val hex = d.idHex
        for (bad in listOf("hello", "LDRP1|zz|1|W|n", "LDRP1|$hex|0|W|n", "LDRP1|$hex|70000|W|n", "LDRP1|$hex|80|WW|n")) assertNull(bad, parseDiscovery(bad))
        assertEquals("Device", cleanName("   ")); assertEquals(64, cleanName("x".repeat(100)).length)
        val reply = makeDiscovery(d, 47812, true)
        assertTrue(reply.startsWith("LDRP1R|")); assertTrue(parseDiscovery(reply)!!.reply); assertFalse(parseDiscovery(line)!!.reply)
    }

    @Test fun pullRequestFormat() {
        val id = ByteArray(16) { it.toByte() }
        val line = makePull(id, 47812, 0x0123456789abcdefL)
        assertEquals("LDRP1P|000102030405060708090a0b0c0d0e0f|47812|0123456789abcdef", line)
        val p = parsePull(line)!!
        assertArrayEquals(id, p.id); assertEquals(47812, p.port); assertEquals(0x0123456789abcdefL, p.token)
        val neg = parsePull(makePull(id, 1, -1L))!!
        assertEquals(-1L, neg.token)
        for (bad in listOf("LDRP1P|zz|1|0123456789abcdef", "LDRP1P|000102030405060708090a0b0c0d0e0f|0|0123456789abcdef",
            "LDRP1P|000102030405060708090a0b0c0d0e0f|80|0123", "LDRP1|000102030405060708090a0b0c0d0e0f|80|W|x", "LDRP1P|x")) assertNull(bad, parsePull(bad))
    }

    // ---- the most important cross-check: the C++ implementation decides what is right
    @Test fun pathsAgreeWithTheCppImplementation() {
        val inputs = vectors("inputs_paths.txt"); val expected = vectors("expected_paths.txt")
        assertEquals(expected.size, inputs.size)
        for (i in inputs.indices) {
            val got = safePath(inputs[i])?.joinToString("/") ?: "REJECT"
            assertEquals("path #$i '${inputs[i]}'", expected[i], got)
        }
    }

    @Test fun namesAgreeWithTheCppImplementation() {
        val inputs = vectors("inputs_names.txt"); val expected = vectors("expected_names.txt")
        assertEquals(expected.size, inputs.size)
        for (i in inputs.indices) assertEquals("name #$i", expected[i], cleanName(inputs[i]))
    }

    @Test fun helloBytesAgreeWithTheCppFormat() {
        // fixed bytes written by hand from PROTOCOL.md: "LDRP" 01 id[16]=00..0f 'A' len=3 "Abc"
        val d = DeviceInfo(ByteArray(16) { it.toByte() }, "Abc", 'A')
        val expect = "4c44525001" + "000102030405060708090a0b0c0d0e0f" + "41" + "0003" + "416263"
        assertEquals(expect, toHex(encodeHello(d)))
        assertNotNull(decodeHello(fromHex(expect, expect.length / 2)!!))
    }
}
