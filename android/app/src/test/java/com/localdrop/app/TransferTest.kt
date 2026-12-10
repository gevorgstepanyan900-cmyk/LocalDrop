package com.localdrop.app

import org.junit.After
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.File
import java.io.FilterOutputStream
import java.io.InputStream
import java.io.OutputStream
import java.net.ServerSocket
import java.util.concurrent.Callable
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

class TransferTest {
    private lateinit var tmp: File
    private val pool = Executors.newCachedThreadPool()

    @Before fun setUp() { tmp = java.nio.file.Files.createTempDirectory("ldtest").toFile() }
    @After fun tearDown() { pool.shutdownNow(); tmp.deleteRecursively() }

    private fun dev(seed: Int, name: String, platform: Char) = DeviceInfo(ByteArray(16) { (seed + it).toByte() }, name, platform)
    private fun rnd(n: Int, seed: Long): ByteArray { val b = ByteArray(n); java.util.Random(seed).nextBytes(b); return b }
    private fun write(p: File, data: ByteArray) { p.parentFile.mkdirs(); p.writeBytes(data) }

    private class Prog(var cancelAfter: Long = Long.MAX_VALUE) : ProgressListener {
        @Volatile var done = 0L
        @Volatile var total = 0L
        override fun onProgress(done: Long, total: Long, current: String) { this.done = done; this.total = total }
        override fun cancelled() = done >= cancelAfter
    }

    private class Outcome(var result: Result = Result.IO_ERROR, var incoming: Incoming? = null)

    /** Receives one transfer on `server` in the background. */
    private fun receiver(server: ServerSocket, root: File, accept: Boolean, cancelAfter: Long = Long.MAX_VALUE): java.util.concurrent.Future<Outcome> =
        pool.submit(Callable {
            val o = Outcome()
            server.soTimeout = 10000
            val s = server.accept()
            s.soTimeout = 20000
            val inp = DataInputStream(s.getInputStream().buffered(Proto.CHUNK)); val out = DataOutputStream(s.getOutputStream().buffered(Proto.CHUNK))
            val info = arrayOfNulls<Incoming>(1)
            o.result = Engine.receiveTransfer(inp, out, dev(100, "Receiver", 'L'), { accept }, TreeSink(JavaDirOps(root)), Prog(cancelAfter), info)
            o.incoming = info[0]
            s.close()
            o
        })

    private fun send(port: Int, roots: List<File>, info: SendInfo? = null, prog: Prog = Prog(), corruptAt: Long = -1): Result {
        val s = java.net.Socket("127.0.0.1", port); s.soTimeout = 20000
        val plan = buildPlan(roots.map { JavaFileNode(it) })
        val raw: OutputStream = s.getOutputStream().buffered(Proto.CHUNK)
        val out = DataOutputStream(if (corruptAt >= 0) CorruptingOut(raw, corruptAt) else raw)
        val inp = DataInputStream(s.getInputStream().buffered(Proto.CHUNK))
        val r = Engine.sendTransfer(inp, out, dev(1, "Sender", 'A'), plan.entries, PlanSource(plan), prog, info)
        s.close()
        return r
    }

    /** flips one byte of the file data (to test the checksum) */
    private class CorruptingOut(out: OutputStream, private val at: Long) : FilterOutputStream(out) {
        private var seen = 0L
        override fun write(b: ByteArray, off: Int, len: Int) {
            if (len > 1000 && seen <= at && at < seen + len) {
                val c = b.copyOfRange(off, off + len); c[(at - seen).toInt()] = (c[(at - seen).toInt()].toInt() xor 0x55).toByte()
                seen += len; out.write(c, 0, len); return
            }
            if (len > 1000) seen += len
            out.write(b, off, len)
        }
    }

    private fun same(a: File, b: File) = a.exists() && b.exists() && a.readBytes().contentEquals(b.readBytes())

    @Test fun fullTransferWithFoldersUnicodeAndNoOverwriting() {
        val src = File(tmp, "src"); val dst = File(tmp, "dst"); dst.mkdirs()
        val small = "hello, \u0532\u0561\u0580\u0587!".toByteArray()
        write(File(src, "small.txt"), small); write(File(src, "empty.txt"), ByteArray(0))
        write(File(src, "\u0561\u0562\u0563 \u056f\u0561\u0580\u0564.txt"), "unicode name".toByteArray())
        write(File(src, "Album/x.txt"), "x".toByteArray()); write(File(src, "Album/sub/deep/b.bin"), rnd(3_000_017, 5))
        File(src, "Album/emptydir").mkdirs()
        val big = rnd(40 * 1024 * 1024 + 5, 11); write(File(src, "big.bin"), big)
        File(src, "small.txt").setLastModified(System.currentTimeMillis() - 48L * 3600_000)
        val items = listOf("small.txt", "empty.txt", "Album", "big.bin", "\u0561\u0562\u0563 \u056f\u0561\u0580\u0564.txt").map { File(src, it) }

        val plan = buildPlan(items.map { JavaFileNode(it) })
        assertEquals(6, plan.fileCount); assertEquals(10, plan.entries.size)
        assertTrue(plan.entries[2].isDir && plan.entries[2].path == "Album" && plan.entries[3].path.startsWith("Album/"))

        val server = ServerSocket(0)
        val fut = receiver(server, dst, true)
        val info = SendInfo(); val prog = Prog()
        val t0 = System.nanoTime()
        val sr = send(server.localPort, items, info, prog)
        val ro = fut.get(60, TimeUnit.SECONDS)
        val secs = (System.nanoTime() - t0) / 1e9
        println("      (%.1f MB in %.2f s = %.0f MB/s over loopback)".format(plan.totalBytes / 1e6, secs, plan.totalBytes / 1e6 / secs))
        assertEquals(Result.OK, sr); assertEquals(Result.OK, ro.result)
        assertEquals(plan.totalBytes, prog.done)
        assertEquals("Receiver", info.peer!!.name); assertEquals("Sender", ro.incoming!!.peer.name); assertEquals('A', ro.incoming!!.peer.platform); assertEquals(6, ro.incoming!!.fileCount)
        assertTrue(same(File(src, "small.txt"), File(dst, "small.txt")) && same(File(src, "big.bin"), File(dst, "big.bin")))
        assertTrue(same(File(src, "Album/sub/deep/b.bin"), File(dst, "Album/sub/deep/b.bin")) && same(File(src, "Album/x.txt"), File(dst, "Album/x.txt")))
        assertTrue(File(dst, "empty.txt").length() == 0L && File(dst, "Album/emptydir").isDirectory)
        assertTrue(File(dst, "\u0561\u0562\u0563 \u056f\u0561\u0580\u0564.txt").exists())
        val age = System.currentTimeMillis() - File(dst, "small.txt").lastModified()
        assertTrue("modification time kept", age > 47 * 3600_000L && age < 49 * 3600_000L)

        // the same things again: nothing is overwritten
        val fut2 = receiver(server, dst, true)
        assertEquals(Result.OK, send(server.localPort, items)); assertEquals(Result.OK, fut2.get(60, TimeUnit.SECONDS).result)
        assertTrue(File(dst, "small (1).txt").exists() && File(dst, "Album (1)").isDirectory && same(File(src, "Album/x.txt"), File(dst, "Album (1)/x.txt")) && File(dst, "big (1).bin").exists())

        // declined
        val dst2 = File(tmp, "dst2"); dst2.mkdirs()
        val fut3 = receiver(server, dst2, false); val i3 = SendInfo()
        assertEquals(Result.REJECTED, send(server.localPort, listOf(File(src, "small.txt")), i3))
        assertEquals(Proto.R_DECLINED, i3.rejectReason); assertEquals(Result.REJECTED, fut3.get(20, TimeUnit.SECONDS).result); assertEquals(0, dst2.list()!!.size)

        // a damaged byte
        val fut4 = receiver(server, dst2, true)
        assertEquals(Result.CHECKSUM_ERROR, send(server.localPort, listOf(File(src, "Album/sub/deep/b.bin")), corruptAt = 100000))
        assertEquals(Result.CHECKSUM_ERROR, fut4.get(20, TimeUnit.SECONDS).result); assertFalse(File(dst2, "b.bin").exists())

        // cancelled by the receiving side
        val fut5 = receiver(server, dst2, true, 1024 * 1024)
        assertTrue(send(server.localPort, listOf(File(src, "big.bin"))) != Result.OK)
        assertEquals(Result.CANCELLED, fut5.get(20, TimeUnit.SECONDS).result); assertFalse(File(dst2, "big.bin").exists())

        // the receiver cannot write (a file instead of a folder)
        val notDir = File(tmp, "notadir"); notDir.writeText("x")
        val fut6 = receiver(server, notDir, true)
        assertEquals(Result.IO_ERROR, send(server.localPort, listOf(File(src, "small.txt")))); assertEquals(Result.IO_ERROR, fut6.get(20, TimeUnit.SECONDS).result)

        // two-way at the same time
        val da = File(tmp, "A"); val db = File(tmp, "B"); da.mkdirs(); db.mkdirs()
        val sa = ServerSocket(0); val sb = ServerSocket(0)
        val fa = receiver(sa, da, true); val fb = receiver(sb, db, true)
        val x = pool.submit(Callable { send(sb.localPort, listOf(File(src, "Album"))) })
        val y = pool.submit(Callable { send(sa.localPort, listOf(File(src, "big.bin"))) })
        assertEquals(Result.OK, x.get(60, TimeUnit.SECONDS)); assertEquals(Result.OK, y.get(60, TimeUnit.SECONDS))
        assertEquals(Result.OK, fa.get(60, TimeUnit.SECONDS).result); assertEquals(Result.OK, fb.get(60, TimeUnit.SECONDS).result)
        assertTrue(same(File(src, "big.bin"), File(da, "big.bin")) && same(File(src, "Album/x.txt"), File(db, "Album/x.txt")))
        sa.close(); sb.close(); server.close()
    }

    @Test fun hostileSenderCannotWriteOutsideTheFolder() {
        val dst = File(tmp, "dst"); dst.mkdirs()
        val server = ServerSocket(0)
        val fut = receiver(server, dst, true)
        val s = java.net.Socket("127.0.0.1", server.localPort)
        val out = DataOutputStream(s.getOutputStream()); val inp = DataInputStream(s.getInputStream())
        Engine.sendMessage(out, Proto.M_HELLO, encodeHello(dev(1, "Evil", 'L')))
        Engine.recvMessage(inp)
        Engine.sendMessage(out, Proto.M_OFFER, encodeOffer(5, listOf(Entry(false, "../../evil.txt", 4, 0))))
        val ans = Engine.recvMessage(inp)!!
        assertEquals(Proto.M_REJECT, ans.first); assertEquals(Proto.R_BAD_REQUEST, ans.second[8].toInt())
        assertEquals(Result.PROTOCOL_ERROR, fut.get(20, TimeUnit.SECONDS).result)
        assertFalse(File(tmp, "evil.txt").exists()); s.close(); server.close()
    }

    @Test fun aFileThatShrinksWhileSendingGivesAnErrorAndNoHalfFile() {
        val dst = File(tmp, "dst"); dst.mkdirs()
        val server = ServerSocket(0)
        val fut = receiver(server, dst, true)
        val s = java.net.Socket("127.0.0.1", server.localPort)
        val src = object : FileSource { override fun open(index: Int): InputStream = java.io.ByteArrayInputStream(ByteArray(10)) }
        val r = Engine.sendTransfer(DataInputStream(s.getInputStream()), DataOutputStream(s.getOutputStream().buffered()), dev(1, "S", 'L'),
            listOf(Entry(false, "f.bin", 1000, 0)), src, Prog())
        s.close()
        assertEquals(Result.IO_ERROR, r); assertEquals(Result.IO_ERROR, fut.get(20, TimeUnit.SECONDS).result); assertFalse(File(dst, "f.bin").exists()); server.close()
    }

    @Test fun aDeviceThatBroadcastsCannotReachIsStillFoundBecauseItAnswersDirectly() {
        // only the "phone" announces towards the "PC"; the PC never sends anything to the phone by itself
        val c = Discovery(47951, listOf(Pair("127.0.0.1", 47952))); val e = Discovery(47952, emptyList())
        try {
            assertTrue(c.start(dev(60, "Phone2", 'A'), 41001)); assertTrue(e.start(dev(80, "PC2", 'W'), 41002))
            var pc = c.peers(); var pe = e.peers()
            for (i in 0 until 40) { pc = c.peers(); pe = e.peers(); if (pc.isNotEmpty() && pe.isNotEmpty()) break; Thread.sleep(100) }
            assertEquals(1, pc.size); assertEquals(1, pe.size)
            assertEquals("PC2", pc[0].device.name); assertEquals(41002, pc[0].port)
        } finally { c.stop(); e.stop() }
    }

    @Test fun connectResultExplainsWhyItFailed() {
        val closed = java.net.ServerSocket(0); val port = closed.localPort; closed.close()
        val r = Net.connectResult("127.0.0.1", port, 1000)
        assertTrue(r.conn == null); assertEquals("refused", r.error)
    }

    @Test fun discoveryFindsTheOtherDevice() {
        val a = Discovery(47941, listOf(Pair("127.0.0.1", 47942))); val b = Discovery(47942, listOf(Pair("127.0.0.1", 47941)))
        var changes = 0
        a.onChange = { changes++ }
        try {
            assertTrue(a.start(dev(10, "Phone", 'A'), 40001)); assertTrue(b.start(dev(50, "Laptop", 'W'), 40002))
            var pa = a.peers(); var pb = b.peers()
            for (i in 0 until 40) { pa = a.peers(); pb = b.peers(); if (pa.isNotEmpty() && pb.isNotEmpty()) break; Thread.sleep(100) }
            assertEquals(1, pa.size); assertEquals(1, pb.size)
            assertEquals("Laptop", pa[0].device.name); assertEquals(40002, pa[0].port); assertEquals("127.0.0.1", pa[0].ip); assertEquals('W', pa[0].device.platform)
            assertTrue(changes >= 1)
            b.updateSelf(dev(50, "Renamed", 'W'))
            var renamed = false
            for (i in 0 until 50) { if (a.peers().firstOrNull()?.device?.name == "Renamed") { renamed = true; break }; Thread.sleep(100) }
            assertTrue(renamed)
        } finally { a.stop(); b.stop() }
    }
}

class PullBrokerTest {
    private fun conn(): Conn {
        val s = java.net.ServerSocket(0)
        val c = java.net.Socket("127.0.0.1", s.localPort)
        s.close()
        return Conn(c)
    }

    @org.junit.Test fun aConnectionWithTheRightTokenReachesTheWaitingSender() {
        val b = PullBroker(); val w = b.register(42)
        val c = conn()
        org.junit.Assert.assertTrue(b.offer(42, c))
        org.junit.Assert.assertSame(c, w.await(1000))
        org.junit.Assert.assertSame(c, w.finish())
        c.close()
    }

    @org.junit.Test fun aWrongOrLateTokenIsRefused() {
        val b = PullBroker(); val w = b.register(7)
        val c = conn()
        org.junit.Assert.assertFalse("unknown token", b.offer(8, c))
        org.junit.Assert.assertNull("nothing arrived", w.await(100))
        org.junit.Assert.assertNull(w.finish())
        org.junit.Assert.assertFalse("after the waiting ended", b.offer(7, c))
        c.close()
    }

    @org.junit.Test fun aTokenIsUsedOnlyOnce() {
        val b = PullBroker(); b.register(5)
        val c1 = conn(); val c2 = conn()
        org.junit.Assert.assertTrue(b.offer(5, c1)); org.junit.Assert.assertFalse(b.offer(5, c2))
        c1.close(); c2.close()
    }

    @org.junit.Test fun sendPullReachesAPlainUdpListener() {
        val rx = java.net.DatagramSocket(null); rx.reuseAddress = true; rx.bind(java.net.InetSocketAddress("127.0.0.1", 47961)); rx.soTimeout = 3000
        val d = Discovery(47962, listOf(Pair("127.0.0.1", 47961)))
        try {
            org.junit.Assert.assertTrue(d.start(DeviceInfo(ByteArray(16) { (it + 9).toByte() }, "Phone", 'A'), 40123))
            d.sendPull(0x1122334455667788L, null)
            val p = java.net.DatagramPacket(ByteArray(300), 300)
            var got: PullRequest? = null
            for (i in 0 until 10) { rx.receive(p); got = parsePull(String(p.data, 0, p.length)); if (got != null) break }
            org.junit.Assert.assertNotNull(got); org.junit.Assert.assertEquals(40123, got!!.port); org.junit.Assert.assertEquals(0x1122334455667788L, got.token)
        } finally { d.stop(); rx.close() }
    }
}
