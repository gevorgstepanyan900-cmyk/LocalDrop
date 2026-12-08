package com.localdrop.app

import java.io.BufferedInputStream
import java.io.BufferedOutputStream
import java.io.DataInputStream
import java.io.DataOutputStream
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.Inet4Address
import java.net.InetSocketAddress
import java.net.NetworkInterface
import java.net.ServerSocket
import java.net.Socket
import java.net.SocketTimeoutException
import java.util.concurrent.ConcurrentHashMap

/** Networking on plain java.net (no Android classes): works on Android 5+ and on the JVM (tests). */
class Peer(val device: DeviceInfo, val ip: String, val port: Int)

class Conn(val socket: Socket) : AutoCloseable {
    val input = DataInputStream(BufferedInputStream(socket.getInputStream(), Proto.CHUNK))
    val output = DataOutputStream(BufferedOutputStream(socket.getOutputStream(), Proto.CHUNK))
    fun abort() { try { socket.close() } catch (_: Exception) {} }
    override fun close() = abort()
}

object Net {
    fun configure(s: Socket) {
        s.tcpNoDelay = true
        try { s.receiveBufferSize = 1 shl 20; s.sendBufferSize = 1 shl 20 } catch (_: Exception) {}
    }

    fun connect(host: String, port: Int, timeoutMs: Int): Conn? = connectResult(host, port, timeoutMs).conn

    class Connected(val conn: Conn?, val error: String)

    /** Like connect, but also tells why it failed: "timeout", "refused", "unreachable" or the exception name. */
    fun connectResult(host: String, port: Int, timeoutMs: Int): Connected = try {
        val s = Socket()
        s.connect(InetSocketAddress(host, port), timeoutMs)
        configure(s)
        Connected(Conn(s), "")
    } catch (e: Exception) {
        val m = (e.message ?: "").lowercase()
        Connected(null, when {
            e is java.net.SocketTimeoutException || m.contains("timed out") -> "timeout"
            m.contains("refused") -> "refused"
            m.contains("unreachable") || m.contains("no route") -> "unreachable"
            else -> e.javaClass.simpleName
        })
    }

    data class Addr(val ip: String, val broadcast: String)

    /** Up, non-loopback IPv4 interfaces that have a broadcast address (Wi-Fi, Ethernet, hotspot). */
    fun localAddresses(): List<Addr> {
        val out = ArrayList<Addr>()
        try {
            for (ni in NetworkInterface.getNetworkInterfaces()) {
                if (!ni.isUp || ni.isLoopback) continue
                for (ia in ni.interfaceAddresses) {
                    val a = ia.address
                    val b = ia.broadcast
                    if (a is Inet4Address && b != null && !a.isLinkLocalAddress) out.add(Addr(a.hostAddress ?: continue, b.hostAddress ?: continue))
                }
            }
        } catch (_: Exception) {}
        return out
    }
}

/** Accepts connections in a background thread. */
class TcpServer(private val onConnection: (Conn) -> Unit) {
    private var server: ServerSocket? = null
    @Volatile private var running = false
    val port: Int get() = server?.localPort ?: 0

    fun start(port: Int): Boolean {
        stop()
        return try {
            val s = ServerSocket()
            s.reuseAddress = true
            s.bind(InetSocketAddress(port))
            server = s
            running = true
            Thread({
                while (running) {
                    try {
                        val c = s.accept()
                        Net.configure(c)
                        Thread({ try { onConnection(Conn(c)) } catch (_: Exception) {} }, "ld-incoming").start()
                    } catch (e: Exception) {
                        if (!running) break
                    }
                }
            }, "ld-accept").start()
            true
        } catch (e: Exception) {
            false
        }
    }

    fun stop() {
        running = false
        try { server?.close() } catch (_: Exception) {}
        server = null
    }
}

/** Announces this device (UDP broadcast every 2 s) and listens for the others. */
class Discovery(
    private val discoveryPort: Int = Proto.DISCOVERY_PORT,
    private val extraTargets: List<Pair<String, Int>> = emptyList(),  // for tests
) {
    @Volatile private var self: DeviceInfo? = null
    private var tcpPort = Proto.DEFAULT_TCP_PORT
    private val seen = ConcurrentHashMap<String, Pair<Peer, Long>>()
    @Volatile private var running = false
    private var socket: DatagramSocket? = null
    private var sender: Thread? = null
    private var receiver: Thread? = null
    @Volatile var onChange: (() -> Unit)? = null
    private val lastReply = HashMap<String, Long>()  // "ip:port" -> when we last answered it (no storms)

    fun start(me: DeviceInfo, tcp: Int): Boolean {
        stop()
        self = me
        tcpPort = tcp
        return try {
            val s = DatagramSocket(null)
            s.reuseAddress = true
            s.broadcast = true
            s.bind(InetSocketAddress(discoveryPort))
            s.soTimeout = 500
            socket = s
            running = true
            receiver = Thread({ receiveLoop(s) }, "ld-disc-rx").also { it.start() }
            sender = Thread({ sendLoop(s) }, "ld-disc-tx").also { it.start() }
            true
        } catch (e: Exception) {
            false
        }
    }

    fun updateSelf(me: DeviceInfo) { self = me }

    /** Asks `targetIp` to connect back to our TCP port with this token (unicast + broadcast: whichever gets through). */
    fun sendPull(token: Long, targetIp: String?) {
        val s = socket ?: return
        val me = self ?: return
        val data = makePull(me.id, tcpPort, token).toByteArray(Charsets.UTF_8)
        val targets = ArrayList<String>()
        if (targetIp != null) targets.add(targetIp)
        for (a in Net.localAddresses()) targets.add(a.broadcast)
        targets.add("255.255.255.255")
        for (host in targets) {
            try { s.send(DatagramPacket(data, data.size, java.net.InetAddress.getByName(host), discoveryPort)) } catch (_: Exception) {}
        }
        for ((host, port) in extraTargets) {
            try { s.send(DatagramPacket(data, data.size, java.net.InetAddress.getByName(host), port)) } catch (_: Exception) {}
        }
    }

    /** Opens the sockets again (the Wi-Fi network changed: the new socket must use it). */
    fun restart(): Boolean {
        val me = self ?: return false
        return start(me, tcpPort)
    }

    fun stop() {
        running = false
        try { socket?.close() } catch (_: Exception) {}
        socket = null
        try { sender?.join(1500) } catch (_: Exception) {}
        try { receiver?.join(1500) } catch (_: Exception) {}
        sender = null
        receiver = null
    }

    fun peers(): List<Peer> {
        val now = System.currentTimeMillis()
        val out = ArrayList<Peer>()
        for ((k, v) in seen) {
            if (now - v.second > 7000) seen.remove(k) else out.add(v.first)
        }
        return out.sortedBy { it.device.name.lowercase() }
    }

    private fun sendLoop(s: DatagramSocket) {
        var burst = 0
        while (running) {
            try {
                val me = self ?: break
                val data = makeDiscovery(me, tcpPort).toByteArray(Charsets.UTF_8)
                val targets = ArrayList<Pair<String, Int>>()
                for (a in Net.localAddresses()) targets.add(Pair(a.broadcast, discoveryPort))
                targets.add(Pair("255.255.255.255", discoveryPort))
                targets.addAll(extraTargets)
                for ((host, port) in targets) {
                    try { s.send(DatagramPacket(data, data.size, java.net.InetAddress.getByName(host), port)) } catch (_: Exception) {}
                }
            } catch (_: Exception) {}
            burst++
            try { Thread.sleep(if (burst < 3) 300 else 2000) } catch (_: InterruptedException) { break }
        }
    }

    private fun receiveLoop(s: DatagramSocket) {
        val buf = ByteArray(512)
        while (running) {
            try {
                val p = DatagramPacket(buf, buf.size)
                s.receive(p)
                val parsed = parseDiscovery(String(p.data, 0, p.length, Charsets.UTF_8)) ?: continue
                val me = self
                if (me != null && parsed.device == me) continue
                val ip = p.address.hostAddress ?: continue
                val key = parsed.device.idHex
                val old = seen[key]?.first
                val changed = old == null || old.ip != ip || old.port != parsed.port || old.device.name != parsed.device.name
                seen[key] = Pair(Peer(parsed.device, ip, parsed.port), System.currentTimeMillis())
                if (changed) onChange?.invoke()
                // A broadcast may reach only one of the two devices (router / phone filtering). A direct answer to the
                // sender nearly always gets through, so the announcing device finds us too.
                if (!parsed.reply && me != null) {
                    val who = ip + ":" + p.port
                    val now = System.currentTimeMillis()
                    val answer = synchronized(lastReply) {
                        val last = lastReply[who]
                        if (lastReply.size > 256) lastReply.clear()
                        if (last == null || now - last > 1500) { lastReply[who] = now; true } else false
                    }
                    if (answer) {
                        val data = makeDiscovery(me, tcpPort, true).toByteArray(Charsets.UTF_8)
                        try { s.send(DatagramPacket(data, data.size, p.address, p.port)) } catch (_: Exception) {}
                    }
                }
            } catch (e: SocketTimeoutException) {
                // look again
            } catch (e: Exception) {
                if (!running) break
            }
        }
    }
}
