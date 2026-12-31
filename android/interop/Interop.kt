package com.localdesk.app

import java.awt.image.BufferedImage
import java.io.ByteArrayInputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.zip.CRC32
import javax.imageio.ImageIO
import kotlin.system.exitProcess

/** JPEG on the JVM (tests only): the Android app uses BitmapFactory. */
class ImageIoJpeg : JpegDecoder {
    override fun decode(data: ByteArray, off: Int, len: Int, w: Int, h: Int, out: IntArray): Boolean {
        val img: BufferedImage = ImageIO.read(ByteArrayInputStream(data, off, len)) ?: return false
        if (img.width != w || img.height != h) return false
        img.getRGB(0, 0, w, h, out, 0, w)
        for (i in 0 until w * h) out[i] = out[i] or (0xFF shl 24)
        return true
    }
}

fun screenCrc(screen: IntArray, w: Int, h: Int): Long {
    val bb = ByteBuffer.allocate(w * h * 4).order(ByteOrder.LITTLE_ENDIAN)
    bb.asIntBuffer().put(screen, 0, w * h)  // B,G,R,A bytes, like the host's buffer
    val c = CRC32(); c.update(bb.array()); return c.value
}

/** Kotlin client against the C++ host simulator (tools/interop_test.sh). Not part of the Gradle build (uses java.awt). */
object Interop {
    private var invited: java.net.Socket? = null
    @JvmStatic
    fun main(args: Array<String>) {
        if (args[0] == "discover") {  // discover <own-port> <host-port>: the PC must be found and must answer a query
            val d = DeskDiscovery(args[1].toInt(), listOf(Pair("127.0.0.1", args[2].toInt())))
            if (!d.start("00112233445566778899aabbccddeeff")) { println("RESULT cannot start"); exitProcess(2) }
            var found: DeskHost? = null
            for (i in 0 until 40) { found = d.hosts().firstOrNull(); if (found != null) break; Thread.sleep(100) }
            d.stop()
            println("FOUND " + (found?.name ?: "-") + " " + (found?.port ?: 0) + " " + (found?.ip ?: "-"))
            exitProcess(if (found != null && found.name == "Sim PC") 0 else 1)
        }
        if (args[0] == "second" || args[0] == "mirror") {  // second <host> <port> <pin> <crc1>  |  mirror <host> <port> <pin>
            val loggedIn = CountDownLatch(1)
            val acked = CountDownLatch(1)
            val wake = Object()
            val c = RemoteClient(Identity(ByteArray(16) { (0x10 + it).toByte() }, "Kotlin phone"), ImageIoJpeg(), object : RemoteClient.Listener {
                override fun onLoggedIn(hostName: String, pairKey: ByteArray) { loggedIn.countDown() }
                override fun onLoginFailed(reason: Int, retryAfterSec: Int) {}
                override fun onScreenInfo(info: ScreenInfo) {}
                override fun onFrame(decoder: FrameDecoder) { synchronized(wake) { wake.notifyAll() } }
                override fun onCursor(x: Int, y: Int, shape: Int, visible: Boolean) {}
                override fun onLatency(ms: Int) {}
                override fun onClosed(reason: String) {}
                override fun onPhoneAck(id: Long) { if (id == 1L) acked.countDown() }
            })
            c.connect(args[1], args[2].toInt(), P.AUTH_PIN, args[3].toByteArray(), false)
            if (!loggedIn.await(8, TimeUnit.SECONDS)) exitProcess(3)
            if (args[0] == "second") {
                c.setMode(P.MODE_SECOND)
                val crc = args[4].toLong(16)
                var ok = false
                val until = System.currentTimeMillis() + 20000
                while (!ok && System.currentTimeMillis() < until) synchronized(wake) {
                    val d = c.decoder
                    ok = d.width == 480 && d.height == 270 && screenCrc(d.screen, 480, 270) == crc
                    if (!ok) wake.wait(200)
                }
                c.mouseAbs(5, 7); c.mouseButton(0, true); c.mouseButton(0, false); c.ping(); Thread.sleep(600)
                c.close(); Thread.sleep(200)
                println("RESULT " + if (ok) "ok" else "failed")
                exitProcess(if (ok) 0 else 1)
            }
            val img = BufferedImage(720, 1600, BufferedImage.TYPE_INT_RGB)
            val g = img.createGraphics()
            g.color = java.awt.Color.RED; g.fillRect(0, 0, 360, 1600)
            g.color = java.awt.Color.BLUE; g.fillRect(360, 0, 360, 1600)
            g.dispose()
            val jpg = java.io.ByteArrayOutputStream()
            ImageIO.write(img, "jpg", jpg)
            c.setMode(P.MODE_MIRROR)
            c.phoneFrame(1, 720, 1600, jpg.toByteArray())
            val ok = acked.await(8, TimeUnit.SECONDS)
            Thread.sleep(300); c.close(); Thread.sleep(200)
            println("RESULT " + if (ok) "ok" else "failed")
            exitProcess(if (ok) 0 else 1)
        }
        if (args[0] == "listen") {  // listen <phone-port> <pin> <crc0> <crc1>: wait for the PC's call, then work on that connection
            val call = java.util.concurrent.LinkedBlockingQueue<Pair<String, java.net.Socket>>()
            val calls = CallListener { hostId, hostName, _, socket -> println("CALLED $hostName"); call.put(Pair(hostId, socket)) }
            if (!calls.start(ByteArray(16) { (0x10 + it).toByte() }, "Kotlin phone", args[1].toInt())) { println("RESULT cannot listen"); exitProcess(2) }
            val got = call.poll(20, TimeUnit.SECONDS) ?: run { println("RESULT nobody called"); exitProcess(2) }
            invited = got.second
            main(arrayOf("client", "127.0.0.1", "1", args[2], "pin", args[3], args[4]))
            return
        }
        // client <host> <port> <secret-or-hex> <mode: pin|paired> <crc0> <crc1> [pairfile-out]
        val host = args[1]; val port = args[2].toInt(); val mode = args[4]
        val secret = if (mode == "pin") args[3].toByteArray() else Crypto.fromHex(args[3])
        val crc0 = args[5].toLong(16); val crc1 = args[6].toLong(16)
        val me = Identity(ByteArray(16) { (0x10 + it).toByte() }, "Kotlin phone")
        val loggedIn = CountDownLatch(1)
        val failed = CountDownLatch(1)
        val pairKeyRef = java.util.concurrent.atomic.AtomicReference(ByteArray(32))
        val failReasonRef = java.util.concurrent.atomic.AtomicInteger(-1)
        val wake = Object()
        val c = RemoteClient(me, ImageIoJpeg(), object : RemoteClient.Listener {
            override fun onLoggedIn(hostName: String, pairKey: ByteArray) { pairKeyRef.set(pairKey); println("LOGIN $hostName"); loggedIn.countDown() }
            override fun onLoginFailed(reason: Int, retryAfterSec: Int) { failReasonRef.set(reason); println("LOGIN_FAILED $reason"); failed.countDown() }
            override fun onScreenInfo(info: ScreenInfo) { synchronized(wake) { wake.notifyAll() } }
            override fun onFrame(decoder: FrameDecoder) { synchronized(wake) { wake.notifyAll() } }
            override fun onCursor(x: Int, y: Int, shape: Int, visible: Boolean) {}
            override fun onLatency(ms: Int) {}
            override fun onClosed(reason: String) { synchronized(wake) { wake.notifyAll() } }
        })
        System.getProperty("dk.dport")?.let { c.discoveryPort = it.toInt() }
        c.invited = invited
        c.connect(host, port, if (mode == "pin") P.AUTH_PIN else P.AUTH_PAIRED, secret, args.size > 7)
        if (!loggedIn.await(8, TimeUnit.SECONDS)) { println("RESULT login failed reason=${failReasonRef.get()}"); exitProcess(if (failed.count == 0L) 3 else 4) }
        if (args.size > 7) java.io.File(args[7]).writeText(Crypto.toHex(pairKeyRef.get()))
        fun waitPicture(w: Int, h: Int, crc: Long, ms: Long): Boolean {
            val until = System.currentTimeMillis() + ms
            while (System.currentTimeMillis() < until) {
                synchronized(wake) {
                    val d = c.decoder
                    if (d.width == w && d.height == h && screenCrc(d.screen, w, h) == crc) return true
                    wake.wait(200)
                }
            }
            return false
        }
        val ok0 = waitPicture(960, 540, crc0, 20000)
        println("PICTURE0 " + if (ok0) "exact" else "DIFFERENT")
        // the same input as the C++ test
        c.mouseAbs(10, 20); c.mouseButton(0, true); c.mouseButton(0, false); c.wheel(0, -120)
        c.key(65, 30, false, false); c.key(37, 75, true, true); c.text("A\u0431\uD83D\uDE00"); c.keyChar('c'.code, 1)
        c.ping(); Thread.sleep(600)
        c.selectMonitor(1)
        val ok1 = waitPicture(480, 270, crc1, 20000)
        println("PICTURE1 " + if (ok1) "exact" else "DIFFERENT")
        c.mouseAbs(5, 7); c.ping(); Thread.sleep(400)
        c.close()
        println("JPEG_RECTS " + c.decoder.jpegRects)
        println("RESULT " + if (ok0 && ok1) "ok" else "failed")
        exitProcess(if (ok0 && ok1) 0 else 1)
    }
}
