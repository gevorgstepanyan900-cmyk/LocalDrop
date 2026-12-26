package com.localdesk.app

import java.io.DataInputStream
import java.io.IOException
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.Inet4Address
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.NetworkInterface
import java.net.ServerSocket
import java.net.Socket
import java.net.SocketTimeoutException
import java.util.concurrent.ConcurrentHashMap

class DeskHost(val id: String, val name: String, val ip: String, val port: Int)

/**
 * When the PC does not accept our connection (firewall or antivirus on the PC) we ask it by UDP to connect to us
 * instead. Only the direction of the TCP connection changes: handshake, encryption and PIN are the same.
 * The request goes to the PC's address AND to the whole network, from the discovery port: whichever gets through.
 */
object ConnectBack {
    fun connect(
        hostIp: String, discoveryPort: Int, clientId: ByteArray, hostId: String, timeoutMs: Int, cancelled: () -> Boolean,
    ): Socket? {
        val server = ServerSocket(0)
        var udp: DatagramSocket? = null
        try {
            server.soTimeout = 500
            val token = Crypto.toHex(Crypto.random(16))
            val msg = "LDSKP|${Crypto.toHex(clientId)}|${server.localPort}|$token|$hostId".toByteArray(Charsets.US_ASCII)
            udp = try {
                DatagramSocket(null).apply { reuseAddress = true; bind(InetSocketAddress(discoveryPort)) }
            } catch (e: IOException) {
                DatagramSocket()
            }
            udp.broadcast = true
            val targets = LinkedHashSet<String>()
            targets.add(hostIp)
            targets.addAll(DeskDiscovery.broadcasts())
            targets.add("255.255.255.255")
            val until = System.currentTimeMillis() + timeoutMs
            while (!cancelled() && System.currentTimeMillis() < until) {
                for (t in targets) {
                    try { udp.send(DatagramPacket(msg, msg.size, InetAddress.getByName(t), discoveryPort)) } catch (_: IOException) {}
                }
                val s = try { server.accept() } catch (e: SocketTimeoutException) { continue }
                val ours = try {
                    s.soTimeout = 3000
                    val b = ByteArray(36)
                    DataInputStream(s.getInputStream()).readFully(b)
                    String(b, Charsets.US_ASCII) == "LDSP$token"
                } catch (e: IOException) {
                    false
                }
                if (ours) return s
                s.close()
            }
            return null
        } finally {
            server.close()
            udp?.close()
        }
    }
}

/**
 * The PC calls the phone (the button "Connect" on the PC). This needs no connection from the phone to the PC at all.
 * "LDSI": the PC searches for phones, we tell our name.  "LDSC" + PC id + name: an invitation on this very connection.
 */
class CallListener(private val onCall: (hostId: String, hostName: String, ip: String, socket: Socket) -> Unit) {
    @Volatile private var server: ServerSocket? = null
    @Volatile var port = 0
        private set

    fun start(clientId: ByteArray, name: String, wantedPort: Int = P.PHONE_PORT): Boolean {
        stop()
        val s = try {
            ServerSocket().apply { reuseAddress = true; bind(InetSocketAddress(wantedPort)) }
        } catch (e: IOException) {
            try { ServerSocket(0) } catch (e2: IOException) { return false }
        }
        server = s
        port = s.localPort
        Thread({
            while (!s.isClosed) {
                val c = try { s.accept() } catch (e: IOException) { break }
                Thread({ serve(c, clientId, name) }, "desk-caller").start()  // a slow caller does not block the others
            }
        }, "desk-calls").start()
        return true
    }

    fun stop() {
        try { server?.close() } catch (_: IOException) {}
        server = null
    }

    private fun serve(c: Socket, clientId: ByteArray, name: String) {
        var keep = false
        try {
            c.soTimeout = 3000
            val input = DataInputStream(c.getInputStream())
            val head = ByteArray(4)
            input.readFully(head)
            when (String(head, Charsets.US_ASCII)) {
                "LDSI" -> {
                    val line = "LDSK-PHONE|${Crypto.toHex(clientId)}|${name.replace('\n', ' ')}\n"
                    c.getOutputStream().write(line.toByteArray(Charsets.UTF_8))
                    c.getOutputStream().flush()
                }
                "LDSC" -> {
                    val id = ByteArray(32)
                    input.readFully(id)
                    val hostName = ByteArray(input.readUnsignedByte())
                    input.readFully(hostName)
                    val hex = String(id, Charsets.US_ASCII)
                    if (hex.all { Character.digit(it, 16) >= 0 }) {
                        keep = true
                        onCall(hex, String(hostName, Charsets.UTF_8), c.inetAddress.hostAddress ?: "", c)
                    }
                }
            }
        } catch (_: IOException) {
        } finally {
            if (!keep) try { c.close() } catch (_: IOException) {}
        }
    }
}

/** Finds the PCs: asks "LDSKQ|" by broadcast every second; a PC answers directly and also announces itself every 2 s. */
class DeskDiscovery(
    private val discoveryPort: Int = P.DISCOVERY_PORT,
    private val extraTargets: List<Pair<String, Int>> = emptyList(),  // tests only
) {
    private val seen = ConcurrentHashMap<String, Pair<DeskHost, Long>>()
    @Volatile private var running = false
    private var socket: DatagramSocket? = null
    private var tx: Thread? = null
    private var rx: Thread? = null
    @Volatile private var me = ""
    @Volatile var onChange: (() -> Unit)? = null
    @Volatile var phonePort = 0     // where this phone listens for a call (0 = it does not)
    @Volatile var phoneName = ""
    private val answered = ConcurrentHashMap<String, Long>()

    fun start(clientId: String): Boolean {
        me = clientId
        stop()
        return try {
            val s = DatagramSocket(null)
            s.reuseAddress = true
            s.broadcast = true
            s.bind(InetSocketAddress(discoveryPort))
            s.soTimeout = 500
            socket = s
            running = true
            rx = Thread({ receiveLoop(s) }, "desk-disc-rx").also { it.start() }
            tx = Thread({ sendLoop(s, clientId) }, "desk-disc-tx").also { it.start() }
            true
        } catch (e: Exception) {
            false
        }
    }

    fun stop() {
        running = false
        try { socket?.close() } catch (_: Exception) {}
        socket = null
        tx?.interrupt()
        try { tx?.join(1500) } catch (_: Exception) {}
        try { rx?.join(1500) } catch (_: Exception) {}
        tx = null; rx = null
    }

    fun hosts(): List<DeskHost> {
        val now = System.currentTimeMillis()
        val out = ArrayList<DeskHost>()
        for ((k, v) in seen) if (now - v.second > 8000) seen.remove(k) else out.add(v.first)
        return out.sortedBy { it.name.lowercase() }
    }

    /** Asks right now (for example when the list screen opens). */
    fun query() {
        val s = socket ?: return
        sendQuery(s, "")
    }

    private fun sendQuery(s: DatagramSocket, clientId: String) {
        val data = ("LDSKQ|$clientId|$phonePort|${phoneName.replace('|', ' ')}").toByteArray(Charsets.UTF_8)
        val targets = ArrayList<Pair<String, Int>>()
        for (b in broadcasts()) targets.add(Pair(b, discoveryPort))
        targets.add(Pair("255.255.255.255", discoveryPort))
        targets.addAll(extraTargets)
        for ((host, port) in targets) {
            try { s.send(DatagramPacket(data, data.size, InetAddress.getByName(host), port)) } catch (_: Exception) {}
        }
    }

    private fun sendLoop(s: DatagramSocket, clientId: String) {
        var n = 0
        while (running) {
            sendQuery(s, clientId)
            n++
            try { Thread.sleep(if (n < 4) 300 else 1000) } catch (_: InterruptedException) { break }
        }
    }

    private fun receiveLoop(s: DatagramSocket) {
        val buf = ByteArray(512)
        while (running) {
            try {
                val p = DatagramPacket(buf, buf.size)
                s.receive(p)
                val h = parse(String(p.data, 0, p.length, Charsets.UTF_8), p.address.hostAddress ?: continue) ?: continue
                if (phonePort > 0) answer(s, p.address, p.port, h.ip)
                val old = seen[h.id]?.first
                seen[h.id] = Pair(h, System.currentTimeMillis())
                if (old == null || old.ip != h.ip || old.port != h.port || old.name != h.name) onChange?.invoke()
            } catch (e: SocketTimeoutException) {
            } catch (e: Exception) {
                if (!running) break
            }
        }
    }

    /** A direct answer to what the PC sent: firewalls let answers through more readily than new messages. */
    private fun answer(s: DatagramSocket, to: InetAddress, port: Int, ip: String) {
        val now = System.currentTimeMillis()
        if (now - (answered[ip] ?: 0) < 3000) return
        answered[ip] = now
        val data = "LDSKH|$me|$phonePort|${phoneName.replace('|', ' ')}".toByteArray(Charsets.UTF_8)
        try { s.send(DatagramPacket(data, data.size, to, port)) } catch (_: Exception) {}
    }

    companion object {
        fun parse(line: String, ip: String): DeskHost? {
            val reply = line.startsWith("LDSK1R|")
            if (!reply && !line.startsWith("LDSK1|")) return null
            val parts = line.split('|', limit = 5)
            if (parts.size != 5 || parts[1].length != 32 || !parts[1].all { Character.digit(it, 16) >= 0 }) return null
            val port = parts[2].toIntOrNull() ?: return null
            if (port !in 1..65535) return null
            return DeskHost(parts[1].lowercase(), parts[4], ip, port)
        }

        fun broadcasts(): List<String> {
            val out = ArrayList<String>()
            try {
                for (ni in NetworkInterface.getNetworkInterfaces()) {
                    if (!ni.isUp || ni.isLoopback) continue
                    for (ia in ni.interfaceAddresses) {
                        val a = ia.address
                        val b = ia.broadcast
                        if (a is Inet4Address && b != null && !a.isLinkLocalAddress) out.add(b.hostAddress ?: continue)
                    }
                }
            } catch (_: Exception) {}
            return out
        }

        fun localAddresses(): List<String> {
            val out = ArrayList<String>()
            try {
                for (ni in NetworkInterface.getNetworkInterfaces()) {
                    if (!ni.isUp || ni.isLoopback) continue
                    for (ia in ni.interfaceAddresses) {
                        val a = ia.address
                        if (a is Inet4Address && !a.isLinkLocalAddress) out.add(a.hostAddress ?: continue)
                    }
                }
            } catch (_: Exception) {}
            return out
        }
    }
}
