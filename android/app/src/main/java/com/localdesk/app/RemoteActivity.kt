package com.localdesk.app

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Gravity
import android.view.HapticFeedbackConstants
import android.view.KeyCharacterMap
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.view.inputmethod.InputMethodManager
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.ImageButton
import android.widget.LinearLayout
import android.widget.TextView
import android.widget.Toast

/** The PC on the phone: picture, mouse by touch, the whole keyboard. */
class RemoteActivity : Activity() {
    companion object {
        const val RESULT_PIN = Activity.RESULT_FIRST_USER
        const val EXTRA_ID = "id"
        const val EXTRA_NAME = "name"
        const val EXTRA_IP = "ip"
        const val EXTRA_PORT = "port"
        const val EXTRA_MODE = "mode"
        const val EXTRA_SECRET = "secret"
        const val EXTRA_REMEMBER = "remember"
        const val EXTRA_REASON = "reason"
        const val EXTRA_SCREEN = "screen"  // P.MODE_MAIN or P.MODE_SECOND, chosen before connecting

        private const val CTRL = 1
        private const val ALT = 2
        private const val SHIFT = 4
        private const val WIN = 8
    }

    private lateinit var prefs: Prefs
    private lateinit var ui: Ui
    private lateinit var view: RemoteView
    private lateinit var keysPanel: LinearLayout
    private lateinit var barScroll: View
    private lateinit var overlay: LinearLayout
    private lateinit var overlayText: TextView
    private lateinit var retry: TextView
    private lateinit var latency: TextView
    private lateinit var touchButton: TextView
    private lateinit var monitorButton: TextView
    private lateinit var modeButton: TextView
    private lateinit var moveWindowButton: TextView
    private val modButtons = HashMap<Int, TextView>()

    private var client: RemoteClient? = null
    private var loggedIn = false
    private var finished = false
    private var mode = P.AUTH_PIN
    private var secret = ByteArray(0)
    private var remember = true
    private var ip = ""
    private var port = P.TCP_PORT
    private var hostId = ""
    private var hostName = ""
    private var mods = 0
    private var monitors = 1
    private var selectedMonitor = 0
    private var onSecond = false
    private var screenMode = P.MODE_MAIN   // chosen on connect; the PC enforces it
    private var failDialog: AlertDialog? = null
    private val handler = Handler(Looper.getMainLooper())

    private val pinger = object : Runnable {
        override fun run() {
            client?.ping()
            handler.postDelayed(this, 2000)
        }
    }

    override fun attachBaseContext(base: Context) = super.attachBaseContext(Lang.wrap(base))

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        prefs = Prefs(this)
        ui = Ui(this)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        window.statusBarColor = ui.col(R.color.remote_bg)
        window.navigationBarColor = ui.col(R.color.remote_bg)
        ip = intent.getStringExtra(EXTRA_IP) ?: run { finish(); return }
        port = intent.getIntExtra(EXTRA_PORT, P.TCP_PORT)
        hostId = intent.getStringExtra(EXTRA_ID) ?: ""
        hostName = intent.getStringExtra(EXTRA_NAME) ?: ip
        mode = intent.getIntExtra(EXTRA_MODE, P.AUTH_PIN)
        secret = intent.getByteArrayExtra(EXTRA_SECRET) ?: ByteArray(0)
        remember = intent.getBooleanExtra(EXTRA_REMEMBER, true)
        screenMode = intent.getIntExtra(EXTRA_SCREEN, P.MODE_MAIN)
        setContentView(buildScreen())
        view.requestFocus()
    }

    override fun onStart() {
        super.onStart()
        if (!finished && client == null) connect()
        handler.postDelayed(pinger, 1500)
    }

    override fun onStop() {
        super.onStop()
        handler.removeCallbacks(pinger)
        client?.let { it.releaseAll(); it.close() }
        client = null
        loggedIn = false
    }

    // ------------------------------------------------------------------ connection
    private fun connect() {
        loggedIn = false
        onSecond = false
        showOverlay(getString(R.string.connecting), false)
        lateinit var c: RemoteClient
        c = RemoteClient(Identity(prefs.deviceId, prefs.name), AndroidJpeg(), object : RemoteClient.Listener {
            private fun onUi(block: () -> Unit) = runOnUiThread { if (client === c && !isFinishing) block() }

            override fun onLoggedIn(hostName: String, pairKey: ByteArray) {
                val id = c.hostId
                val usePin = mode == P.AUTH_PIN
                if (remember) prefs.saveHost(SavedHost(id, hostName, ip, port, if (usePin) pairKey else secret))
                c.setMode(screenMode)  // before anything is shown or done
                val (q, fps, half) = when (prefs.quality) { 0 -> Triple(85, 60, false); 2 -> Triple(55, 45, true); else -> Triple(70, 60, false) }
                c.setQuality(q, fps, half)
                onUi {
                    if (usePin && remember) { mode = P.AUTH_PAIRED; secret = pairKey }  // a reconnect needs no PIN
                    hostId = id
                    loggedIn = true
                    if (screenMode == P.MODE_SECOND && !onSecond) showOverlay(getString(R.string.second_prepare), false) else hideOverlay()
                    if (!prefs.helpShown) { prefs.helpShown = true; showHelp() }
                }
            }

            override fun onLoginFailed(reason: Int, retryAfterSec: Int) = onUi {
                when (reason) {
                    P.F_LOCKED -> showOverlay(getString(R.string.err_locked_fmt, retryAfterSec), true)
                    P.F_BUSY -> showOverlay(getString(R.string.err_busy), true)
                    else -> {
                        if (mode == P.AUTH_PAIRED && hostId.isNotEmpty()) prefs.forget(hostId)
                        finished = true
                        setResult(
                            RESULT_PIN, Intent().putExtra(EXTRA_REASON, reason).putExtra(EXTRA_ID, hostId).putExtra(EXTRA_NAME, hostName)
                                .putExtra(EXTRA_IP, ip).putExtra(EXTRA_PORT, port).putExtra(EXTRA_SCREEN, screenMode)
                        )
                        finish()
                    }
                }
            }

            override fun onScreenInfo(info: ScreenInfo) = onUi {
                monitors = info.monitors.size
                selectedMonitor = info.selected
                onSecond = info.monitors.getOrNull(selectedMonitor)?.let { it[4] == 0 } ?: false
                if (screenMode == P.MODE_SECOND && onSecond) { failDialog?.dismiss(); hideOverlay() }
                monitorButton.visibility = if (screenMode == P.MODE_MAIN && monitors > 2) View.VISIBLE else View.GONE
                monitorButton.text = getString(R.string.btn_screen, selectedMonitor + 1)
                updateModeButtons()
            }

            override fun onFrame(decoder: FrameDecoder) = view.updateFrame(decoder)
            override fun onCursor(x: Int, y: Int, shape: Int, visible: Boolean) = onUi { view.remoteCursor(x, y, shape, visible) }
            override fun onModeFail(reason: Int) = onUi { showModeFail(reason) }
            override fun onLatency(ms: Int) = onUi { latency.text = getString(R.string.latency_fmt, ms) }

            override fun onClosed(reason: String) = onUi {
                val wasIn = loggedIn
                loggedIn = false
                if (wasIn) showOverlay(getString(R.string.err_closed), true)
                else showOverlay(getString(R.string.err_unreachable) + "\n\n" + details(c, reason), true)
            }
        })
        client = c
        c.expectedHostId = hostId
        val app = application as DeskApp
        c.invited = app.invited  // the PC called: use its connection (only once)
        app.invited = null
        c.connect(ip, port, mode, secret, remember && mode == P.AUTH_PIN)
    }

    /** What exactly went wrong: a photo of this is enough to find the cause. */
    private fun details(c: RemoteClient, reason: String): String {
        val lines = ArrayList<String>()
        if (c.directError.isNotEmpty()) lines.add(getString(R.string.detail_direct, c.directError))
        if (c.backFailed) lines.add(getString(R.string.detail_back))
        if (!c.backFailed && reason != c.directError) lines.add(reason)
        val version = try { packageManager.getPackageInfo(packageName, 0).versionName ?: "" } catch (_: Exception) { "" }
        lines.add(getString(R.string.detail_addr, ip, DeskDiscovery.localAddresses().joinToString().ifEmpty { "-" }, version))
        return lines.joinToString("\n")
    }

    private fun reconnect() {
        client?.close()
        client = null
        connect()
    }

    private fun showOverlay(text: String, canRetry: Boolean) {
        overlay.visibility = View.VISIBLE
        overlayText.text = text
        retry.visibility = if (canRetry) View.VISIBLE else View.GONE
    }

    private fun hideOverlay() { overlay.visibility = View.GONE }

    // ------------------------------------------------------------------ the screen
    private fun buildScreen(): View {
        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(ui.col(R.color.remote_bg)) }
        val stage = FrameLayout(this)

        view = RemoteView(this)
        view.controller = TouchController(view.viewport, object : TouchOutput {
            override fun mouseAbs(x: Int, y: Int) { client?.mouseAbs(x, y) }
            override fun mouseButton(button: Int, down: Boolean) { client?.mouseButton(button, down) }
            override fun wheel(dx: Int, dy: Int) { client?.wheel(dx, dy) }
            override fun viewChanged() { view.invalidate() }
            override fun feedback() { view.performHapticFeedback(HapticFeedbackConstants.LONG_PRESS) }
        }, resources.displayMetrics.density)
        view.controller.direct = prefs.directTouch
        view.controller.sensitivity = prefs.sensitivity()
        view.onText = { typeText(it) }
        view.onDelete = { before, after ->
            repeat(before.coerceAtMost(100)) { pressKey(0x08, false) }
            repeat(after.coerceAtMost(100)) { pressKey(0x2E, true) }
        }
        stage.addView(view, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))

        overlay = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            setBackgroundColor(0xCC0B0F19.toInt())
            setPadding(ui.dp(32), ui.dp(16), ui.dp(32), ui.dp(16))
            isClickable = true
        }
        overlayText = ui.text("", 16f, R.color.bar_text).apply { gravity = Gravity.CENTER }
        overlay.addView(overlayText)
        retry = pill(getString(R.string.try_again)) { reconnect() }.apply { background = ui.ripple(ui.rounded(ui.col(R.color.primary), 22)) }
        overlay.addView(retry, ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ui.dp(44)).apply { topMargin = ui.dp(20) })
        val close = pill(getString(R.string.close)) { finish() }
        overlay.addView(close, ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ui.dp(44)).apply { topMargin = ui.dp(10) })
        stage.addView(overlay, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))

        val menu = ImageButton(this).apply {
            setImageResource(R.drawable.ic_menu)
            background = ui.ripple(ui.oval(0x99141A29.toInt()))
            alpha = 0.85f
            contentDescription = getString(R.string.menu)
            setOnClickListener { toggleBars() }
        }
        stage.addView(menu, FrameLayout.LayoutParams(ui.dp(44), ui.dp(44), Gravity.TOP or Gravity.END).apply { setMargins(0, ui.dp(8), ui.dp(8), 0) })

        root.addView(stage, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        keysPanel = buildKeys()
        keysPanel.visibility = View.GONE
        root.addView(keysPanel, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        barScroll = buildToolbar()
        root.addView(barScroll, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        return root
    }

    private fun pill(label: String, onClick: () -> Unit): TextView = ui.text(label, 14f, R.color.bar_text, true).apply {
        gravity = Gravity.CENTER
        setPadding(ui.dp(14), 0, ui.dp(14), 0)
        minWidth = ui.dp(48)
        background = ui.ripple(ui.rounded(0x33FFFFFF, 10))
        isFocusable = false  // the focus stays on the picture, so the keyboard stays open
        setOnClickListener { onClick() }
    }

    private fun row(views: List<View>): View {
        val line = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(ui.dp(4), ui.dp(3), ui.dp(4), ui.dp(3)) }
        for (v in views) line.addView(v, ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ui.dp(40)).apply { marginStart = ui.dp(3); marginEnd = ui.dp(3) })
        return HorizontalScrollView(this).apply {
            isHorizontalScrollBarEnabled = false
            setBackgroundColor(ui.col(R.color.bar))
            addView(line)
        }
    }

    private fun buildToolbar(): View {
        touchButton = pill("") { toggleTouchMode() }
        updateTouchButton()
        monitorButton = pill("") { client?.selectMonitor((selectedMonitor + 1) % maxOf(1, monitors)) }
        monitorButton.visibility = View.GONE
        modeButton = pill("") { askMode() }
        moveWindowButton = pill("") { pressKey(0x27, true, WIN or SHIFT) }  // Win+Shift+Right
        moveWindowButton.visibility = View.GONE
        updateModeButtons()
        latency = ui.text("", 12f, R.color.bar_text).apply { gravity = Gravity.CENTER; alpha = 0.7f }
        return row(
            listOf(
                pill("⌨  " + getString(R.string.btn_keyboard)) { toggleKeyboard() },
                pill(getString(R.string.btn_keys)) { keysPanel.visibility = if (keysPanel.visibility == View.VISIBLE) View.GONE else View.VISIBLE },
                pill(getString(R.string.btn_right)) { client?.let { it.mouseButton(1, true); it.mouseButton(1, false) } },
                modeButton,
                moveWindowButton,
                touchButton,
                pill(getString(R.string.btn_fit)) { view.viewport.reset(); view.invalidate() },
                monitorButton,
                pill(getString(R.string.btn_quality)) { chooseQuality() },
                pill(getString(R.string.btn_help)) { showHelp() },
                pill(getString(R.string.btn_disconnect)) { finish() }.apply { background = ui.ripple(ui.rounded(0x66E5484D, 10)) },
                latency,
            )
        )
    }

    private fun toggleBars() {
        val show = barScroll.visibility != View.VISIBLE
        barScroll.visibility = if (show) View.VISIBLE else View.GONE
        if (!show) keysPanel.visibility = View.GONE
    }

    // ------------------------------------------------------------------ main screen or second screen
    private fun updateModeButtons() {
        val second = screenMode == P.MODE_SECOND
        modeButton.text = getString(if (second) R.string.btn_screen_second else R.string.btn_screen_main)
        modeButton.background = ui.ripple(ui.rounded(if (second) ui.col(R.color.bar_active) else 0x33FFFFFF, 10))
        moveWindowButton.text = getString(if (second) R.string.window_to_main else R.string.window_to_second)
        moveWindowButton.visibility = if (monitors > 1) View.VISIBLE else View.GONE
    }

    private fun askMode() {
        val items = arrayOf(getString(R.string.mode_main), getString(R.string.mode_second))
        AlertDialog.Builder(this).setTitle(R.string.mode_title)
            .setSingleChoiceItems(items, if (screenMode == P.MODE_SECOND) 1 else 0) { d, i ->
                d.dismiss()
                chooseScreen(if (i == 1) P.MODE_SECOND else P.MODE_MAIN)
            }.show()
    }

    private fun chooseScreen(chosen: Int) {
        val c = client ?: return
        if (!loggedIn) return
        screenMode = chosen
        onSecond = false
        c.setMode(chosen)
        view.viewport.reset()
        if (chosen == P.MODE_SECOND) showOverlay(getString(R.string.second_prepare), false) else hideOverlay()
        updateModeButtons()
    }

    /** The PC could not give a second screen (or it was switched off): nothing is shown or clicked until a choice. */
    private fun showModeFail(reason: Int) {
        val text = getString(if (reason == P.MF_SECOND_SCREEN_GONE) R.string.second_removed else R.string.second_missing)
        onSecond = false
        showOverlay(text, false)
        failDialog?.dismiss()
        failDialog = AlertDialog.Builder(this).setTitle(R.string.second_title).setMessage(text)
            .setCancelable(false)
            .setPositiveButton(R.string.mode_main) { _, _ -> chooseScreen(P.MODE_MAIN) }
            .setNeutralButton(R.string.try_again) { _, _ -> chooseScreen(P.MODE_SECOND) }
            .setNegativeButton(R.string.close) { _, _ -> finish() }
            .show()
    }

    private fun updateTouchButton() {
        touchButton.text = getString(if (view.controller.direct) R.string.btn_direct else R.string.btn_touchpad)
    }

    private fun toggleTouchMode() {
        view.controller.direct = !view.controller.direct
        prefs.directTouch = view.controller.direct
        updateTouchButton()
    }

    private fun toggleKeyboard() {
        val imm = getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager
        view.requestFocus()
        val root = window.decorView
        val visible = android.graphics.Rect()
        root.getWindowVisibleDisplayFrame(visible)
        val keyboardOpen = root.height - visible.bottom > root.height / 5
        if (keyboardOpen) imm.hideSoftInputFromWindow(view.windowToken, 0) else imm.showSoftInput(view, 0)
    }

    private fun chooseQuality() {
        val items = arrayOf(getString(R.string.q_best), getString(R.string.q_balanced), getString(R.string.q_fast))
        AlertDialog.Builder(this).setTitle(R.string.quality).setSingleChoiceItems(items, prefs.quality) { d, i ->
            prefs.quality = i
            val (q, fps, half) = when (i) { 0 -> Triple(85, 60, false); 2 -> Triple(55, 45, true); else -> Triple(70, 60, false) }
            client?.setQuality(q, fps, half)
            client?.requestFull()
            d.dismiss()
        }.show()
    }

    private fun showHelp() {
        AlertDialog.Builder(this).setTitle(R.string.help_title)
            .setMessage(if (view.controller.direct) R.string.help_direct else R.string.help_touchpad)
            .setPositiveButton(R.string.got_it, null).show()
    }

    // ------------------------------------------------------------------ keys
    private fun buildKeys(): LinearLayout {
        val panel = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val first = ArrayList<View>()
        first.add(key("Esc", 0x1B))
        first.add(key("Tab", 0x09))
        first.add(modifier("Ctrl", CTRL))
        first.add(modifier("Alt", ALT))
        first.add(modifier("Shift", SHIFT))
        first.add(modifier("Win", WIN))
        first.add(key("←", 0x25, true, true))
        first.add(key("↑", 0x26, true, true))
        first.add(key("↓", 0x28, true, true))
        first.add(key("→", 0x27, true, true))
        first.add(key("Bksp", 0x08, false, true))
        first.add(key("Del", 0x2E, true, true))
        first.add(key("Enter", 0x0D))
        panel.addView(row(first))

        val second = ArrayList<View>()
        second.add(key("Start", 0x5B, true))
        second.add(key("Home", 0x24, true))
        second.add(key("End", 0x23, true))
        second.add(key("PgUp", 0x21, true, true))
        second.add(key("PgDn", 0x22, true, true))
        second.add(key("Ins", 0x2D, true))
        for (i in 1..12) second.add(key("F$i", 0x6F + i))
        second.add(key("PrtSc", 0x2C, true))
        second.add(key("Menu", 0x5D, true))
        second.add(key("Caps", 0x14))
        panel.addView(row(second))

        val third = ArrayList<View>()
        third.add(combo("Ctrl+C", 0x43, CTRL))
        third.add(combo("Ctrl+V", 0x56, CTRL))
        third.add(combo("Ctrl+X", 0x58, CTRL))
        third.add(combo("Ctrl+Z", 0x5A, CTRL))
        third.add(combo("Ctrl+A", 0x41, CTRL))
        third.add(combo("Ctrl+S", 0x53, CTRL))
        third.add(combo(getString(R.string.act_switch), 0x09, ALT))
        third.add(combo(getString(R.string.act_desktop), 0x44, WIN))
        third.add(combo(getString(R.string.act_taskmgr), 0x1B, CTRL or SHIFT))
        third.add(combo(getString(R.string.act_close), 0x73, ALT))
        panel.addView(row(third))
        return panel
    }

    private fun key(label: String, vk: Int, extended: Boolean = false, repeats: Boolean = false): TextView {
        val b = pill(label) { pressKey(vk, extended) }
        if (repeats) {
            var repeated = false
            val again = object : Runnable {
                override fun run() {
                    repeated = true
                    pressKey(vk, extended)
                    handler.postDelayed(this, 60)
                }
            }
            // a tap presses once when the finger lifts (so scrolling the row presses nothing); holding repeats
            b.setOnTouchListener { v, e ->
                when (e.actionMasked) {
                    MotionEvent.ACTION_DOWN -> { repeated = false; v.isPressed = true; handler.postDelayed(again, 400) }
                    MotionEvent.ACTION_UP -> { v.isPressed = false; handler.removeCallbacks(again); if (!repeated) pressKey(vk, extended) }
                    MotionEvent.ACTION_CANCEL -> { v.isPressed = false; handler.removeCallbacks(again) }
                }
                true
            }
        }
        return b
    }

    private fun combo(label: String, vk: Int, with: Int): TextView = pill(label) { pressKey(vk, vk == 0x5B, with) }

    private fun modifier(label: String, bit: Int): TextView {
        val b = pill(label) { setMods(mods xor bit) }
        modButtons[bit] = b
        return b
    }

    private fun setMods(m: Int) {
        mods = m
        for ((bit, b) in modButtons) b.background = ui.ripple(ui.rounded(if (mods and bit != 0) ui.col(R.color.bar_active) else 0x33FFFFFF, 10))
    }

    /** A key press together with the modifiers that are switched on (they switch off afterwards, like sticky keys). */
    private fun pressKey(vk: Int, extended: Boolean, with: Int = 0) {
        val c = client ?: return
        val m = mods or with
        val held = ArrayList<KeyMap.Vk>()
        if (m and CTRL != 0) held.add(KeyMap.Vk(0x11))
        if (m and ALT != 0) held.add(KeyMap.Vk(0x12))
        if (m and SHIFT != 0) held.add(KeyMap.Vk(0x10))
        if (m and WIN != 0) held.add(KeyMap.Vk(0x5B, true))
        for (k in held) c.key(k.vk, 0, false, k.extended)
        c.key(vk, 0, false, extended)
        c.key(vk, 0, true, extended)
        for (k in held.asReversed()) c.key(k.vk, 0, true, k.extended)
        if (mods != 0) setMods(0)
    }

    /** Text from the phone's keyboard: typed as characters (any language); with Ctrl/Alt/Win on, as key combinations. */
    private fun typeText(s: String) {
        val c = client ?: return
        val buffer = StringBuilder()
        fun flush() {
            if (buffer.isNotEmpty()) { c.text(buffer.toString()); buffer.setLength(0) }
        }
        var i = 0
        var usedModifiers = false
        while (i < s.length) {
            val cp = s.codePointAt(i)
            i += Character.charCount(cp)
            when {
                cp == '\n'.code -> { flush(); pressKey(0x0D, false) }
                mods != 0 -> { flush(); c.keyChar(Character.toLowerCase(cp), mods); usedModifiers = true }
                else -> buffer.appendCodePoint(cp)
            }
        }
        flush()
        if (usedModifiers) setMods(0)
    }

    /** A keyboard plugged into / paired with the phone works like a keyboard of the PC. */
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        val code = event.keyCode
        if (code == KeyEvent.KEYCODE_BACK || client == null || !loggedIn) return super.dispatchKeyEvent(event)
        val vk = KeyMap.fromAndroid(code)
        val down = event.action == KeyEvent.ACTION_DOWN
        if (event.deviceId == KeyCharacterMap.VIRTUAL_KEYBOARD) {  // key events of the on-screen keyboard
            val control = code == KeyEvent.KEYCODE_DEL || code == KeyEvent.KEYCODE_ENTER || code == KeyEvent.KEYCODE_TAB ||
                code == KeyEvent.KEYCODE_FORWARD_DEL || code in KeyEvent.KEYCODE_DPAD_UP..KeyEvent.KEYCODE_DPAD_RIGHT
            if (vk != null && control) { if (down) pressKey(vk.vk, vk.extended); return true }
            val u = event.unicodeChar
            if (u != 0) { if (down) typeText(String(Character.toChars(u))); return true }
        }
        if (vk != null) {
            client?.key(vk.vk, 0, !down, vk.extended)
            return true
        }
        return super.dispatchKeyEvent(event)
    }

    @Suppress("OVERRIDE_DEPRECATION")
    override fun onBackPressed() {
        if (keysPanel.visibility == View.VISIBLE) keysPanel.visibility = View.GONE
        else @Suppress("DEPRECATION") super.onBackPressed()
    }
}
