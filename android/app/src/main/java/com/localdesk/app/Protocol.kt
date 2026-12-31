package com.localdesk.app

import java.io.ByteArrayOutputStream
import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.IOException

/** LocalDesk protocol (see PROTOCOL.md). Pure Kotlin: no Android classes, tested on the JVM against the C++ host. */
object P {
    const val DISCOVERY_PORT = 47813
    const val TCP_PORT = 47814
    const val PHONE_PORT = 47815  // the phone listens here for a calling PC
    const val VERSION = 1
    const val MAX_RECORD = 32 * 1024 * 1024

    const val H_HELLO = 1
    const val H_HELLO_ACK = 2

    const val M_AUTH_OK = 0x01
    const val M_AUTH_FAIL = 0x02
    const val M_FRAME = 0x10
    const val M_CURSOR = 0x11
    const val M_SCREEN_INFO = 0x12
    const val M_PONG = 0x13
    const val M_AUTH = 0x20
    const val M_ACK = 0x21
    const val M_MOUSE_ABS = 0x30
    const val M_MOUSE_BTN = 0x31
    const val M_WHEEL = 0x32
    const val M_KEY = 0x33
    const val M_TEXT = 0x34
    const val M_KEYCHAR = 0x35
    const val M_RELEASE_ALL = 0x36
    const val M_SET_QUALITY = 0x40
    const val M_SELECT_MONITOR = 0x41
    const val M_REQUEST_FULL = 0x42
    const val M_PING = 0x43
    const val M_EXTEND = 0x44
    const val M_MODE = 0x45
    const val M_PHONE_FRAME = 0x50
    const val M_MODE_FAIL = 0x14
    const val M_PHONE_ACK = 0x15

    // what this connection is for, chosen before it starts
    const val MODE_MAIN = 1
    const val MODE_SECOND = 2
    const val MODE_MIRROR = 3
    const val MF_NO_SECOND_SCREEN = 1
    const val MF_SECOND_SCREEN_GONE = 2

    const val AUTH_PIN = 0
    const val AUTH_PAIRED = 1

    const val F_BAD_PIN = 1
    const val F_LOCKED = 2
    const val F_UNKNOWN_DEVICE = 3
    const val F_BUSY = 4
    const val F_VERSION = 5
}

/** Big-endian writer. */
class BW {
    private val bos = ByteArrayOutputStream()
    private val d = DataOutputStream(bos)
    fun u8(v: Int) = apply { d.writeByte(v) }
    fun u16(v: Int) = apply { d.writeShort(v) }
    fun u32(v: Long) = apply { d.writeInt(v.toInt()) }
    fun i32(v: Int) = apply { d.writeInt(v) }
    fun raw(b: ByteArray) = apply { d.write(b) }
    fun str(s: String) = apply {
        val b = s.toByteArray(Charsets.UTF_8)
        val n = minOf(b.size, 65535)
        d.writeShort(n)
        d.write(b, 0, n)
    }
    fun bytes(): ByteArray = bos.toByteArray()
}

/** Big-endian reader; `ok` turns false when something is missing (never throws). */
class BR(private val b: ByteArray, private var p: Int = 0, private val end: Int = b.size) {
    var ok = true
        private set
    val left: Int get() = end - p
    fun u8(): Int { if (p >= end) { ok = false; return 0 }; return b[p++].toInt() and 0xFF }
    fun u16(): Int { val h = u8(); return h shl 8 or u8() }
    fun i16(): Int = u16().toShort().toInt()
    fun u32(): Long { val h = u16().toLong(); return h shl 16 or u16().toLong() }
    fun i32(): Int = u32().toInt()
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

class Identity(val id: ByteArray, val name: String)

class HandshakeOut(val peerId: ByteArray, val peerName: String, val transcript: ByteArray)

class Msg(val type: Int, val payload: ByteArray)

/** Encrypted records: len u32 | AES-GCM(type u8 | payload) | tag 16. Counters make every nonce unique and order matters. */
class SecureChannel(private val input: DataInputStream, private val output: DataOutputStream) {
    private lateinit var sendG: Crypto.Gcm
    private lateinit var recvG: Crypto.Gcm
    private lateinit var sIv: ByteArray
    private lateinit var rIv: ByteArray
    private var sCtr = 0L
    private var rCtr = 0L

    fun setKeys(sendKey: ByteArray, sendIv: ByteArray, recvKey: ByteArray, recvIv: ByteArray) {
        sendG = Crypto.Gcm(sendKey); recvG = Crypto.Gcm(recvKey)
        sIv = sendIv; rIv = recvIv
        sCtr = 0; rCtr = 0
    }

    private fun nonce(iv: ByteArray, ctr: Long): ByteArray {
        val n = iv.copyOf()
        for (i in 0 until 8) n[11 - i] = (n[11 - i].toInt() xor (ctr ushr (8 * i)).toInt()).toByte()
        return n
    }

    @Synchronized
    @Throws(IOException::class)
    fun send(type: Int, payload: ByteArray = ByteArray(0)) {
        val plain = ByteArray(payload.size + 1)
        plain[0] = type.toByte()
        System.arraycopy(payload, 0, plain, 1, payload.size)
        val len = plain.size + 16
        require(len <= P.MAX_RECORD)
        val hdr = byteArrayOf((len ushr 24).toByte(), (len ushr 16).toByte(), (len ushr 8).toByte(), len.toByte())
        val ct = sendG.encrypt(nonce(sIv, sCtr++), hdr, plain)
        output.write(hdr)
        output.write(ct)
        output.flush()
    }

    /** Throws IOException when the connection is closed or a record is damaged / forged. */
    @Throws(IOException::class)
    fun recv(): Msg {
        val len = input.readInt()
        if (len < 17 || len > P.MAX_RECORD) throw IOException("bad record length")
        val hdr = byteArrayOf((len ushr 24).toByte(), (len ushr 16).toByte(), (len ushr 8).toByte(), len.toByte())
        val ct = ByteArray(len)
        input.readFully(ct)
        val plain = recvG.decrypt(nonce(rIv, rCtr++), hdr, ct) ?: throw IOException("record refused (wrong key or changed)")
        return Msg(plain[0].toInt() and 0xFF, plain.copyOfRange(1, plain.size))
    }
}

object Handshake {
    private fun helloBytes(me: Identity, pub: ByteArray, nonce: ByteArray): ByteArray =
        BW().raw("LDSK".toByteArray(Charsets.US_ASCII)).u8(P.VERSION).raw(me.id).str(me.name.take(64)).raw(pub).raw(nonce).bytes()

    private class Hello(val id: ByteArray, val name: String, val pub: ByteArray)

    private fun parseHello(b: ByteArray): Hello? {
        val r = BR(b)
        val magic = r.raw(4) ?: return null
        if (!magic.contentEquals("LDSK".toByteArray(Charsets.US_ASCII))) return null
        if (r.u8() != P.VERSION) return null
        val id = r.raw(16) ?: return null
        val name = r.str()
        val pub = r.raw(32) ?: return null
        r.raw(16) ?: return null
        return if (r.ok && r.left == 0) Hello(id, name, pub) else null
    }

    private fun sendPlain(out: DataOutputStream, type: Int, p: ByteArray) {
        out.writeByte(type); out.writeInt(p.size); out.write(p); out.flush()
    }

    private fun recvPlain(inp: DataInputStream): Pair<Int, ByteArray> {
        val type = inp.readUnsignedByte()
        val len = inp.readInt()
        if (len < 0 || len > 4096) throw IOException("bad hello")
        val b = ByteArray(len)
        inp.readFully(b)
        return Pair(type, b)
    }

    /** X25519 key exchange; afterwards `ch` is ready (keys set). */
    @Throws(IOException::class)
    fun asClient(inp: DataInputStream, out: DataOutputStream, me: Identity, ch: SecureChannel): HandshakeOut {
        val priv = Crypto.random(32)
        val pub = Crypto.x25519Public(priv)
        val hello = helloBytes(me, pub, Crypto.random(16))
        sendPlain(out, P.H_HELLO, hello)
        val (type, ack) = recvPlain(inp)
        if (type != P.H_HELLO_ACK) throw IOException("unexpected reply")
        val h = parseHello(ack) ?: throw IOException("this is not a LocalDesk host (or a different version)")
        val shared = Crypto.x25519(priv, h.pub) ?: throw IOException("bad key")
        val transcript = Crypto.sha256(hello, ack)
        val prk = Crypto.hkdfExtract(transcript, shared)
        fun ex(info: String, n: Int) = Crypto.hkdfExpand(prk, info.toByteArray(Charsets.US_ASCII), n)
        ch.setKeys(ex("LDSK c2h key", 32), ex("LDSK c2h iv", 12), ex("LDSK h2c key", 32), ex("LDSK h2c iv", 12))
        return HandshakeOut(h.id, h.name, transcript)
    }
}

class ClientLogin(val ok: Boolean, val failReason: Int, val retryAfterSec: Int, val pairKey: ByteArray, val hostName: String)

object Auth {
    fun proof(secret: ByteArray, transcript: ByteArray, clientId: ByteArray): ByteArray =
        Crypto.hmacSha256(secret, "LDSK-auth".toByteArray(Charsets.US_ASCII) + transcript + clientId)

    @Throws(IOException::class)
    fun login(ch: SecureChannel, hs: HandshakeOut, me: Identity, mode: Int, secret: ByteArray, wantPair: Boolean): ClientLogin {
        ch.send(P.M_AUTH, BW().u8(mode).raw(proof(secret, hs.transcript, me.id)).u8(if (wantPair) 1 else 0).bytes())
        val m = ch.recv()
        val r = BR(m.payload)
        return when (m.type) {
            P.M_AUTH_OK -> {
                val key = r.raw(32) ?: ByteArray(32)
                val name = r.str()
                ClientLogin(r.ok, 0, 0, key, name)
            }
            P.M_AUTH_FAIL -> ClientLogin(false, r.u8(), r.u16(), ByteArray(32), "")
            else -> ClientLogin(false, 0, 0, ByteArray(32), "")
        }
    }
}
