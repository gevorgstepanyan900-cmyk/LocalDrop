package com.localdrop.app

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.text.InputType
import android.view.Gravity
import android.view.Menu
import android.view.MenuItem
import android.view.View
import android.view.ViewGroup
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.CheckBox
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.ProgressBar
import android.widget.TextView
import android.widget.Toast

/** One screen: devices on the Wi-Fi, three "send" buttons, a progress bar. Built in code: no layout files, no libraries. */
class MainActivity : Activity(), Hub.Listener {
    private companion object {
        const val REQ_FILES = 1
        const val REQ_MEDIA = 2
        const val REQ_FOLDER = 3
        const val REQ_RECEIVE = 4
        const val REQ_NOTIF = 5
    }

    private lateinit var prefs: Prefs
    private lateinit var subtitle: TextView
    private lateinit var list: ListView
    private lateinit var adapter: ArrayAdapter<String>
    private lateinit var emptyView: TextView
    private lateinit var status: TextView
    private lateinit var progress: ProgressBar
    private lateinit var cancelButton: Button
    private lateinit var shareBar: LinearLayout
    private lateinit var shareText: TextView
    private lateinit var ipEdit: EditText

    private var peers: List<Peer> = emptyList()
    private var rows: List<String> = emptyList()
    private var selectedKey: String? = null
    private var sharedUris: List<Uri> = emptyList()
    private var askDialog: AlertDialog? = null
    private var askDialogId = -1
    private var settingsFolderLabel: TextView? = null

    private val ticker = object : Runnable {
        override fun run() {
            refreshPeers()
            refreshProgress()
            Hub.main.postDelayed(this, 500)
        }
    }

    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()

    private fun key(p: Peer) = p.ip + ":" + p.port

    // ================================================================== screen
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        prefs = Prefs(this)
        buildUi()
        handleIntent(intent)
        TransferService.start(this)
        if (Build.VERSION.SDK_INT >= 33 && !prefs.askedNotifications &&
            checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            prefs.askedNotifications = true
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), REQ_NOTIF)
        }
        if (prefs.receiveTree == null && !prefs.askedFolder) {
            prefs.askedFolder = true
            AlertDialog.Builder(this).setTitle(R.string.receive_folder).setMessage(R.string.folder_hint)
                .setPositiveButton(R.string.choose) { _, _ -> chooseReceiveFolder() }
                .setNegativeButton(android.R.string.cancel, null).show()
        }
    }

    private fun button(textRes: Int, onClick: () -> Unit): Button = Button(this).apply {
        setText(textRes)
        isAllCaps = false
        setOnClickListener { onClick() }
    }

    private fun buildUi() {
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16), dp(12), dp(16), dp(12))
        }
        val title = TextView(this).apply { setText(R.string.title_devices); textSize = 16f; setTypeface(typeface, android.graphics.Typeface.BOLD) }
        subtitle = TextView(this).apply { textSize = 13f; setTextColor(getColor2(R.color.muted)) }
        root.addView(title)
        root.addView(subtitle)

        list = ListView(this).apply { choiceMode = ListView.CHOICE_MODE_SINGLE }
        adapter = ArrayAdapter(this, android.R.layout.simple_list_item_single_choice, ArrayList<String>())
        list.adapter = adapter
        list.setOnItemClickListener { _, _, pos, _ -> peers.getOrNull(pos)?.let { selectedKey = key(it) } }
        emptyView = TextView(this).apply {
            setText(R.string.no_devices); gravity = Gravity.CENTER; setTextColor(getColor2(R.color.muted)); setPadding(dp(16), dp(16), dp(16), dp(16))
        }
        val frame = FrameLayout(this)
        frame.addView(list, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        frame.addView(emptyView, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        root.addView(frame, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))

        shareText = TextView(this).apply { textSize = 14f }
        shareBar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL; visibility = View.GONE
            addView(shareText, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
            addView(button(R.string.send_shared) { sendShared() })
        }
        root.addView(shareBar)

        val row = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val lp = { LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f) }
        row.addView(button(R.string.send_files) { pick(REQ_FILES) }, lp())
        row.addView(button(R.string.send_media) { pick(REQ_MEDIA) }, lp())
        row.addView(button(R.string.send_folder) { pick(REQ_FOLDER) }, lp())
        root.addView(row)

        ipEdit = EditText(this).apply { setHint(R.string.ip_hint); setSingleLine(); inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI; textSize = 14f }
        val ipRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL
            addView(ipEdit, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
            addView(button(R.string.add) { addManualIp() })
        }
        root.addView(ipRow)

        status = TextView(this).apply { setText(R.string.ready); textSize = 14f; setPadding(0, dp(8), 0, dp(4)); maxLines = 2 }
        progress = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply { max = 1000 }
        cancelButton = button(R.string.cancel) { Hub.cancelTransfer() }.apply { visibility = View.GONE }
        root.addView(status)
        root.addView(progress, LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        root.addView(cancelButton)
        setContentView(root)
    }

    @Suppress("DEPRECATION")
    private fun getColor2(id: Int): Int = if (Build.VERSION.SDK_INT >= 23) getColor(id) else resources.getColor(id)

    override fun onResume() {
        super.onResume()
        Hub.listener = this
        Hub.main.post(ticker)
        Hub.asks.values.firstOrNull()?.let { onAsk(it) }  // a question that arrived while the screen was off
        if (!Hub.listenOk) status.setText(R.string.listen_fail)
    }

    override fun onPause() {
        Hub.listener = null
        Hub.main.removeCallbacks(ticker)
        super.onPause()
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        handleIntent(intent)
    }

    // ================================================================== menu
    override fun onCreateOptionsMenu(menu: Menu): Boolean {
        menu.add(0, 1, 0, R.string.settings).setShowAsAction(MenuItem.SHOW_AS_ACTION_NEVER)
        menu.add(0, 3, 1, R.string.diagnostics).setShowAsAction(MenuItem.SHOW_AS_ACTION_NEVER)
        menu.add(0, 2, 2, R.string.exit).setShowAsAction(MenuItem.SHOW_AS_ACTION_NEVER)
        return true
    }

    override fun onOptionsItemSelected(item: MenuItem): Boolean {
        when (item.itemId) {
            1 -> showSettings()
            3 -> showDiagnostics()
            2 -> { TransferService.stop(this); finish() }
        }
        return true
    }

    /** What the app knows about the network and what it did: to be copied and sent when something does not work. */
    private fun showDiagnostics() {
        val version = try { packageManager.getPackageInfo(packageName, 0).versionName } catch (_: Exception) { "?" }
        val head = StringBuilder()
        head.append("LocalDrop ").append(version).append(", Android ").append(Build.VERSION.SDK_INT).append(", ").append(Build.MODEL).append('\n')
        head.append("this device: ").append(Net.localAddresses().joinToString { it.ip }.ifEmpty { "no Wi-Fi address" }).append('\n')
        head.append("receiving: ").append(if (Hub.listenOk) "port " + prefs.port + " open" else "FAILED to open the port").append('\n')
        head.append("devices seen: ").append(Hub.peers().joinToString { it.device.name + " (" + it.ip + ":" + it.port + ")" }.ifEmpty { "none" }).append("\n\n")
        val text = head.toString() + Hub.logText().ifEmpty { "(nothing yet)" }
        val tv = TextView(this).apply {
            this.text = text; textSize = 11f; typeface = android.graphics.Typeface.MONOSPACE; setTextIsSelectable(true); setPadding(dp(16), dp(8), dp(16), dp(8))
        }
        val scroll = android.widget.ScrollView(this).apply { addView(tv) }
        AlertDialog.Builder(this).setTitle(R.string.diagnostics).setView(scroll)
            .setPositiveButton(android.R.string.ok, null)
            .setNeutralButton(R.string.copy) { _, _ ->
                val cm = getSystemService(CLIPBOARD_SERVICE) as android.content.ClipboardManager
                cm.setPrimaryClip(android.content.ClipData.newPlainText("LocalDrop", text))
                Toast.makeText(this, R.string.copied, Toast.LENGTH_SHORT).show()
            }.show()
    }

    private fun treeLabel(): String {
        val t = prefs.receiveTree ?: return getString(R.string.default_folder)
        return Uri.parse(t).lastPathSegment ?: t
    }

    private fun showSettings() {
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(20), dp(8), dp(20), 0) }
        val name = EditText(this).apply { setText(prefs.name); setSingleLine(); filters = arrayOf(android.text.InputFilter.LengthFilter(40)) }
        box.addView(TextView(this).apply { setText(R.string.device_name) })
        box.addView(name)
        box.addView(TextView(this).apply { setText(R.string.receive_folder); setPadding(0, dp(12), 0, 0) })
        val folder = TextView(this).apply { text = treeLabel(); textSize = 13f; setTextColor(getColor2(R.color.muted)) }
        settingsFolderLabel = folder
        box.addView(folder)
        box.addView(button(R.string.choose) { chooseReceiveFolder() })
        val auto = CheckBox(this).apply { setText(R.string.auto_accept); isChecked = prefs.autoAccept }
        box.addView(auto)
        box.addView(button(R.string.forget_trusted) { prefs.clearTrusted(); Toast.makeText(this, R.string.trusted_cleared, Toast.LENGTH_SHORT).show() })
        AlertDialog.Builder(this).setTitle(R.string.settings).setView(box)
            .setPositiveButton(R.string.save) { _, _ ->
                prefs.name = name.text.toString()
                prefs.autoAccept = auto.isChecked
                TransferService.instance?.refreshIdentity()
                refreshPeers()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .setOnDismissListener { settingsFolderLabel = null }
            .show()
    }

    // ================================================================== picking and sending
    private fun pick(code: Int) {
        val i = when (code) {
            REQ_FOLDER -> Intent(Intent.ACTION_OPEN_DOCUMENT_TREE)
            else -> Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true).also {
                    if (code == REQ_MEDIA) it.putExtra(Intent.EXTRA_MIME_TYPES, arrayOf("image/*", "video/*"))
                }
        }
        try { startActivityForResult(i, code) } catch (e: Exception) { Toast.makeText(this, e.message ?: "?", Toast.LENGTH_LONG).show() }
    }

    private fun chooseReceiveFolder() {
        val i = Intent(Intent.ACTION_OPEN_DOCUMENT_TREE).addFlags(
            Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION or
                Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION or Intent.FLAG_GRANT_PREFIX_URI_PERMISSION,
        )
        try { startActivityForResult(i, REQ_RECEIVE) } catch (_: Exception) {}
    }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (resultCode != RESULT_OK || data == null) return
        when (requestCode) {
            REQ_FILES, REQ_MEDIA -> {
                val uris = ArrayList<Uri>()
                data.clipData?.let { c -> for (k in 0 until c.itemCount) c.getItemAt(k).uri?.let { uris.add(it) } }
                if (uris.isEmpty()) data.data?.let { uris.add(it) }
                send(uris, emptyList())
            }
            REQ_FOLDER -> data.data?.let { send(emptyList(), listOf(it)) }
            REQ_RECEIVE -> data.data?.let { uri ->
                try {
                    contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
                    prefs.receiveTree = uri.toString()
                    settingsFolderLabel?.text = treeLabel()
                } catch (e: Exception) {
                    Toast.makeText(this, e.message ?: "?", Toast.LENGTH_LONG).show()
                }
            }
        }
    }

    private fun selectedPeer(): Peer? = peers.firstOrNull { key(it) == selectedKey }

    private fun send(files: List<Uri>, trees: List<Uri>) {
        val peer = selectedPeer()
        if (peer == null) { status.setText(R.string.pick_device); return }
        if (files.isEmpty() && trees.isEmpty()) return
        if (Hub.busy) { status.setText(R.string.busy); return }
        val svc = TransferService.instance
        if (svc != null) {
            svc.sendItems(peer, files, trees)
        } else {  // the service was stopped: start it again and send when it is ready
            TransferService.start(this)
            Hub.main.postDelayed({ TransferService.instance?.sendItems(peer, files, trees) }, 800)
        }
    }

    private fun sendShared() {
        val list = sharedUris
        send(list, emptyList())
        sharedUris = emptyList()
        shareBar.visibility = View.GONE
    }

    private fun uriExtra(i: Intent): Uri? =
        if (Build.VERSION.SDK_INT >= 33) i.getParcelableExtra(Intent.EXTRA_STREAM, Uri::class.java)
        else @Suppress("DEPRECATION") i.getParcelableExtra(Intent.EXTRA_STREAM)

    private fun uriListExtra(i: Intent): List<Uri> =
        if (Build.VERSION.SDK_INT >= 33) i.getParcelableArrayListExtra(Intent.EXTRA_STREAM, Uri::class.java) ?: emptyList()
        else @Suppress("DEPRECATION") i.getParcelableArrayListExtra<Uri>(Intent.EXTRA_STREAM) ?: emptyList()

    /** "Share" from another app: the files wait until the user picks a device. */
    private fun handleIntent(i: Intent?) {
        if (i == null) return
        val shared = when (i.action) {
            Intent.ACTION_SEND -> listOfNotNull(uriExtra(i))
            Intent.ACTION_SEND_MULTIPLE -> uriListExtra(i)
            else -> return
        }
        if (shared.isEmpty()) return
        sharedUris = shared
        shareText.text = getString(R.string.share_ready_fmt, shared.size)
        shareBar.visibility = View.VISIBLE
        i.action = null
    }

    private fun addManualIp() {
        var s = ipEdit.text.toString().trim()
        var port = Proto.DEFAULT_TCP_PORT
        val colon = s.indexOf(':')
        if (colon >= 0) {
            port = s.substring(colon + 1).toIntOrNull() ?: 0
            s = s.substring(0, colon)
        }
        val parts = s.split('.')
        val ok = port in 1..65535 && parts.size == 4 && parts.all { p -> p.toIntOrNull()?.let { it in 0..255 } == true && p.length <= 3 }
        if (!ok) { status.setText(R.string.bad_ip); return }
        Hub.manual.add(Peer(DeviceInfo(ByteArray(16), s, '?'), s, port))
        ipEdit.setText("")
        refreshPeers()
    }

    // ================================================================== updates from the service
    private fun platform(p: Char) = when (p) { 'W' -> "Windows"; 'A' -> "Android"; 'L' -> "Linux"; else -> "?" }

    private fun refreshPeers() {
        val addrs = Net.localAddresses().joinToString(", ") { it.ip }
        subtitle.text = prefs.name + "  -  " + (if (addrs.isEmpty()) getString(R.string.no_wifi) else addrs)
        val all = Hub.peers().sortedBy { it.device.name.lowercase() }
        val newRows = all.map { it.device.name + "   -   " + platform(it.device.platform) + "   -   " + it.ip }
        if (newRows == rows && all.size == peers.size) return
        peers = all
        rows = newRows
        adapter.clear()
        adapter.addAll(newRows)
        adapter.notifyDataSetChanged()
        if (selectedPeer() == null) selectedKey = if (all.size == 1) key(all[0]) else null  // a single device is selected already
        val sel = all.indexOfFirst { key(it) == selectedKey }
        if (sel >= 0) list.setItemChecked(sel, true) else list.clearChoices()
        emptyView.visibility = if (all.isEmpty()) View.VISIBLE else View.GONE
    }

    private fun refreshProgress() {
        if (!Hub.busy) {
            cancelButton.visibility = View.GONE
            return
        }
        val total = Hub.total
        val done = Hub.done
        val pct = if (total > 0) minOf(100L, done * 100 / total).toInt() else 0
        progress.progress = if (total > 0) (done * 1000 / total).toInt() else 0
        val secs = (System.currentTimeMillis() - Hub.startMs) / 1000.0
        val speed = TransferService.sizeText(if (secs > 0.2) (done / secs).toLong() else 0L)
        status.text = getString(if (Hub.outgoing) R.string.sending_fmt else R.string.receiving_fmt, Hub.peerName, Hub.currentName, pct, speed)
        cancelButton.visibility = View.VISIBLE
    }

    override fun onPeers() = refreshPeers()

    override fun onFinished(message: String) {
        status.text = message
        progress.progress = 0
        cancelButton.visibility = View.GONE
        Toast.makeText(this, message, Toast.LENGTH_LONG).show()
    }

    override fun onAsk(req: AskRequest) {
        if (askDialogId == req.id && askDialog?.isShowing == true) return
        askDialog?.dismiss()
        val inc = req.incoming
        val text = getString(R.string.ask_fmt, inc.peer.name, platform(inc.peer.platform), inc.fileCount, TransferService.sizeText(inc.totalBytes))
        askDialogId = req.id
        askDialog = AlertDialog.Builder(this).setTitle(R.string.ask_title).setMessage(text).setCancelable(false)
            .setPositiveButton(R.string.accept) { _, _ -> Hub.answer(req.id, true, false) }
            .setNegativeButton(R.string.decline) { _, _ -> Hub.answer(req.id, false, false) }
            .setNeutralButton(R.string.always) { _, _ -> Hub.answer(req.id, true, true) }
            .show()
    }

    override fun onConnectFailed(name: String, ip: String, port: Int, reason: String) {
        AlertDialog.Builder(this).setTitle(R.string.connect_failed_title)
            .setMessage(getString(R.string.connect_failed_fmt, name, ip, port, reason))
            .setPositiveButton(android.R.string.ok, null).show()
    }

    override fun onAskDone(id: Int) {
        if (id == askDialogId) { askDialog?.dismiss(); askDialog = null }
    }
}
