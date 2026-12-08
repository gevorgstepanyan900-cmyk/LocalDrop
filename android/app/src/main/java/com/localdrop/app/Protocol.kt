package com.localdrop.app

import java.io.ByteArrayOutputStream
import java.io.DataOutputStream

/** LocalDrop wire protocol v1 (see PROTOCOL.md). Pure Kotlin: no Android classes, tested on the JVM. */
object Proto {
    const val DISCOVERY_PORT = 47811
    const val DEFAULT_TCP_PORT = 47812
    const val VERSION = 1
    const val CHUNK = 256 * 1024
    const val MAX_CONTROL = 128 * 1024 * 1024
    const val MAX_ENTRIES = 1_000_000

    const val M_HELLO = 1
    const val M_HELLO_ACK = 2
    const val M_OFFER = 3
    const val M_ACCEPT = 4
    const val M_REJECT = 5
    const val M_DONE = 6
    /** First message of a connection that the RECEIVER opened ("connect back"): payload = token:u64. The side that accepted it then acts as the sender. */
    const val M_PULL = 7

    const val R_DECLINED = 0
    const val R_BUSY = 1
    const val R_BAD_REQUEST = 2
    const val R_NO_SPACE = 3
    const val R_VERSION = 4

    const val D_OK = 0
    const val D_IO_ERROR = 1
    const val D_CHECKSUM = 2
    const val D_PROTOCOL = 3
}

class DeviceInfo(val id: ByteArray, val name: String, val platform: Char) {
    val idHex: String get() = toHex(id)
    override fun equals(other: Any?) = other is DeviceInfo && other.id.contentEquals(id)
    override fun hashCode() = id.contentHashCode()
}

class Entry(val isDir: Boolean, val path: String, val size: Long, val mtimeMs: Long)

class Incoming(val peer: DeviceInfo, val entries: List<Entry>, val totalBytes: Long, val transferId: Long) {
    val fileCount: Int = entries.count { !it.isDir }
}

class Offer(val transferId: Long, val entries: List<Entry>, val totalBytes: Long)

/** A parsed discovery packet: `reply` = a direct answer to an announcement (never answered again). */
class Announce(val device: DeviceInfo, val port: Int, val reply: Boolean) {
    operator fun component1() = device
    operator fun component2() = port
}

// ------------------------------------------------------------------ bytes
fun toHex(b: ByteArray): String {
    val d = "0123456789abcdef"
    val sb = StringBuilder(b.size * 2)
    for (x in b) {
        val v = x.toInt() and 0xFF
        sb.append(d[v shr 4]).append(d[v and 15])
    }
    return sb.toString()
}

fun fromHex(s: String, n: Int): ByteArray? {
    if (s.length != n * 2) return null
    val out = ByteArray(n)
    for (i in 0 until n) {
        val h = Character.digit(s[2 * i], 16)
        val l = Character.digit(s[2 * i + 1], 16)
        if (h < 0 || l < 0) return null
        out[i] = (h shl 4 or l).toByte()
    }
    return out
}

/** Big-endian writer. */
class Wr {
    private val bos = ByteArrayOutputStream()
    private val d = DataOutputStream(bos)
    fun u8(v: Int) = d.writeByte(v)
    fun u16(v: Int) = d.writeShort(v)
    fun u32(v: Long) = d.writeInt(v.toInt())
    fun u64(v: Long) = d.writeLong(v)
    fun raw(b: ByteArray) = d.write(b)
    fun str(s: String) {
        val b = s.toByteArray(Charsets.UTF_8)
        val n = minOf(b.size, 65535)
        d.writeShort(n)
        d.write(b, 0, n)
    }
    fun bytes(): ByteArray = bos.toByteArray()
}

/** Big-endian reader; `ok` turns false when something is missing (never throws). */
class Rd(private val b: ByteArray) {
    private var p = 0
    var ok = true
        private set
    val left: Int get() = b.size - p
    fun u8(): Int { if (p >= b.size) { ok = false; return 0 }; return b[p++].toInt() and 0xFF }
    fun u16(): Int { val h = u8(); return h shl 8 or u8() }
    fun u32(): Long { val h = u16().toLong(); return h shl 16 or u16().toLong() }
    fun u64(): Long { val h = u32(); return h shl 32 or u32() }
    fun raw(n: Int): ByteArray? {
        if (n < 0 || left < n) { ok = false; return null }
        val r = b.copyOfRange(p, p + n); p += n; return r
    }
    fun str(): String {
        val n = u16()
        val r = raw(n) ?: return ""
        return String(r, Charsets.UTF_8)
    }
}

// ------------------------------------------------------------------ names and paths
private fun isAsciiSpaceOrDot(b: Byte) = b == ' '.code.toByte() || b == '.'.code.toByte()

private fun cutUtf8(b: ByteArray, max: Int): ByteArray {
    if (b.size <= max) return b
    var cut = max
    while (cut > 0 && (b[cut].toInt() and 0xC0) == 0x80) cut--
    return b.copyOfRange(0, cut)
}

/** Same rules as the C++ side: works on the UTF-8 bytes. */
fun sanitizeComponent(input: String): String {
    val src = input.toByteArray(Charsets.UTF_8)
    val bad = "<>:\"/\\|?*"
    val t = ByteArray(src.size)
    for (i in src.indices) {
        val c = src[i].toInt() and 0xFF
        t[i] = if (c < 0x20 || c == 0x7F || (c < 0x80 && bad.indexOf(c.toChar()) >= 0)) '_'.code.toByte() else src[i]
    }
    var end = t.size
    while (end > 0 && isAsciiSpaceOrDot(t[end - 1])) end--
    var start = 0
    while (start < end && t[start] == ' '.code.toByte()) start++
    var out = t.copyOfRange(start, end)
    if (out.isEmpty()) return "_"
    val dot = out.indexOf('.'.code.toByte())
    var base = String(if (dot < 0) out else out.copyOfRange(0, dot), Charsets.ISO_8859_1).trimEnd(' ')
    base = buildString { for (ch in base) append(if (ch in 'a'..'z') ch - 32 else ch) }
    var reserved = base == "CON" || base == "PRN" || base == "AUX" || base == "NUL"
    if (!reserved && base.length == 4 && (base.startsWith("COM") || base.startsWith("LPT")) && base[3] in '1'..'9') reserved = true
    if (reserved) out = "_".toByteArray() + out
    if (out.size > 200) {
        out = cutUtf8(out, 200)
        var e = out.size
        while (e > 0 && isAsciiSpaceOrDot(out[e - 1])) e--
        out = out.copyOfRange(0, e)
        if (out.isEmpty()) return "_"
    }
    return String(out, Charsets.UTF_8)
}

/** Safe components of a wire path, or null when the path is dangerous (absolute, "..", empty part ...). */
fun safePath(wire: String): List<String>? {
    val raw = wire.toByteArray(Charsets.UTF_8)
    if (raw.isEmpty() || raw.size > 1024 || wire[0] == '/' || wire.indexOf('\u0000') >= 0) return null
    val out = ArrayList<String>()
    for (part in wire.split('/')) {
        if (part.isEmpty() || part == "." || part == "..") return null
        out.add(sanitizeComponent(part))
    }
    if (out.size > 64) return null
    return out
}

fun cleanName(name: String): String {
    val sb = StringBuilder()
    for (c in name) sb.append(if (c.code < 0x20 || c.code == 0x7F || c == '|') '_' else c)
    var s = sb.toString().trim(' ')
    val b = cutUtf8(s.toByteArray(Charsets.UTF_8), 64)
    s = String(b, Charsets.UTF_8)
    return if (s.isEmpty()) "Device" else s
}

// ------------------------------------------------------------------ messages
fun encodeHello(d: DeviceInfo): ByteArray {
    val w = Wr()
    w.raw("LDRP".toByteArray(Charsets.US_ASCII))
    w.u8(Proto.VERSION)
    w.raw(d.id)
    w.u8(d.platform.code)
    w.str(cleanName(d.name))
    return w.bytes()
}

fun decodeHello(payload: ByteArray): DeviceInfo? {
    val r = Rd(payload)
    val magic = r.raw(4) ?: return null
    if (!magic.contentEquals("LDRP".toByteArray(Charsets.US_ASCII))) return null
    if (r.u8() != Proto.VERSION) return null
    val id = r.raw(16) ?: return null
    val platform = r.u8()
    val name = cleanName(r.str())
    if (!r.ok) return null
    return DeviceInfo(id, name, platform.toChar())
}

fun encodeOffer(transferId: Long, entries: List<Entry>): ByteArray {
    val w = Wr()
    var total = 0L
    for (e in entries) if (!e.isDir) total += e.size
    w.u64(transferId)
    w.u32(entries.size.toLong())
    w.u64(total)
    for (e in entries) {
        w.u8(if (e.isDir) 1 else 0)
        w.str(e.path)
        w.u64(if (e.isDir) 0 else e.size)
        w.u64(e.mtimeMs)
    }
    return w.bytes()
}

/** Also checks every path and the sum of the sizes (null = refuse the offer). */
fun decodeOffer(payload: ByteArray): Offer? {
    val r = Rd(payload)
    val tid = r.u64()
    val count = r.u32()
    val declared = r.u64()
    if (!r.ok || count > Proto.MAX_ENTRIES || count * 19 > r.left) return null
    val list = ArrayList<Entry>(count.toInt())
    var sum = 0L
    for (i in 0 until count.toInt()) {
        val kind = r.u8()
        val path = r.str()
        val size = r.u64()
        val mtime = r.u64()
        if (!r.ok || kind > 1) return null
        val isDir = kind == 1
        if (size < 0) return null
        if (isDir && size != 0L) return null
        if (safePath(path) == null) return null
        if (!isDir) {
            if (sum + size < sum) return null
            sum += size
        }
        list.add(Entry(isDir, path, size, mtime))
    }
    if (r.left != 0 || sum != declared) return null
    return Offer(tid, list, sum)
}

// ------------------------------------------------------------------ "please connect back to me" (UDP)
/** "LDRP1P|<id>|<tcp port>|<token: 16 hex digits>": the sender cannot open a connection to the receiver and asks it to connect back. */
class PullRequest(val id: ByteArray, val port: Int, val token: Long)

fun makePull(id: ByteArray, tcpPort: Int, token: Long): String = "LDRP1P|" + toHex(id) + "|" + tcpPort + "|" + String.format("%016x", token)

fun parsePull(line: String): PullRequest? {
    val p = line.split('|')
    if (p.size != 4 || p[0] != "LDRP1P") return null
    val id = fromHex(p[1], 16) ?: return null
    if (p[2].isEmpty() || p[2].length > 5 || !p[2].all { it in '0'..'9' }) return null
    val port = p[2].toInt()
    if (port < 1 || port > 65535) return null
    val t = fromHex(p[3], 8) ?: return null
    var token = 0L
    for (b in t) token = token shl 8 or (b.toLong() and 0xFF)
    return PullRequest(id, port, token)
}

// ------------------------------------------------------------------ discovery line
fun makeDiscovery(d: DeviceInfo, tcpPort: Int, reply: Boolean = false): String =
    (if (reply) "LDRP1R|" else "LDRP1|") + d.idHex + "|" + tcpPort + "|" + d.platform + "|" + cleanName(d.name)

fun parseDiscovery(line: String): Announce? {
    if (line.toByteArray(Charsets.UTF_8).size > 200) return null
    val parts = ArrayList<String>()
    var start = 0
    for (i in 0 until 4) {
        val bar = line.indexOf('|', start)
        if (bar < 0) return null
        parts.add(line.substring(start, bar))
        start = bar + 1
    }
    parts.add(line.substring(start))
    if (parts[0] != "LDRP1" && parts[0] != "LDRP1R") return null
    val id = fromHex(parts[1], 16) ?: return null
    val ps = parts[2]
    if (ps.isEmpty() || ps.length > 5 || !ps.all { it in '0'..'9' }) return null
    val port = ps.toInt()
    if (port < 1 || port > 65535) return null
    if (parts[3].length != 1) return null
    return Announce(DeviceInfo(id, cleanName(parts[4]), parts[3][0]), port, parts[0] == "LDRP1R")
}
