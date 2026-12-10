package com.localdrop.app

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.net.Uri
import android.net.wifi.WifiManager
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import java.io.File
import java.security.SecureRandom
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger

/** A question for the user: "X wants to send you N files. Accept?" (answered by the dialog or by a notification button). */
class AskRequest(val id: Int, val incoming: Incoming) {
    val latch = CountDownLatch(1)
    @Volatile var accept = false
    @Volatile var trust = false
}

/** State shared by the service (background threads) and the screen (main thread). */
object Hub {
    interface Listener {
        fun onPeers()
        fun onFinished(message: String, ok: Boolean)
        fun onAsk(req: AskRequest)
        fun onAskDone(id: Int)
        fun onConnectFailed(name: String, ip: String, port: Int, reason: String)
    }

    val main = Handler(Looper.getMainLooper())
    @Volatile var listener: Listener? = null
    @Volatile var discovery: Discovery? = null
    @Volatile var listenOk = true
    val manual = CopyOnWriteArrayList<Peer>()

    @Volatile var busy = false
    @Volatile var outgoing = false
    @Volatile var peerName = ""
    @Volatile var currentName = ""
    @Volatile var done = 0L
    @Volatile var total = 0L
    @Volatile var startMs = 0L
    @Volatile var cancel = false
    @Volatile var activeConn: Conn? = null

    /** "Connect back" requests of transfers that are waiting for the other device to open the connection. */
    val pulls = PullBroker()

    private val logLines = java.util.ArrayDeque<String>()

    /** A short diagnostics log (Menu -> Diagnostics): what the app saw and did. No file names, no content. */
    fun log(msg: String) {
        val t = java.text.SimpleDateFormat("HH:mm:ss", java.util.Locale.US).format(java.util.Date())
        synchronized(logLines) {
            if (logLines.size >= 300) logLines.removeFirst()
            logLines.addLast("$t  $msg")
        }
    }

    fun logText(): String = synchronized(logLines) { logLines.joinToString("\n") }

    val asks = ConcurrentHashMap<Int, AskRequest>()
    val askIds = AtomicInteger(1)
    private val lock = Any()

    fun tryBegin(out: Boolean, peer: String): Boolean = synchronized(lock) {
        if (busy) return false
        busy = true; outgoing = out; peerName = peer; currentName = ""; done = 0; total = 0
        startMs = System.currentTimeMillis(); cancel = false; activeConn = null
        true
    }

    fun end() { synchronized(lock) { busy = false; activeConn = null } }

    fun cancelTransfer() { cancel = true; activeConn?.abort() }

    fun answer(id: Int, accept: Boolean, trust: Boolean) {
        val r = asks[id] ?: return
        r.accept = accept; r.trust = trust
        r.latch.countDown()
    }

    /** Devices found by broadcast + the ones typed by hand. */
    fun peers(): List<Peer> {
        val all = ArrayList<Peer>(discovery?.peers() ?: emptyList())
        for (m in manual) if (all.none { it.ip == m.ip && it.port == m.port }) all.add(m)
        return all
    }

    val progress = object : ProgressListener {
        override fun onProgress(done: Long, total: Long, current: String) {
            Hub.done = done; Hub.total = total
            if (current.isNotEmpty()) currentName = current.substringAfterLast('/')
        }
        override fun cancelled() = cancel
    }
}

class TransferService : Service() {
    companion object {
        const val CH_READY = "ready"
        const val CH_INCOMING = "incoming"
        const val CH_DONE = "done"
        const val NOTIF_READY = 1
        const val NOTIF_DONE = 2
        const val NOTIF_ASK = 100
        const val ACTION_STOP = "com.localdrop.app.STOP"
        const val ACTION_ANSWER = "com.localdrop.app.ANSWER"
        const val EXTRA_ID = "id"
        const val EXTRA_ACCEPT = "accept"

        @Volatile var instance: TransferService? = null

        fun start(ctx: Context) {
            val i = Intent(ctx, TransferService::class.java)
            if (Build.VERSION.SDK_INT >= 26) ctx.startForegroundService(i) else ctx.startService(i)
        }

        fun stop(ctx: Context) {
            ctx.startService(Intent(ctx, TransferService::class.java).setAction(ACTION_STOP))
        }

        fun sizeText(b: Long): String {
            val u = arrayOf("B", "KB", "MB", "GB", "TB")
            var v = b.toDouble(); var i = 0
            while (v >= 1024 && i < 4) { v /= 1024; i++ }
            return if (i == 0) "$b B" else String.format(java.util.Locale.US, "%.1f %s", v, u[i])
        }
    }

    private lateinit var prefs: Prefs
    private val io = Executors.newCachedThreadPool()
    private val server = TcpServer { handleIncoming(it) }
    private val discovery = Discovery()
    private var binder: LanBinder? = null
    private var multicastLock: WifiManager.MulticastLock? = null
    private var wifiLock: WifiManager.WifiLock? = null
    private var wakeLock: PowerManager.WakeLock? = null

    override fun onBind(intent: Intent?): IBinder? = null

    /** A string in the language chosen in the settings (read each time: a change applies at once). */
    private fun s(id: Int, vararg args: Any): String = Lang.wrap(this).getString(id, *args)

    override fun onCreate() {
        super.onCreate()
        instance = this
        prefs = Prefs(this)
        createChannels()
        val n = readyNotification()
        if (Build.VERSION.SDK_INT >= 29) startForeground(NOTIF_READY, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
        else startForeground(NOTIF_READY, n)

        try {
            val wm = applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
            multicastLock = wm.createMulticastLock("localdrop").apply { setReferenceCounted(false); acquire() }
        } catch (_: Exception) {}

        Hub.listenOk = server.start(prefs.port)
        Hub.discovery = discovery
        discovery.onChange = {
            Hub.log("devices: " + discovery.peers().joinToString { it.device.name + " " + it.ip + ":" + it.port })
            Hub.main.post { Hub.listener?.onPeers() }
        }
        val discOk = discovery.start(prefs.device(), prefs.port)
        Hub.log("service started: receive port " + prefs.port + (if (Hub.listenOk) " ok" else " FAILED") +
            ", discovery " + (if (discOk) "ok" else "FAILED") + ", Android " + Build.VERSION.SDK_INT + ", " + Build.MODEL)
        // everything goes through the Wi-Fi, even when it has no internet and the mobile data is the default network
        binder = LanBinder(this) { io.execute { try { discovery.restart() } catch (_: Exception) {} } }.also { it.start() }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_STOP -> {
                if (Build.VERSION.SDK_INT >= 24) stopForeground(STOP_FOREGROUND_REMOVE) else @Suppress("DEPRECATION") stopForeground(true)
                stopSelf()
            }
            ACTION_ANSWER -> {
                Hub.answer(intent.getIntExtra(EXTRA_ID, 0), intent.getBooleanExtra(EXTRA_ACCEPT, false), false)
            }
        }
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        instance = null
        Hub.cancelTransfer()
        binder?.stop()
        discovery.stop()
        server.stop()
        Hub.discovery = null
        try { multicastLock?.release() } catch (_: Exception) {}
        releaseTransferLocks()
        io.shutdownNow()
        super.onDestroy()
    }

    /** The name was changed in the settings. */
    fun refreshIdentity() { discovery.updateSelf(prefs.device()) }

    // ================================================================== notifications
    private fun nm() = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager

    private fun createChannels() {
        if (Build.VERSION.SDK_INT < 26) return
        nm().createNotificationChannel(NotificationChannel(CH_READY, s(R.string.notif_channel_ready), NotificationManager.IMPORTANCE_MIN))
        nm().createNotificationChannel(NotificationChannel(CH_INCOMING, s(R.string.notif_channel_incoming), NotificationManager.IMPORTANCE_HIGH))
        nm().createNotificationChannel(NotificationChannel(CH_DONE, s(R.string.notif_channel_done), NotificationManager.IMPORTANCE_LOW))
    }

    private fun builder(channel: String): Notification.Builder =
        if (Build.VERSION.SDK_INT >= 26) Notification.Builder(this, channel) else @Suppress("DEPRECATION") Notification.Builder(this)

    private fun openAppIntent(): PendingIntent =
        PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_NEW_TASK),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)

    private fun readyNotification(): Notification {
        val stop = PendingIntent.getService(this, 1, Intent(this, TransferService::class.java).setAction(ACTION_STOP),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)
        val b = builder(CH_READY).setSmallIcon(R.drawable.ic_notification).setContentTitle(s(R.string.app_name))
            .setContentText(s(R.string.notif_ready) + " - " + prefs.name).setContentIntent(openAppIntent()).setOngoing(true)
        @Suppress("DEPRECATION") b.addAction(0, s(R.string.stop), stop)
        if (Build.VERSION.SDK_INT < 26) @Suppress("DEPRECATION") b.setPriority(Notification.PRIORITY_MIN)
        return b.build()
    }

    private fun notifyDone(text: String) {
        if (Hub.listener != null) return  // the screen shows it
        val b = builder(CH_DONE).setSmallIcon(R.drawable.ic_notification).setContentTitle(s(R.string.app_name))
            .setContentText(text).setContentIntent(openAppIntent()).setAutoCancel(true)
        try { nm().notify(NOTIF_DONE, b.build()) } catch (_: Exception) {}
    }

    // ================================================================== locks while a transfer runs
    private fun acquireTransferLocks() {
        try {
            val wm = applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
            @Suppress("DEPRECATION")
            wifiLock = wm.createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF, "localdrop").apply { setReferenceCounted(false); acquire() }
            val pm = getSystemService(Context.POWER_SERVICE) as PowerManager
            wakeLock = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "localdrop:transfer").apply { setReferenceCounted(false); acquire(2 * 60 * 60 * 1000L) }
        } catch (_: Exception) {}
    }

    private fun releaseTransferLocks() {
        try { wifiLock?.let { if (it.isHeld) it.release() } } catch (_: Exception) {}
        try { wakeLock?.let { if (it.isHeld) it.release() } } catch (_: Exception) {}
        wifiLock = null; wakeLock = null
    }

    // ================================================================== receiving
    private fun makeSink(): FileSink {
        val tree = prefs.receiveTree?.let { Uri.parse(it) }
        if (tree != null) {
            val held = contentResolver.persistedUriPermissions.any { it.uri == tree && it.isWritePermission }
            if (held) return TreeSink(SafDirOps(contentResolver, tree))
        }
        val dir = File(getExternalFilesDir(null) ?: filesDir, "LocalDrop")  // until the user chooses a folder
        return TreeSink(JavaDirOps(dir))
    }

    private fun askUser(inc: Incoming): Boolean {
        val req = AskRequest(Hub.askIds.getAndIncrement(), inc)
        Hub.asks[req.id] = req
        Hub.main.post { Hub.listener?.onAsk(req) }
        val text = s(R.string.ask_fmt, inc.peer.name, platformName(inc.peer.platform), inc.fileCount, sizeText(inc.totalBytes))
        try {
            val accept = PendingIntent.getService(this, req.id * 2, Intent(this, TransferService::class.java).setAction(ACTION_ANSWER)
                .putExtra(EXTRA_ID, req.id).putExtra(EXTRA_ACCEPT, true), PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)
            val decline = PendingIntent.getService(this, req.id * 2 + 1, Intent(this, TransferService::class.java).setAction(ACTION_ANSWER)
                .putExtra(EXTRA_ID, req.id).putExtra(EXTRA_ACCEPT, false), PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE)
            val b = builder(CH_INCOMING).setSmallIcon(R.drawable.ic_notification).setContentTitle(s(R.string.ask_title))
                .setContentText(text.replace("\n", " ")).setStyle(Notification.BigTextStyle().bigText(text))
                .setContentIntent(openAppIntent()).setAutoCancel(true)
            @Suppress("DEPRECATION") b.addAction(0, s(R.string.accept), accept)
            @Suppress("DEPRECATION") b.addAction(0, s(R.string.decline), decline)
            if (Build.VERSION.SDK_INT < 26) @Suppress("DEPRECATION") b.setPriority(Notification.PRIORITY_HIGH)
            nm().notify(NOTIF_ASK + req.id, b.build())
        } catch (_: Exception) {}
        val answered = try { req.latch.await(60, TimeUnit.SECONDS) } catch (_: InterruptedException) { false }
        Hub.asks.remove(req.id)
        try { nm().cancel(NOTIF_ASK + req.id) } catch (_: Exception) {}
        Hub.main.post { Hub.listener?.onAskDone(req.id) }
        if (answered && req.accept && req.trust) prefs.addTrusted(inc.peer)
        return answered && req.accept
    }

    private fun platformName(p: Char) = when (p) { 'W' -> "Windows"; 'A' -> "Android"; 'L' -> "Linux"; else -> "?" }

    private fun handleIncoming(conn: Conn) {
        conn.socket.soTimeout = 30000
        val from = conn.socket.inetAddress?.hostAddress ?: "?"
        val first = try { Engine.recvMessage(conn.input) } catch (e: Exception) { null }
        if (first == null) {
            Hub.log("connection from $from closed before the first message")
            conn.close()
            return
        }
        if (first.first == Proto.M_PULL) {
            // We could not connect to the other device and asked it (by UDP) to connect to us: this is that connection.
            // We are the sender, so it goes to the transfer that is waiting for it.
            val token = if (first.second.size == 8) Rd(first.second).u64() else 0L
            val taken = Hub.pulls.offer(token, conn)
            Hub.log("connect-back connection from $from: " + (if (taken) "handed to the sending transfer" else "refused (unknown token)"))
            if (!taken) conn.close()
            return
        }
        Hub.log("incoming connection from $from")
        conn.socket.soTimeout = 60000
        val began = Hub.tryBegin(false, from)
        if (began) { acquireTransferLocks(); Hub.activeConn = conn }
        val info = arrayOfNulls<Incoming>(1)
        val result: Result = try {
            Engine.receiveTransfer(conn.input, conn.output, prefs.device(), { inc ->
                if (!began) {
                    false  // one transfer at a time
                } else {
                    Hub.peerName = inc.peer.name; Hub.total = inc.totalBytes
                    if (prefs.autoAccept && prefs.isTrusted(inc.peer)) true else askUser(inc)
                }
            }, makeSink(), Hub.progress, info, first)
        } catch (e: Exception) {
            Hub.log("receive error: $e")
            Result.IO_ERROR
        }
        Hub.log("receive result: $result")
        conn.close()
        if (!began) return
        val done = Hub.done
        val inc = info[0]
        releaseTransferLocks()
        Hub.end()
        val peer = inc?.peer?.name ?: ""
        val msg = when {
            result == Result.OK -> s(R.string.received_ok_fmt, peer, inc?.fileCount ?: 0, sizeText(done))
            result == Result.REJECTED -> null  // the user said no: nothing to report
            result == Result.CANCELLED || Hub.cancel -> s(R.string.cancelled)
            else -> s(R.string.failed_fmt, result.name.lowercase().replace('_', ' '))
        }
        if (msg != null) deliver(msg, result == Result.OK)
    }

    // ================================================================== sending
    fun sendItems(peer: Peer, files: List<Uri>, trees: List<Uri>) {
        io.execute { doSend(peer, files, trees) }
    }

    private fun doSend(peer: Peer, files: List<Uri>, trees: List<Uri>) {
        if (!Hub.tryBegin(true, peer.device.name)) {
            deliver(s(R.string.busy))
            return
        }
        acquireTransferLocks()
        var result = Result.IO_ERROR
        var plan: SendPlan? = null
        var noConnect = false
        var connectError = ""
        val info = SendInfo()
        try {
            val nodes = ArrayList<SrcNode>()
            for (u in files) SafNode.file(contentResolver, u)?.let { nodes.add(it) }
            for (t in trees) SafNode.tree(contentResolver, t)?.let { nodes.add(it) }
            val p = buildPlan(nodes)
            plan = p
            Hub.log("send: " + p.fileCount + " file(s), " + p.totalBytes + " bytes, " + p.skipped + " skipped -> " + peer.device.name + " " + peer.ip + ":" + peer.port)
            if (p.entries.isNotEmpty()) {
                Hub.total = p.totalBytes
                val t0 = System.currentTimeMillis()
                val attempt = Net.connectResult(peer.ip, peer.port, 4000)
                var conn = attempt.conn
                if (conn != null) {
                    Hub.log("connected directly in " + (System.currentTimeMillis() - t0) + " ms")
                } else {
                    connectError = attempt.error
                    Hub.log("direct connection failed: $connectError (" + (System.currentTimeMillis() - t0) + " ms)")
                    // The other device (the PC) can usually connect to us even when we cannot connect to it: ask it to.
                    conn = waitForConnectBack(peer)
                }
                if (conn == null) {
                    noConnect = true
                } else {
                    conn.socket.soTimeout = 180000  // the other person may need time to press "Accept"
                    Hub.activeConn = conn
                    Hub.currentName = ""
                    result = Engine.sendTransfer(conn.input, conn.output, prefs.device(), p.entries, PlanSource(p), Hub.progress, info)
                    Hub.log("send result: $result")
                    conn.close()
                }
            }
        } catch (e: Exception) {
            Hub.log("send error: $e")
        } finally {
            releaseTransferLocks()
        }
        val done = Hub.done
        val cancelled = Hub.cancel
        Hub.end()
        val name = info.peer?.name ?: peer.device.name
        val reason = when (connectError) {
            "timeout" -> s(R.string.reason_timeout)
            "refused" -> s(R.string.reason_refused)
            "unreachable" -> s(R.string.reason_unreachable)
            else -> connectError
        }
        var msg = when {
            plan != null && plan.entries.isEmpty() -> s(R.string.nothing)
            noConnect -> s(R.string.no_connect_fmt, name) + " (" + reason + ")"
            result == Result.OK -> s(R.string.sent_ok_fmt, name, plan?.fileCount ?: 0, sizeText(done))
            result == Result.REJECTED -> s(R.string.declined_fmt, name)
            result == Result.CANCELLED || cancelled -> s(R.string.cancelled)
            else -> s(R.string.failed_fmt, result.name.lowercase().replace('_', ' '))
        }
        if (plan != null && plan.skipped > 0) msg += "  (" + s(R.string.skipped_fmt, plan.skipped) + ")"
        deliver(msg, result == Result.OK && !noConnect)
        if (noConnect) Hub.main.post { Hub.listener?.onConnectFailed(name, peer.ip, peer.port, reason) }
    }

    /** Sends "connect back to me" requests (UDP, several times) and waits until the other device opens a connection to us. */
    private fun waitForConnectBack(peer: Peer): Conn? {
        val token = SecureRandom().nextLong()
        val waiter = Hub.pulls.register(token)
        Hub.currentName = s(R.string.waiting_pull)
        Hub.log("asking " + peer.ip + " to connect back to us")
        var conn: Conn? = null
        val deadline = System.currentTimeMillis() + 25000
        try {
            while (conn == null && System.currentTimeMillis() < deadline && !Hub.cancel) {
                discovery.sendPull(token, peer.ip)
                conn = waiter.await(700)
            }
        } finally {
            val late = waiter.finish()  // a connection that arrived at this very moment is not lost
            Hub.pulls.unregister(token)
            if (conn == null) conn = late
        }
        Hub.log(if (conn != null) "connect back: the other device connected" else "connect back: nobody connected")
        return conn
    }

    private fun deliver(message: String, ok: Boolean = false) {
        if (ok) prefs.hintDone = true  // it worked: the person does not need the instructions any more
        Hub.main.post { Hub.listener?.onFinished(message, ok) }
        notifyDone(message)
    }
}
