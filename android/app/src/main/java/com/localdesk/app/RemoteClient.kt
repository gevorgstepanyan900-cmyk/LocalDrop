package com.localdesk.app

import java.io.BufferedInputStream
import java.io.BufferedOutputStream
import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.IOException
import java.net.InetSocketAddress
import java.net.Socket
import java.util.concurrent.LinkedBlockingQueue

class ScreenInfo(val selected: Int, val monitors: List<IntArray>, val streamW: Int, val streamH: Int, val scale: Int)

/**
 * One connection to a LocalDesk host: login, receiving the picture, sending the input. Pure Kotlin (no Android classes).
 * Input is sent by its own thread: the screen thread never waits for the network, and a burst of mouse moves is
 * squeezed into the newest position (no queue = no delay).
 */
class RemoteClient(private val me: Identity, jpeg: JpegDecoder, private val listener: Listener) {
    interface Listener {
        fun onLoggedIn(hostName: String, pairKey: ByteArray)
        fun onLoginFailed(reason: Int, retryAfterSec: Int)
        fun onScreenInfo(info: ScreenInfo)
        fun onFrame(decoder: FrameDecoder)  // on the network thread, right after the picture was updated (`decoder.dirty`)
        fun onCursor(x: Int, y: Int, shape: Int, visible: Boolean)
        fun onLatency(ms: Int)
        fun onClosed(reason: String)
        fun onModeFail(reason: Int) {}
        fun onPhoneAck(id: Long) {}
    }

    val decoder = FrameDecoder(jpeg)
    @Volatile var readTimeoutMs = 12000
    @Volatile var discoveryPort = P.DISCOVERY_PORT
    @Volatile var expectedHostId = ""          // the PC we want (only it answers a "connect back" request)
    @Volatile var invited: Socket? = null      // a connection the PC opened to us (it called)
    @Volatile var directError = ""             // why the direct connection failed (shown to the person)
        private set
    @Volatile var backFailed = false
        private set
    @Volatile var hostId = ""  // known after the handshake
        private set
    @Volatile var info: ScreenInfo? = null
        private set

    private class Out(val type: Int, val payload: ByteArray)

    private val outbox = LinkedBlockingQueue<Out>()
    @Volatile private var ch: SecureChannel? = null
    @Volatile private var socket: Socket? = null
    @Volatile private var closed = false
    @Volatile private var moveX = 0
    @Volatile private var moveY = 0
    @Volatile private var moveQueued = false
    private val moveLock = Any()
    private val MOVE = Out(-1, ByteArray(0))
    @Volatile private var pingAt = 0L

    fun connect(host: String, port: Int, mode: Int, secret: ByteArray, wantPair: Boolean) {
        Thread({ run(host, port, mode, secret, wantPair) }, "desk-net").start()
    }

    fun close() {
        closed = true
        try { socket?.close() } catch (_: Exception) {}
        outbox.offer(Out(-2, ByteArray(0)))
    }

    private fun run(host: String, port: Int, mode: Int, secret: ByteArray, wantPair: Boolean) {
        var reason = "closed"
        try {
            var s = invited ?: Socket()
            socket = s
            if (invited == null) {
                try {
                    s.connect(InetSocketAddress(host, port), 2500)
                } catch (e: IOException) {  // blocked on the PC? then the PC connects to us
                    directError = e.message ?: e.javaClass.simpleName
                    if (closed) throw e
                    val back = ConnectBack.connect(host, discoveryPort, me.id, expectedHostId, 12000) { closed }
                    if (back == null) { backFailed = true; throw e }
                    s = back
                    socket = s
                }
            }
            s.tcpNoDelay = true
            try { s.receiveBufferSize = 1 shl 20; s.sendBufferSize = 1 shl 18 } catch (_: Exception) {}
            s.soTimeout = 15000
            val inp = DataInputStream(BufferedInputStream(s.getInputStream(), 1 shl 16))
            val out = DataOutputStream(BufferedOutputStream(s.getOutputStream(), 1 shl 16))
            val channel = SecureChannel(inp, out)
            val hs = Handshake.asClient(inp, out, me, channel)
            hostId = Crypto.toHex(hs.peerId)
            val login = Auth.login(channel, hs, me, mode, secret, wantPair)
            if (!login.ok) {
                listener.onLoginFailed(login.failReason, login.retryAfterSec)
                reason = "login"
                return
            }
            ch = channel
            s.soTimeout = readTimeoutMs  // the app pings every 2 s: silence this long means the PC is gone
            val writer = Thread({ writeLoop(channel) }, "desk-out")
            writer.start()
            listener.onLoggedIn(login.hostName, login.pairKey)
            while (!closed) {
                val m = channel.recv()
                when (m.type) {
                    P.M_FRAME -> {
                        if (!decoder.apply(m.payload)) throw IOException("damaged picture")
                        channel.send(P.M_ACK, BW().u32(decoder.lastFrame).bytes())
                        listener.onFrame(decoder)
                    }
                    P.M_SCREEN_INFO -> {
                        val r = BR(m.payload)
                        val sel = r.u8(); val n = r.u8()
                        val mons = ArrayList<IntArray>()
                        for (i in 0 until n) mons.add(intArrayOf(r.i32(), r.i32(), r.i32(), r.i32(), r.u8()))
                        val si = ScreenInfo(sel, mons, r.u16(), r.u16(), r.u8())
                        if (r.ok) { info = si; listener.onScreenInfo(si) }
                    }
                    P.M_CURSOR -> {
                        val r = BR(m.payload)
                        val x = r.i32(); val y = r.i32(); val shape = r.u8(); val vis = r.u8() != 0
                        if (r.ok) listener.onCursor(x, y, shape, vis)
                    }
                    P.M_MODE_FAIL -> listener.onModeFail(if (m.payload.isNotEmpty()) m.payload[0].toInt() else 0)
                    P.M_PHONE_ACK -> listener.onPhoneAck(BR(m.payload).u32())
                    P.M_PONG -> if (pingAt != 0L) { listener.onLatency((System.nanoTime() / 1000000 - pingAt).toInt()); pingAt = 0 }
                }
            }
        } catch (e: Exception) {
            reason = if (closed) "closed" else (e.message ?: e.javaClass.simpleName)
        } finally {
            closed = true
            try { socket?.close() } catch (_: Exception) {}
            outbox.offer(Out(-2, ByteArray(0)))
            if (reason != "login") listener.onClosed(reason)
        }
    }

    private fun writeLoop(channel: SecureChannel) {
        try {
            while (true) {
                val o = outbox.take()
                if (o.type == -2 || closed) break
                if (o === MOVE) {
                    val x: Int; val y: Int
                    synchronized(moveLock) { x = moveX; y = moveY; moveQueued = false }
                    channel.send(P.M_MOUSE_ABS, BW().i32(x).i32(y).bytes())
                } else {
                    channel.send(o.type, o.payload)
                }
            }
        } catch (_: Exception) {
            close()
        }
    }

    private fun queue(type: Int, payload: ByteArray) {
        synchronized(moveLock) { moveQueued = false }  // a later move must come after this event
        outbox.offer(Out(type, payload))
    }

    // ------------------------------------------------------------------ input (any thread)
    fun mouseAbs(x: Int, y: Int) {
        synchronized(moveLock) {
            moveX = x; moveY = y
            if (!moveQueued) { moveQueued = true; outbox.offer(MOVE) }
        }
    }
    fun mouseButton(button: Int, down: Boolean) = queue(P.M_MOUSE_BTN, BW().u8(button).u8(if (down) 1 else 0).bytes())
    fun wheel(dx: Int, dy: Int) = queue(P.M_WHEEL, BW().u16(dx and 0xFFFF).u16(dy and 0xFFFF).bytes())
    fun key(vk: Int, scan: Int, up: Boolean, extended: Boolean) =
        queue(P.M_KEY, BW().u16(vk).u16(scan).u8((if (up) 1 else 0) or (if (extended) 2 else 0)).bytes())
    fun text(s: String) { if (s.isNotEmpty()) queue(P.M_TEXT, BW().str(s).bytes()) }
    fun keyChar(codePoint: Int, mods: Int) = queue(P.M_KEYCHAR, BW().u32(codePoint.toLong()).u8(mods).bytes())
    fun releaseAll() = queue(P.M_RELEASE_ALL, ByteArray(0))
    fun setQuality(quality: Int, fps: Int, half: Boolean) = queue(P.M_SET_QUALITY, BW().u8(quality).u8(fps).u8(if (half) 1 else 0).bytes())
    fun selectMonitor(i: Int) = queue(P.M_SELECT_MONITOR, BW().u8(i).bytes())
    fun requestFull() = queue(P.M_REQUEST_FULL, ByteArray(0))
    fun setMode(mode: Int) = queue(P.M_MODE, byteArrayOf(mode.toByte()))
    fun phoneFrame(id: Long, w: Int, h: Int, jpeg: ByteArray) = queue(P.M_PHONE_FRAME, BW().u32(id).u16(w).u16(h).raw(jpeg).bytes())
    fun extendDisplay() = queue(P.M_EXTEND, ByteArray(0))  // ask the PC to use a second screen as its own area
    fun ping() { pingAt = System.nanoTime() / 1000000; queue(P.M_PING, BW().u32(1).bytes()) }
}
