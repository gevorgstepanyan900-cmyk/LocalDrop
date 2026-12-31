package com.localdesk.app

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.media.projection.MediaProjectionManager
import android.os.Build
import android.net.wifi.WifiManager
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.text.InputFilter
import android.text.InputType
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.ArrayAdapter
import android.widget.CheckBox
import android.widget.EditText
import android.widget.ImageButton
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.Spinner
import android.widget.Toast

/** The list of computers. Tap one: the first time it asks for the PIN shown on the PC, afterwards it connects at once. */
class MainActivity : Activity() {
    private companion object {
        const val REQ_CAPTURE = 3
        const val REQ_NOTIFY = 4
    }

    private lateinit var prefs: Prefs
    private lateinit var ui: Ui
    private lateinit var list: LinearLayout
    private lateinit var subtitle: android.widget.TextView
    private var hintCard: View? = null
    private var discovery: DeskDiscovery? = null
    private var multicast: WifiManager.MulticastLock? = null
    private val handler = Handler(Looper.getMainLooper())
    private var shownSignature = ""
    private val calls = CallListener { hostId, hostName, ip, socket -> handler.post { onCall(hostId, hostName, ip, socket) } }
    private var callDialog: AlertDialog? = null
    private lateinit var mirrorCard: View
    private lateinit var mirrorText: android.widget.TextView

    private val version: String by lazy { try { packageManager.getPackageInfo(packageName, 0).versionName ?: "" } catch (_: Exception) { "" } }

    private val ticker = object : Runnable {
        override fun run() {
            refresh()
            handler.postDelayed(this, 1000)
        }
    }

    override fun attachBaseContext(base: Context) = super.attachBaseContext(Lang.wrap(base))

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        prefs = Prefs(this)
        ui = Ui(this)
        setContentView(buildScreen())
    }

    override fun onStart() {
        super.onStart()
        (application as DeskApp).onNetworkChanged = { handler.post { restartDiscovery() } }
        try {
            val wifi = applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
            multicast = wifi.createMulticastLock("localdesk").apply { setReferenceCounted(false); acquire() }
        } catch (_: Exception) {}
        calls.start(prefs.deviceId, prefs.name)
        restartDiscovery()
        shownSignature = ""
        handler.post(ticker)
    }

    override fun onStop() {
        super.onStop()
        (application as DeskApp).onNetworkChanged = null
        handler.removeCallbacks(ticker)
        discovery?.stop()
        discovery = null
        calls.stop()
        callDialog?.dismiss()
        callDialog = null
        try { multicast?.release() } catch (_: Exception) {}
    }

    private fun restartDiscovery() {
        discovery?.stop()
        val d = DeskDiscovery()
        d.onChange = { handler.post { refresh() } }
        d.phonePort = calls.port
        d.phoneName = prefs.name
        d.start(Crypto.toHex(prefs.deviceId))
        discovery = d
    }

    // ------------------------------------------------------------------ the screen
    private fun buildScreen(): View {
        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(ui.col(R.color.bg)) }

        val header = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(ui.col(R.color.primary))
            setPadding(ui.dp(20), ui.dp(16), ui.dp(8), ui.dp(16))
        }
        val titles = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        titles.addView(ui.text(R.string.app_name, 24f, R.color.card, true))
        subtitle = ui.text("", 13f, R.color.header_sub)
        titles.addView(subtitle)
        header.addView(titles, ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        val menu = ImageButton(this).apply {
            setImageResource(R.drawable.ic_more)
            background = ui.ripple(ui.oval(0x00000000))
            contentDescription = getString(R.string.settings)
            setOnClickListener { showSettings() }
        }
        header.addView(menu, ui.lp(ui.dp(48), ui.dp(48)))
        root.addView(header)

        val content = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(ui.dp(16), ui.dp(16), ui.dp(16), ui.dp(24)) }
        if (!prefs.hintDone) {
            hintCard = buildHint()
            content.addView(hintCard, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { bottomMargin = ui.dp(16) })
        }
        mirrorCard = buildMirrorCard()
        mirrorCard.visibility = View.GONE
        content.addView(mirrorCard, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { bottomMargin = ui.dp(16) })
        content.addView(ui.text(R.string.pcs_title, 15f, R.color.muted, true))
        list = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        content.addView(list, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        content.addView(ui.text(R.string.call_hint, 13f, R.color.muted).apply { setPadding(ui.dp(4), ui.dp(14), ui.dp(4), 0) })
        val addIp = ui.text(R.string.add_ip, 15f, R.color.primary, true).apply {
            gravity = Gravity.CENTER
            setPadding(ui.dp(12), ui.dp(16), ui.dp(12), ui.dp(16))
            background = ui.ripple(ui.rounded(0x00000000, 12))
            setOnClickListener { askIp() }
        }
        content.addView(addIp, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = ui.dp(12) })
        val scroll = ScrollView(this).apply { addView(content) }
        root.addView(scroll, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        return root
    }

    private fun buildHint(): View {
        val card = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            background = ui.rounded(ui.col(R.color.card), 16, ui.col(R.color.border), 1)
            setPadding(ui.dp(16), ui.dp(14), ui.dp(16), ui.dp(10))
        }
        card.addView(ui.text(R.string.hint_title, 16f, R.color.text, true))
        listOf(R.string.hint_1, R.string.hint_2, R.string.hint_3).forEachIndexed { i, res ->
            val row = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; setPadding(0, ui.dp(10), 0, 0) }
            val num = ui.text((i + 1).toString(), 13f, R.color.card, true).apply {
                gravity = Gravity.CENTER
                background = ui.oval(ui.col(R.color.primary))
            }
            row.addView(num, ui.lp(ui.dp(24), ui.dp(24)))
            row.addView(ui.text(res, 14f, R.color.text).apply { setPadding(ui.dp(12), 0, 0, 0) }, ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
            card.addView(row)
        }
        val ok = ui.text(R.string.got_it, 14f, R.color.primary, true).apply {
            setPadding(ui.dp(16), ui.dp(10), ui.dp(16), ui.dp(10))
            background = ui.ripple(ui.rounded(ui.col(R.color.primary_light), 10))
            setOnClickListener { dismissHint() }
        }
        card.addView(ok, ui.lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { gravity = Gravity.END; topMargin = ui.dp(10) })
        return card
    }

    private fun dismissHint() {
        prefs.hintDone = true
        hintCard?.visibility = View.GONE
    }

    private fun refresh() {
        val ips = DeskDiscovery.localAddresses()
        val where = if (ips.isEmpty()) getString(R.string.no_wifi) else prefs.name + " · " + ips.joinToString()
        subtitle.text = "$where · v$version"
        val showing = MirrorService.showingOn
        mirrorCard.visibility = if (showing != null) View.VISIBLE else View.GONE
        if (showing != null) mirrorText.text = getString(R.string.mirror_running, showing)
        val found = discovery?.hosts() ?: emptyList()
        val saved = prefs.hosts()
        val signature = found.joinToString { it.id + it.ip + it.name + it.port } + "|" + saved.joinToString { it.id + it.ip }
        if (signature == shownSignature) return
        shownSignature = signature
        list.removeAllViews()
        for (h in found) {
            val s = saved.firstOrNull { it.id == h.id }
            val note = if (s != null) h.ip + " · " + getString(R.string.saved_online) else h.ip
            addCard(h.name, note, true, s) { open(h.id, h.name, h.ip, h.port, s) }
        }
        for (s in saved) {
            if (found.any { it.id == s.id }) continue
            addCard(s.name, s.ip + " · " + getString(R.string.saved_offline), false, s) { open(s.id, s.name, s.ip, s.port, s) }
        }
        if (found.isEmpty() && saved.isEmpty()) {
            list.addView(ui.text(R.string.no_pcs, 14f, R.color.muted).apply {
                gravity = Gravity.CENTER
                setPadding(ui.dp(16), ui.dp(28), ui.dp(16), ui.dp(12))
            })
        }
    }

    private fun addCard(name: String, note: String, online: Boolean, saved: SavedHost?, onClick: () -> Unit) {
        val card = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            background = ui.ripple(ui.rounded(ui.col(R.color.card), 16, ui.col(R.color.border), 1))
            setPadding(ui.dp(16), ui.dp(16), ui.dp(16), ui.dp(16))
            setOnClickListener { onClick() }
            if (saved != null) setOnLongClickListener {
                AlertDialog.Builder(this@MainActivity).setMessage(saved.name)
                    .setPositiveButton(R.string.forget_all) { _, _ -> prefs.forget(saved.id); shownSignature = ""; refresh() }
                    .setNegativeButton(R.string.close, null).show()
                true
            }
        }
        val icon = ImageView(this).apply { setImageResource(R.drawable.ic_pc); alpha = if (online) 1f else 0.4f }
        card.addView(icon, ui.lp(ui.dp(36), ui.dp(36)))
        val texts = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(ui.dp(14), 0, 0, 0) }
        texts.addView(ui.text(name, 17f, R.color.text, true))
        texts.addView(ui.text(note, 13f, R.color.muted))
        card.addView(texts, ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        list.addView(card, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = ui.dp(10) })
    }

    // ------------------------------------------------------------------ connecting
    private fun open(id: String, name: String, ip: String, port: Int, saved: SavedHost?) {
        dismissHint()
        chooseMode(getString(R.string.mode_title)) { screen ->
            if (saved != null) go(id, name, ip, port, P.AUTH_PAIRED, saved.key, true, screen, null)
            else askPin(id, name, ip, port, null, screen)
        }
    }

    /** Asked on every connection: control the main screen, use a second screen, or show this phone on the PC. */
    private fun chooseMode(title: String, call: java.net.Socket? = null, chosen: (Int) -> Unit) {
        var used = false
        val items = arrayOf(getString(R.string.mode_main), getString(R.string.mode_second), getString(R.string.mode_mirror))
        val dialog = AlertDialog.Builder(this).setTitle(title)
            .setItems(items) { _, i ->
                used = true
                chosen(intArrayOf(P.MODE_MAIN, P.MODE_SECOND, P.MODE_MIRROR)[i])
            }
            .setNegativeButton(android.R.string.cancel, null)
            .create()
        if (call != null) {
            callDialog = dialog
            dialog.setOnDismissListener {
                if (callDialog === dialog) callDialog = null
                if (!used) try { call.close() } catch (_: java.io.IOException) {}
            }
        }
        dialog.show()
    }

    private fun go(
        id: String, name: String, ip: String, port: Int, auth: Int, secret: ByteArray, remember: Boolean, screen: Int, call: java.net.Socket?,
    ) {
        if (screen == P.MODE_MIRROR) startMirror(id, name, ip, port, auth, secret, remember, call)
        else startRemote(id, name, ip, port, auth, secret, remember, screen, call)
    }

    private fun askPin(id: String, name: String, ip: String, port: Int, error: String?, screen: Int, call: java.net.Socket? = null) {
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(ui.dp(24), ui.dp(8), ui.dp(24), 0) }
        if (error != null) box.addView(ui.text(error, 14f, R.color.danger, true))
        box.addView(ui.text(R.string.pin_msg, 14f, R.color.muted))
        val pin = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_NUMBER
            filters = arrayOf(InputFilter.LengthFilter(6))
            textSize = 30f
            gravity = Gravity.CENTER
            letterSpacing = 0.4f
        }
        box.addView(pin)
        val remember = CheckBox(this).apply { setText(R.string.remember); isChecked = true }
        box.addView(remember)
        var used = false
        val dialog = AlertDialog.Builder(this)
            .setTitle(getString(R.string.pin_title_fmt, name))
            .setView(box)
            .setPositiveButton(R.string.connect, null)
            .setNegativeButton(android.R.string.cancel, null)
            .create()
        dialog.setOnShowListener {
            val go = dialog.getButton(AlertDialog.BUTTON_POSITIVE)
            go.isEnabled = false
            go.setOnClickListener {
                used = true
                dialog.dismiss()
                go(id, name, ip, port, P.AUTH_PIN, pin.text.toString().toByteArray(), remember.isChecked, screen, call)
            }
            pin.addTextChangedListener(object : android.text.TextWatcher {
                override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
                override fun onTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
                override fun afterTextChanged(s: android.text.Editable?) { go.isEnabled = (s?.length ?: 0) == 6 }
            })
            pin.requestFocus()
        }
        dialog.window?.setSoftInputMode(android.view.WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE)
        if (call != null) {
            callDialog = dialog
            dialog.setOnDismissListener {
                if (callDialog === dialog) callDialog = null
                if (!used) try { call.close() } catch (_: java.io.IOException) {}
            }
        }
        dialog.show()
    }

    /** The PC pressed "Connect" next to this phone. */
    private fun onCall(hostId: String, hostName: String, ip: String, socket: java.net.Socket) {
        if (discovery == null || isFinishing || callDialog != null || MirrorService.showingOn != null) {  // busy
            try { socket.close() } catch (_: java.io.IOException) {}
            return
        }
        dismissHint()
        val saved = prefs.hosts().firstOrNull { it.id == hostId }
        chooseMode(getString(R.string.call_title_fmt, hostName), socket) { screen ->
            if (saved != null) go(saved.id, hostName, ip, saved.port, P.AUTH_PAIRED, saved.key, true, screen, socket)
            else askPin(hostId, hostName, ip, P.TCP_PORT, null, screen, socket)
        }
    }

    private fun askIp() {
        val field = EditText(this).apply { hint = getString(R.string.ip_hint); inputType = InputType.TYPE_CLASS_PHONE; setSingleLine() }
        val box = LinearLayout(this).apply { setPadding(ui.dp(24), ui.dp(8), ui.dp(24), 0); addView(field, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)) }
        AlertDialog.Builder(this).setTitle(R.string.add_ip).setView(box)
            .setPositiveButton(R.string.connect) { _, _ ->
                val ip = field.text.toString().trim()
                if (!Regex("^((25[0-5]|2[0-4]\\d|1?\\d?\\d)\\.){3}(25[0-5]|2[0-4]\\d|1?\\d?\\d)$").matches(ip)) {
                    Toast.makeText(this, R.string.bad_ip, Toast.LENGTH_LONG).show()
                } else {
                    val s = prefs.hosts().firstOrNull { it.ip == ip }
                    open(s?.id ?: "", s?.name ?: ip, ip, s?.port ?: P.TCP_PORT, s)
                }
            }
            .setNegativeButton(android.R.string.cancel, null).show()
    }

    private fun startRemote(
        id: String, name: String, ip: String, port: Int, mode: Int, secret: ByteArray, remember: Boolean, screen: Int, call: java.net.Socket?,
    ) {
        (application as DeskApp).invited = call
        val i = Intent(this, RemoteActivity::class.java)
            .putExtra(RemoteActivity.EXTRA_ID, id).putExtra(RemoteActivity.EXTRA_NAME, name)
            .putExtra(RemoteActivity.EXTRA_IP, ip).putExtra(RemoteActivity.EXTRA_PORT, port)
            .putExtra(RemoteActivity.EXTRA_MODE, mode).putExtra(RemoteActivity.EXTRA_SECRET, secret)
            .putExtra(RemoteActivity.EXTRA_REMEMBER, remember).putExtra(RemoteActivity.EXTRA_SCREEN, screen)
        startActivityForResult(i, 1)
    }

    @Deprecated("Activity result of the old API: enough here")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        shownSignature = ""
        if (requestCode == REQ_CAPTURE) {
            captureAnswered(resultCode, data)
            return
        }
        if (resultCode != RemoteActivity.RESULT_PIN || data == null) return
        val reason = data.getIntExtra(RemoteActivity.EXTRA_REASON, 0)
        val message = getString(if (reason == P.F_UNKNOWN_DEVICE) R.string.err_unknown else R.string.err_bad_pin)
        askPin(
            data.getStringExtra(RemoteActivity.EXTRA_ID) ?: "", data.getStringExtra(RemoteActivity.EXTRA_NAME) ?: "",
            data.getStringExtra(RemoteActivity.EXTRA_IP) ?: return, data.getIntExtra(RemoteActivity.EXTRA_PORT, P.TCP_PORT), message,
            data.getIntExtra(RemoteActivity.EXTRA_SCREEN, P.MODE_MAIN)
        )
    }

    // ------------------------------------------------------------------ show this phone on the PC
    private fun startMirror(
        id: String, name: String, ip: String, port: Int, auth: Int, secret: ByteArray, remember: Boolean, call: java.net.Socket?,
    ) {
        val app = application as DeskApp
        app.invited = call
        app.pendingMirror = Intent(this, MirrorService::class.java)
            .putExtra(RemoteActivity.EXTRA_ID, id).putExtra(RemoteActivity.EXTRA_NAME, name)
            .putExtra(RemoteActivity.EXTRA_IP, ip).putExtra(RemoteActivity.EXTRA_PORT, port)
            .putExtra(RemoteActivity.EXTRA_MODE, auth).putExtra(RemoteActivity.EXTRA_SECRET, secret)
            .putExtra(RemoteActivity.EXTRA_REMEMBER, remember)
        // Android 13+: the "screen is being shown / Stop" notification needs permission (showing works without it too)
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission("android.permission.POST_NOTIFICATIONS") != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(arrayOf("android.permission.POST_NOTIFICATIONS"), REQ_NOTIFY)
        } else {
            askCapture()
        }
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        if (requestCode == REQ_NOTIFY) askCapture()
    }

    private fun askCapture() {
        val manager = getSystemService(Context.MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
        startActivityForResult(manager.createScreenCaptureIntent(), REQ_CAPTURE)
    }

    private fun captureAnswered(resultCode: Int, data: Intent?) {
        val app = application as DeskApp
        val start = app.pendingMirror
        app.pendingMirror = null
        if (start == null || data == null || resultCode != RESULT_OK) {
            try { app.invited?.close() } catch (_: java.io.IOException) {}
            app.invited = null
            Toast.makeText(this, R.string.mirror_denied, Toast.LENGTH_LONG).show()
            return
        }
        start.putExtra(MirrorService.EXTRA_CODE, resultCode).putExtra(MirrorService.EXTRA_DATA, data)
        if (Build.VERSION.SDK_INT >= 26) startForegroundService(start) else startService(start)
    }

    private fun buildMirrorCard(): View {
        val card = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            background = ui.rounded(ui.col(R.color.primary_light), 16, ui.col(R.color.primary), 1)
            setPadding(ui.dp(16), ui.dp(12), ui.dp(10), ui.dp(12))
        }
        mirrorText = ui.text("", 14f, R.color.text, true)
        card.addView(mirrorText, ui.lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        val stop = ui.text(R.string.mirror_stop, 14f, R.color.card, true).apply {
            setPadding(ui.dp(16), ui.dp(10), ui.dp(16), ui.dp(10))
            background = ui.ripple(ui.rounded(ui.col(R.color.danger), 10))
            setOnClickListener { startService(Intent(this@MainActivity, MirrorService::class.java).setAction(MirrorService.ACTION_STOP)) }
        }
        card.addView(stop)
        return card
    }

    // ------------------------------------------------------------------ settings
    private fun showSettings() {
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(ui.dp(24), ui.dp(8), ui.dp(24), 0) }
        fun label(res: Int) = box.addView(ui.text(res, 13f, R.color.muted).apply { setPadding(0, ui.dp(10), 0, 0) })
        fun spinner(items: List<String>, selected: Int): Spinner {
            val s = Spinner(this)
            s.adapter = ArrayAdapter(this, android.R.layout.simple_spinner_dropdown_item, items)
            s.setSelection(selected)
            box.addView(s, ui.lp(ViewGroup.LayoutParams.MATCH_PARENT, ui.dp(44)))
            return s
        }
        label(R.string.phone_name)
        val name = EditText(this).apply { setText(prefs.name); setSingleLine() }
        box.addView(name)
        label(R.string.language)
        val langs = listOf("auto", "en", "hy", "ru")
        val lang = spinner(listOf(getString(R.string.lang_auto), "English", "Հայերեն", "Русский"), maxOf(0, langs.indexOf(prefs.lang)))
        label(R.string.touch_mode)
        val mode = spinner(listOf(getString(R.string.mode_touchpad), getString(R.string.mode_direct)), if (prefs.directTouch) 1 else 0)
        label(R.string.speed)
        val speed = spinner(listOf(getString(R.string.speed_slow), getString(R.string.speed_normal), getString(R.string.speed_fast)), prefs.speed)
        label(R.string.quality)
        val quality = spinner(listOf(getString(R.string.q_best), getString(R.string.q_balanced), getString(R.string.q_fast)), prefs.quality)
        val forget = ui.text(R.string.forget_all, 15f, R.color.danger, true).apply {
            setPadding(0, ui.dp(16), 0, ui.dp(8))
            setOnClickListener {
                prefs.forgetAll()
                shownSignature = ""
                Toast.makeText(this@MainActivity, R.string.forgotten, Toast.LENGTH_SHORT).show()
            }
        }
        box.addView(forget)
        AlertDialog.Builder(this).setTitle(R.string.settings).setView(ScrollView(this).apply { addView(box) })
            .setPositiveButton(R.string.save) { _, _ ->
                prefs.name = name.text.toString()
                prefs.directTouch = mode.selectedItemPosition == 1
                prefs.speed = speed.selectedItemPosition
                prefs.quality = quality.selectedItemPosition
                val l = langs[lang.selectedItemPosition]
                if (l != prefs.lang) { prefs.lang = l; recreate() } else { shownSignature = ""; refresh() }
            }
            .setNegativeButton(android.R.string.cancel, null).show()
    }
}
