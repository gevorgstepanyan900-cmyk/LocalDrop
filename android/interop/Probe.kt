package com.localdesk.app

import java.awt.image.BufferedImage
import java.io.File
import java.util.concurrent.atomic.AtomicInteger
import javax.imageio.ImageIO
import kotlin.system.exitProcess

/** Connects to a REAL LocalDesk Host with the app's own code; prints what happens and saves what the phone would see.
 *  Probe <ip> <port> <pin> <out.png> [discovery-port] [text-to-type] */
object Probe {
    private var invited: java.net.Socket? = null
    @JvmStatic
    fun main(args: Array<String>) {
        if (args[0] == "listen") {  // listen <pin> <out.png> : be a phone, wait for the PC to call
            val call = java.util.concurrent.LinkedBlockingQueue<java.net.Socket>()
            val calls = CallListener { _, hostName, ip, socket -> println("CALLED by $hostName from $ip"); call.put(socket) }
            val me = ByteArray(16) { (7 + it).toByte() }
            calls.start(me, "Probe phone")
            var disc: DeskDiscovery? = null
            if (System.getenv("PROBE_ANNOUNCE") != null) {  // also heard directly (as a real phone's questions would be)
                disc = DeskDiscovery(47999, listOf(Pair("127.0.0.1", P.DISCOVERY_PORT)))
                disc.phonePort = calls.port
                disc.phoneName = "Probe phone"
                disc.start(Crypto.toHex(me))
            }
            println("LISTENING")
            invited = call.poll(60, java.util.concurrent.TimeUnit.SECONDS) ?: run { println("RESULT nobody called"); exitProcess(3) }
            disc?.stop()
            main(arrayOf("127.0.0.1", "1", args[1], args[2]))
            return
        }
        val frames = AtomicInteger()
        val state = java.util.concurrent.LinkedBlockingQueue<String>()
        var cursor = ""
        val t0 = System.currentTimeMillis()
        fun log(s: String) = println("+${System.currentTimeMillis() - t0}ms $s")
        val c = RemoteClient(Identity(ByteArray(16) { (7 + it).toByte() }, "Probe phone"), ImageIoJpeg(), object : RemoteClient.Listener {
            override fun onLoggedIn(hostName: String, pairKey: ByteArray) { log("LOGIN $hostName"); state.put("in") }
            override fun onLoginFailed(reason: Int, retryAfterSec: Int) { log("LOGIN_FAILED $reason"); state.put("no") }
            override fun onScreenInfo(info: ScreenInfo) { log("SCREEN ${info.streamW}x${info.streamH} monitors=${info.monitors.size}") }
            override fun onFrame(decoder: FrameDecoder) { if (frames.incrementAndGet() == 1) log("FIRST_FRAME") }
            override fun onCursor(x: Int, y: Int, shape: Int, visible: Boolean) { cursor = "$x,$y shape=$shape visible=$visible" }
            override fun onLatency(ms: Int) { log("PING ${ms}ms") }
            override fun onClosed(reason: String) { log("CLOSED $reason"); state.put("closed") }
            override fun onModeFail(reason: Int) { log("MODE_FAIL $reason") }
            override fun onPhoneAck(id: Long) { if (id == 1L) log("PHONE_ACK") }
        })
        if (args.size > 4) c.discoveryPort = args[4].toInt()
        c.invited = invited
        c.connect(args[0], args[1].toInt(), P.AUTH_PIN, args[2].toByteArray(), false)
        val first = state.poll(20, java.util.concurrent.TimeUnit.SECONDS)
        val probeMode = System.getenv("PROBE_MODE")
        if (first == "in" && probeMode == "second") {
            c.setMode(P.MODE_SECOND)
            repeat(8) { c.ping(); Thread.sleep(1000) }
            log("RESULT frames=${frames.get()}")
            c.close(); Thread.sleep(300); exitProcess(0)
        }
        if (first == "in" && probeMode == "mirror") {  // send a picture of a phone screen
            c.setMode(P.MODE_MIRROR)
            val img = BufferedImage(720, 1560, BufferedImage.TYPE_INT_RGB)
            val g = img.createGraphics()
            g.color = java.awt.Color(24, 32, 52); g.fillRect(0, 0, 720, 1560)
            g.color = java.awt.Color(28, 100, 242); g.fillRect(0, 0, 720, 150)
            g.color = java.awt.Color.WHITE; g.font = java.awt.Font("DejaVu Sans", java.awt.Font.BOLD, 52); g.drawString("Phone screen test", 40, 100)
            val colors = arrayOf(java.awt.Color(229, 72, 77), java.awt.Color(48, 164, 108), java.awt.Color(245, 166, 35), java.awt.Color(142, 78, 198))
            for (k in 0 until 16) { g.color = colors[k % 4]; g.fillRoundRect(48 + (k % 4) * 166, 220 + (k / 4) * 190, 128, 128, 36, 36) }
            g.dispose()
            val jpg = java.io.ByteArrayOutputStream(); ImageIO.write(img, "jpg", jpg)
            c.phoneFrame(1, 720, 1560, jpg.toByteArray())
            File("/tmp/mirror_ready").createNewFile()
            repeat(8) { c.ping(); Thread.sleep(1000) }
            log("RESULT done")
            c.close(); Thread.sleep(300); exitProcess(0)
        }
        if (first != "in") { log("RESULT not connected ($first)"); exitProcess(1) }
        Thread.sleep(2500)
        if (System.getenv("PROBE_SECOND") != null) {
            var i = 0
            while ((c.info?.monitors?.size ?: 0) < 2 && i++ < 50) Thread.sleep(100)
            val idx = c.info!!.monitors.indexOfFirst { it[4] == 0 }
            c.selectMonitor(idx); Thread.sleep(1500)
            log("viewing monitor ${c.info!!.selected} of ${c.info!!.monitors.size} (${c.decoder.width}x${c.decoder.height})")
            File("/tmp/go").createNewFile()  // the test script starts Notepad now
            repeat(20) { c.mouseAbs(900 + it % 7, 650); Thread.sleep(500) }  // the person is working on the second screen
        }
        val px = System.getenv("PROBE_X")?.toInt() ?: 300
        val py = System.getenv("PROBE_Y")?.toInt() ?: 200
        c.mouseAbs(px, py); Thread.sleep(400)
        log("cursor after move: $cursor")
        if (args.size > 5) {
            c.mouseButton(0, true); c.mouseButton(0, false); Thread.sleep(400)
            c.text(args[5]); c.key(0x0D, 0, false, false); c.key(0x0D, 0, true, false)  // Enter
            c.text("abc"); c.key(0x08, 0, false, false); c.key(0x08, 0, true, false)    // Backspace removes the "c"
            Thread.sleep(2000)
        }
        if (System.getenv("PROBE_EXTEND") != null) { c.extendDisplay(); Thread.sleep(3000); c.mouseAbs(120, 130); Thread.sleep(500); log("after extend: cursor $cursor monitors=${c.info?.monitors?.size}") }
        c.ping(); Thread.sleep(1500)
        val d = c.decoder
        val img = BufferedImage(maxOf(1, d.width), maxOf(1, d.height), BufferedImage.TYPE_INT_RGB)
        synchronized(c) { if (d.width > 0) img.setRGB(0, 0, d.width, d.height, d.screen, 0, d.width) }
        ImageIO.write(img, "png", File(args[3]))
        log("RESULT frames=${frames.get()} picture=${d.width}x${d.height}")
        c.close()
        Thread.sleep(500)
        exitProcess(if (frames.get() > 0) 0 else 2)
    }
}
