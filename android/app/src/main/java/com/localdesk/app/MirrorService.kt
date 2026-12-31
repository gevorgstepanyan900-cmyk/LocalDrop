package com.localdesk.app

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.content.res.Configuration
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.PixelFormat
import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.media.ImageReader
import android.media.projection.MediaProjection
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.os.IBinder
import android.os.Looper
import android.os.SystemClock
import android.util.DisplayMetrics
import android.view.WindowManager
import android.widget.Toast
import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer

/**
 * "Show this phone's screen on the PC": the screen is captured with Android's own screen recording permission and sent
 * as JPEG pictures, only when it changes and never more than two ahead of the PC (no growing delay).
 */
class MirrorService : Service() {
    companion object {
        /** The PC's name while the screen is being shown, else null. */
        @Volatile var showingOn: String? = null
            private set
        const val ACTION_STOP = "com.localdesk.app.STOP_MIRROR"
        const val EXTRA_CODE = "code"
        const val EXTRA_DATA = "data"
        private const val CHANNEL = "mirror"
        private const val NOTE_ID = 7
        private const val LONG_SIDE = 1600  // large enough to read, small enough for Wi-Fi
    }

    private val main = Handler(Looper.getMainLooper())
    private lateinit var work: HandlerThread
    private lateinit var handler: Handler
    private var client: RemoteClient? = null
    private var projection: MediaProjection? = null
    private var display: VirtualDisplay? = null
    private var reader: ImageReader? = null
    private var code = 0
    private var data: Intent? = null
    private var width = 0
    private var height = 0
    private var padded: Bitmap? = null  // the captured picture, rows may be longer than the screen
    private var exact: Bitmap? = null
    private var whole: ByteBuffer? = null
    private var dirty = false
    private var unacked = 0
    private var frameId = 0L
    private var sentAt = 0L
    private var quality = 75

    private val pinger = object : Runnable {  // the PC drops a silent phone; a still screen sends no pictures
        override fun run() {
            client?.ping()
            handler.postDelayed(this, 2000)
        }
    }
    private val sender = Runnable { send() }

    override fun attachBaseContext(base: Context) = super.attachBaseContext(Lang.wrap(base))

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        work = HandlerThread("desk-mirror").apply { start() }
        handler = Handler(work.looper)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent == null || intent.action == ACTION_STOP) {
            stopSelf()
            return START_NOT_STICKY
        }
        if (client != null) return START_NOT_STICKY  // already showing
        val name = intent.getStringExtra(RemoteActivity.EXTRA_NAME) ?: "PC"
        showingOn = name
        val note = notification(name)  // must be shown before the screen may be captured
        if (Build.VERSION.SDK_INT >= 29) startForeground(NOTE_ID, note, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION)
        else startForeground(NOTE_ID, note)
        code = intent.getIntExtra(EXTRA_CODE, 0)
        @Suppress("DEPRECATION")
        data = intent.getParcelableExtra(EXTRA_DATA)
        connect(intent)
        return START_NOT_STICKY
    }

    private fun connect(intent: Intent) {
        val prefs = Prefs(this)
        val ip = intent.getStringExtra(RemoteActivity.EXTRA_IP) ?: return stopSelf()
        val port = intent.getIntExtra(RemoteActivity.EXTRA_PORT, P.TCP_PORT)
        val mode = intent.getIntExtra(RemoteActivity.EXTRA_MODE, P.AUTH_PIN)
        val secret = intent.getByteArrayExtra(RemoteActivity.EXTRA_SECRET) ?: ByteArray(0)
        val remember = intent.getBooleanExtra(RemoteActivity.EXTRA_REMEMBER, true)
        quality = when (prefs.quality) { 0 -> 88; 2 -> 60; else -> 75 }
        lateinit var c: RemoteClient
        c = RemoteClient(Identity(prefs.deviceId, prefs.name), AndroidJpeg(), object : RemoteClient.Listener {
            override fun onLoggedIn(hostName: String, pairKey: ByteArray) {
                if (remember) prefs.saveHost(SavedHost(c.hostId, hostName, ip, port, if (mode == P.AUTH_PIN) pairKey else secret))
                c.setMode(P.MODE_MIRROR)
                handler.post { startCapture() }
            }

            override fun onLoginFailed(reason: Int, retryAfterSec: Int) {
                fail(getString(if (reason == P.F_LOCKED) R.string.err_locked_fmt else R.string.err_bad_pin, retryAfterSec))
            }

            override fun onPhoneAck(id: Long) {
                handler.post {
                    if (unacked > 0) unacked--
                    send()
                }
            }

            override fun onClosed(reason: String) {
                if (client === c) fail(getString(R.string.err_closed))
            }

            override fun onScreenInfo(info: ScreenInfo) {}
            override fun onFrame(decoder: FrameDecoder) {}
            override fun onCursor(x: Int, y: Int, shape: Int, visible: Boolean) {}
            override fun onLatency(ms: Int) {}
        })
        client = c
        c.expectedHostId = intent.getStringExtra(RemoteActivity.EXTRA_ID) ?: ""
        val app = application as DeskApp
        c.invited = app.invited  // the PC called: use its connection
        app.invited = null
        c.connect(ip, port, mode, secret, remember && mode == P.AUTH_PIN)
        handler.postDelayed(pinger, 1500)
    }

    private fun fail(why: String) {
        main.post { Toast.makeText(this, getString(R.string.mirror_failed, why), Toast.LENGTH_LONG).show() }
        stopSelf()
    }

    // ------------------------------------------------------------------ capture (on the work thread)
    private fun startCapture() {
        try {
            val manager = getSystemService(Context.MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
            val p = manager.getMediaProjection(code, data ?: return stopSelf()) ?: return stopSelf()
            projection = p
            p.registerCallback(object : MediaProjection.Callback() {
                override fun onStop() { stopSelf() }  // the person stopped it from the system's own control
            }, handler)
            val (w, h, dpi) = size()
            newReader(w, h)
            display = p.createVirtualDisplay("LocalDesk", w, h, dpi, DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, reader!!.surface, null, handler)
        } catch (e: Exception) {
            fail(e.message ?: e.javaClass.simpleName)
        }
    }

    private fun size(): Triple<Int, Int, Int> {
        val m = DisplayMetrics()
        @Suppress("DEPRECATION")
        (getSystemService(Context.WINDOW_SERVICE) as WindowManager).defaultDisplay.getRealMetrics(m)
        val k = minOf(1f, LONG_SIDE.toFloat() / maxOf(m.widthPixels, m.heightPixels))
        val w = ((m.widthPixels * k).toInt() / 2) * 2
        val h = ((m.heightPixels * k).toInt() / 2) * 2
        return Triple(maxOf(2, w), maxOf(2, h), maxOf(1, (m.densityDpi * k).toInt()))
    }

    private fun newReader(w: Int, h: Int) {
        width = w
        height = h
        val r = ImageReader.newInstance(w, h, PixelFormat.RGBA_8888, 2)
        r.setOnImageAvailableListener({ grab(it) }, handler)
        reader = r
    }

    private fun grab(r: ImageReader) {
        if (r !== reader) return
        val image = try { r.acquireLatestImage() } catch (e: Exception) { null } ?: return
        try {
            val plane = image.planes[0]
            val rowPixels = plane.rowStride / plane.pixelStride
            var b = padded
            if (b == null || b.width != rowPixels || b.height != image.height) {
                b = Bitmap.createBitmap(rowPixels, image.height, Bitmap.Config.ARGB_8888)
                padded = b
            }
            val pixels = plane.buffer
            if (pixels.remaining() >= b.byteCount) {
                b.copyPixelsFromBuffer(pixels)
            } else {  // on many phones the last row comes without its padding: fill up to the full size first
                var w = whole
                if (w == null || w.capacity() != b.byteCount) {
                    w = ByteBuffer.allocateDirect(b.byteCount)
                    whole = w
                }
                w.clear()
                w.put(pixels)
                w.clear()
                b.copyPixelsFromBuffer(w)
            }
            dirty = true
        } catch (_: Exception) {
        } finally {
            image.close()
        }
        send()
    }

    private fun send() {
        val c = client ?: return
        val source = padded ?: return
        if (!dirty || unacked >= 2) return  // the PC's answer calls again
        val wait = sentAt + 33 - SystemClock.uptimeMillis()  // at most 30 pictures a second
        if (wait > 0) {
            handler.removeCallbacks(sender)
            handler.postDelayed(sender, wait)
            return
        }
        var picture = source
        if (source.width != width || source.height != height) {  // cut the padding off
            var b = exact
            if (b == null || b.width != width || b.height != height) {
                b = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
                exact = b
            }
            Canvas(b).drawBitmap(source, 0f, 0f, null)
            picture = b
        }
        val out = ByteArrayOutputStream(1 shl 17)
        picture.compress(Bitmap.CompressFormat.JPEG, quality, out)
        dirty = false
        unacked++
        sentAt = SystemClock.uptimeMillis()
        c.phoneFrame(++frameId, picture.width, picture.height, out.toByteArray())
    }

    /** The phone was turned: capture in the new shape. */
    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        handler.postDelayed({
            val d = display ?: return@postDelayed
            val (w, h, dpi) = size()
            if (w == width && h == height) return@postDelayed
            val old = reader
            newReader(w, h)
            padded = null
            d.resize(w, h, dpi)
            d.surface = reader!!.surface
            old?.close()
        }, 250)
    }

    override fun onDestroy() {
        showingOn = null
        val c = client
        client = null
        c?.close()
        handler.removeCallbacksAndMessages(null)
        handler.post {
            try { display?.release() } catch (_: Exception) {}
            try { projection?.stop() } catch (_: Exception) {}
            try { reader?.close() } catch (_: Exception) {}
            work.quit()
        }
        super.onDestroy()
    }

    private fun notification(name: String): Notification {
        if (Build.VERSION.SDK_INT >= 26) {
            val nm = getSystemService(Context.NOTIFICATION_SERVICE) as NotificationManager
            nm.createNotificationChannel(NotificationChannel(CHANNEL, getString(R.string.mirror_channel), NotificationManager.IMPORTANCE_LOW))
        }
        val flags = if (Build.VERSION.SDK_INT >= 23) PendingIntent.FLAG_IMMUTABLE else 0
        val stop = PendingIntent.getService(this, 1, Intent(this, MirrorService::class.java).setAction(ACTION_STOP), flags)
        @Suppress("DEPRECATION")
        val b = if (Build.VERSION.SDK_INT >= 26) Notification.Builder(this, CHANNEL) else Notification.Builder(this)
        @Suppress("DEPRECATION")
        return b.setSmallIcon(R.drawable.ic_pc)
            .setContentTitle(getString(R.string.app_name))
            .setContentText(getString(R.string.mirror_running, name))
            .setOngoing(true)
            .addAction(R.drawable.ic_more, getString(R.string.mirror_stop), stop)
            .build()
    }
}
