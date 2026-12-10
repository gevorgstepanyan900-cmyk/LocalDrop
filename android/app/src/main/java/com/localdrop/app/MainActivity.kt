package com.localdrop.app

import android.Manifest
import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.content.res.ColorStateList
import android.content.pm.PackageManager
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.text.InputType
import android.text.TextUtils
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.ArrayAdapter
import android.widget.BaseAdapter
import android.widget.CheckBox
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.ImageButton
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.PopupMenu
import android.widget.ProgressBar
import android.widget.ScrollView
import android.widget.Spinner
import android.widget.TextView
import android.widget.Toast

/** One screen, built in code (no layout files, no libraries): header, short instructions, devices, three send buttons, status. */
class MainActivity : Activity(), Hub.Listener {
    private companion object {
        const val REQ_FILES = 1
        const val REQ_MEDIA = 2
        const val REQ_FOLDER = 3
        const val REQ_RECEIVE = 4
        const val REQ_NOTIF = 5
        val LANG_CODES = arrayOf("auto", "en", "hy", "ru")
    }

    private lateinit var prefs: Prefs
    private lateinit var subtitle: TextView
    private lateinit var hintWrap: View
    private lateinit var list: ListView
    private lateinit var adapter: PeerAdapter
    private lateinit var emptyCard: View
    private lateinit var targetLabel: TextView
    private lateinit var status: TextView
    private lateinit var progress: ProgressBar
    private lateinit var cancelButton: TextView
    private lateinit var shareBar: LinearLayout
    private lateinit var shareText: TextView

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

    @Suppress("DEPRECATION")
    private fun col(id: Int): Int = if (Build.VERSION.SDK_INT >= 23) getColor(id) else resources.getColor(id)

    override fun attachBaseContext(newBase: Context) {
        super.attachBaseContext(Lang.wrap(newBase))  // the language chosen in the settings
    }

    // ================================================================== small drawing helpers
    private fun rounded(fill: Int, radiusDp: Int, stroke: Int = 0, strokeDp: Int = 0): GradientDrawable = GradientDrawable().apply {
        setColor(fill)
        cornerRadius = dp(radiusDp).toFloat()
        if (strokeDp > 0) setStroke(dp(strokeDp), stroke)
    }

    private fun oval(fill: Int): GradientDrawable = GradientDrawable().apply { shape = GradientDrawable.OVAL; setColor(fill) }

    private fun withRipple(bg: Drawable): Drawable = RippleDrawable(ColorStateList.valueOf(0x331C64F2), bg, null)

    private fun label(textRes: Int, sp: Float, colorRes: Int, bold: Boolean = false): TextView = TextView(this).apply {
        setText(textRes)
        textSize = sp
        setTextColor(col(colorRes))
        if (bold) typeface = Typeface.DEFAULT_BOLD
    }

    private fun lp(w: Int, h: Int, weight: Float = 0f) = LinearLayout.LayoutParams(w, h, weight)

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

    private fun buildHeader(): View {
        val row = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setBackgroundColor(col(R.color.primary))
            setPadding(dp(16), dp(12), dp(4), dp(12))
        }
        row.addView(ImageView(this).apply { setImageResource(R.mipmap.ic_launcher) }, lp(dp(44), dp(44)))
        val texts = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(12), 0, dp(8), 0) }
        texts.addView(TextView(this).apply { text = "LocalDrop"; textSize = 20f; setTextColor(Color.WHITE); typeface = Typeface.DEFAULT_BOLD })
        subtitle = TextView(this).apply {
            textSize = 12f; setTextColor(col(R.color.header_sub)); maxLines = 1; ellipsize = TextUtils.TruncateAt.END
        }
        texts.addView(subtitle)
        row.addView(texts, lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        val menu = ImageButton(this).apply {
            setImageResource(R.drawable.ic_more)
            setColorFilter(Color.WHITE)
            setBackgroundColor(Color.TRANSPARENT)
            contentDescription = getString(R.string.menu)
            setOnClickListener { showMenu(it) }
        }
        row.addView(menu, lp(dp(48), dp(48)))
        return row
    }

    /** "How it works": three short steps, shown until the person closes it or a transfer has worked. */
    private fun buildHintCard(): View {
        val card = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            background = rounded(col(R.color.card), 14, col(R.color.border), 1)
            setPadding(dp(14), dp(12), dp(14), dp(4))
        }
        card.addView(label(R.string.hint_title, 15f, R.color.text, true))
        val steps = intArrayOf(R.string.hint_1, R.string.hint_2, R.string.hint_3)
        for ((i, id) in steps.withIndex()) {
            val r = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL; setPadding(0, dp(6), 0, 0) }
            val n = TextView(this).apply {
                text = (i + 1).toString(); gravity = Gravity.CENTER; textSize = 12f; setTextColor(Color.WHITE)
                typeface = Typeface.DEFAULT_BOLD; background = oval(col(R.color.primary))
            }
            r.addView(n, lp(dp(24), dp(24)))
            r.addView(label(id, 13.5f, R.color.text).apply { setPadding(dp(12), 0, 0, 0) }, lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
            card.addView(r)
        }
        card.addView(label(R.string.hint_receive, 12f, R.color.muted).apply { setPadding(0, dp(8), 0, 0) })
        val got = label(R.string.got_it, 14f, R.color.primary, true).apply {
            setPadding(dp(12), dp(6), dp(2), dp(8)); setOnClickListener { dismissHint() }
        }
        card.addView(got, lp(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { gravity = Gravity.END })
        return card
    }

    private fun actionCard(iconRes: Int, textRes: Int, onClick: () -> Unit): View {
        val c = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            setPadding(dp(4), dp(8), dp(4), dp(8))
            background = withRipple(rounded(col(R.color.card), 14, col(R.color.border), 1))
            isClickable = true
            setOnClickListener { onClick() }
        }
        c.addView(ImageView(this).apply { setImageResource(iconRes) }, lp(dp(30), dp(30)))
        c.addView(label(textRes, 13f, R.color.text, true).apply { gravity = Gravity.CENTER; setPadding(0, dp(6), 0, 0) })
        return c
    }

    private fun buildUi() {
        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setBackgroundColor(col(R.color.bg)) }
        root.addView(buildHeader())
        val body = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(16), dp(12), dp(16), dp(10)) }

        // The middle of the screen is one scrolling list: [how it works][title] device cards ... [empty state][add by IP].
        // So a small phone still shows the devices, and the instructions scroll away.
        adapter = PeerAdapter()
        list = ListView(this).apply {
            divider = ColorDrawable(Color.TRANSPARENT)
            dividerHeight = dp(8)
            selector = ColorDrawable(Color.TRANSPARENT)
            cacheColorHint = Color.TRANSPARENT
            isVerticalScrollBarEnabled = false
        }
        hintWrap = FrameLayout(this).apply {
            setPadding(0, 0, 0, dp(4))
            addView(buildHintCard())
        }
        if (!prefs.hintDone) list.addHeaderView(hintWrap, null, false)
        list.addHeaderView(label(R.string.title_devices, 14f, R.color.muted, true).apply { setPadding(dp(2), dp(4), 0, dp(2)) }, null, false)

        val empty = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            gravity = Gravity.CENTER
            background = rounded(col(R.color.card), 14, col(R.color.border), 1)
            setPadding(dp(20), dp(16), dp(20), dp(16))
        }
        empty.addView(ImageView(this).apply { setImageResource(R.drawable.ic_wifi) }, lp(dp(40), dp(40)))
        empty.addView(label(R.string.no_devices, 14f, R.color.muted).apply { gravity = Gravity.CENTER; setPadding(0, dp(10), 0, 0) })
        emptyCard = empty
        list.addFooterView(FrameLayout(this).apply { addView(empty) }, null, false)
        list.addFooterView(label(R.string.add_by_ip, 12.5f, R.color.primary).apply {
            setPadding(dp(2), dp(8), 0, dp(8)); setOnClickListener { showAddIp() }
        }, null, false)
        list.adapter = adapter  // after the header and footer views (needed before Android 4.4)
        list.setOnItemClickListener { _, _, pos, _ ->
            peers.getOrNull(pos - list.headerViewsCount)?.let { selectedKey = key(it) }
            adapter.notifyDataSetChanged()
            updateTarget()
        }
        body.addView(list, lp(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))

        // files shared from another app wait here until a device is chosen
        shareText = TextView(this).apply { textSize = 14f; setTextColor(col(R.color.text)) }
        shareBar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            visibility = View.GONE
            background = rounded(col(R.color.primary_light), 12, col(R.color.primary), 1)
            setPadding(dp(14), dp(8), dp(8), dp(8))
            addView(shareText, lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
            addView(label(R.string.send_shared, 14f, R.color.primary, true).apply {
                setPadding(dp(14), dp(10), dp(14), dp(10)); setOnClickListener { sendShared() }
            })
        }
        body.addView(shareBar, lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = dp(6); bottomMargin = dp(6) })

        targetLabel = TextView(this).apply { textSize = 14f; setPadding(dp(2), dp(6), 0, dp(6)); setTypeface(typeface, Typeface.BOLD) }
        body.addView(targetLabel)

        val actions = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val cardLp = { lp(0, dp(80), 1f).apply { setMargins(dp(4), 0, dp(4), 0) } }
        actions.addView(actionCard(R.drawable.ic_file, R.string.send_files) { pick(REQ_FILES) }, cardLp())
        actions.addView(actionCard(R.drawable.ic_image, R.string.send_media) { pick(REQ_MEDIA) }, cardLp())
        actions.addView(actionCard(R.drawable.ic_folder, R.string.send_folder) { pick(REQ_FOLDER) }, cardLp())
        body.addView(actions, lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { setMargins(-dp(4), 0, -dp(4), 0) })

        // status: one line of text, a thin progress bar, and Cancel while something is running
        val statusCard = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            background = rounded(col(R.color.card), 14, col(R.color.border), 1)
            setPadding(dp(16), dp(10), dp(16), dp(10))
        }
        status = TextView(this).apply { setText(R.string.ready); textSize = 14f; setTextColor(col(R.color.text)); maxLines = 2 }
        progress = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply {
            max = 1000
            if (Build.VERSION.SDK_INT >= 21) {
                progressTintList = ColorStateList.valueOf(col(R.color.primary))
                progressBackgroundTintList = ColorStateList.valueOf(col(R.color.border))
            }
        }
        cancelButton = label(R.string.cancel, 14f, R.color.primary, true).apply {
            setPadding(0, dp(6), dp(8), dp(2)); visibility = View.GONE; setOnClickListener { Hub.cancelTransfer() }
        }
        statusCard.addView(status)
        statusCard.addView(progress, lp(ViewGroup.LayoutParams.MATCH_PARENT, dp(14)).apply { topMargin = dp(8) })
        statusCard.addView(cancelButton)
        body.addView(statusCard, lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply { topMargin = dp(10) })

        root.addView(body, lp(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        setContentView(root)
        updateTarget()
    }

    override fun onResume() {
        super.onResume()
        Hub.listener = this
        Hub.main.post(ticker)
        Hub.asks.values.firstOrNull()?.let { onAsk(it) }  // a question that arrived while the screen was off
        if (!Hub.listenOk) status.setText(R.string.listen_fail)
        if (prefs.hintDone) removeHint()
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

    private fun removeHint() {
        list.removeHeaderView(hintWrap)  // does nothing when it is not there
    }

    private fun dismissHint() {
        prefs.hintDone = true
        removeHint()
    }

    // ================================================================== device cards
    private inner class PeerAdapter : BaseAdapter() {
        var items: List<Peer> = emptyList()
        override fun getCount() = items.size
        override fun getItem(position: Int) = items[position]
        override fun getItemId(position: Int) = position.toLong()
        override fun getView(position: Int, convertView: View?, parent: ViewGroup): View {
            val peer = items[position]
            val selected = key(peer) == selectedKey
            val row = LinearLayout(this@MainActivity).apply {
                orientation = LinearLayout.HORIZONTAL
                gravity = Gravity.CENTER_VERTICAL
                setPadding(dp(14), dp(12), dp(14), dp(12))
                background = rounded(
                    if (selected) col(R.color.primary_light) else col(R.color.card), 14,
                    if (selected) col(R.color.primary) else col(R.color.border), if (selected) 2 else 1,
                )
            }
            val tint = when (peer.device.platform) { 'A' -> col(R.color.green); 'W' -> col(R.color.primary); else -> col(R.color.muted) }
            val avatar = TextView(this@MainActivity).apply {
                text = platform(peer.device.platform).take(1); gravity = Gravity.CENTER; textSize = 16f
                setTextColor(Color.WHITE); typeface = Typeface.DEFAULT_BOLD; background = oval(tint)
            }
            row.addView(avatar, lp(dp(40), dp(40)))
            val texts = LinearLayout(this@MainActivity).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(14), 0, 0, 0) }
            texts.addView(TextView(this@MainActivity).apply {
                text = peer.device.name; textSize = 16f; setTextColor(col(R.color.text)); typeface = Typeface.DEFAULT_BOLD
                maxLines = 1; ellipsize = TextUtils.TruncateAt.END
            })
            val sub = if (peer.device.platform == '?') peer.ip else platform(peer.device.platform) + "   \u00B7   " + peer.ip
            texts.addView(TextView(this@MainActivity).apply { text = sub; textSize = 13f; setTextColor(col(R.color.muted)); maxLines = 1 })
            row.addView(texts, lp(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
            return row
        }
    }

    // ================================================================== menu and settings
    private fun showMenu(anchor: View) {
        val m = PopupMenu(this, anchor)
        m.menu.add(0, 1, 0, R.string.settings)
        m.menu.add(0, 3, 1, R.string.diagnostics)
        m.menu.add(0, 2, 2, R.string.exit)
        m.setOnMenuItemClickListener { item ->
            when (item.itemId) {
                1 -> showSettings()
                3 -> showDiagnostics()
                2 -> { TransferService.stop(this); finish() }
            }
            true
        }
        m.show()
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
            this.text = text; textSize = 11f; typeface = Typeface.MONOSPACE; setTextIsSelectable(true); setPadding(dp(16), dp(8), dp(16), dp(8))
        }
        val scroll = ScrollView(this).apply { addView(tv) }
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
        box.addView(TextView(this).apply { setText(R.string.language); setPadding(0, dp(14), 0, 0) })
        val names = arrayOf(getString(R.string.lang_auto), "English", "\u0540\u0561\u0575\u0565\u0580\u0565\u0576", "\u0420\u0443\u0441\u0441\u043A\u0438\u0439")
        val spinner = Spinner(this).apply {
            adapter = ArrayAdapter(this@MainActivity, android.R.layout.simple_spinner_dropdown_item, names)
            setSelection(LANG_CODES.indexOf(prefs.lang).coerceAtLeast(0))
        }
        box.addView(spinner)
        box.addView(TextView(this).apply { setText(R.string.receive_folder); setPadding(0, dp(14), 0, 0) })
        val folder = TextView(this).apply { text = treeLabel(); textSize = 13f; setTextColor(col(R.color.muted)) }
        settingsFolderLabel = folder
        box.addView(folder)
        box.addView(label(R.string.choose, 14f, R.color.primary, true).apply {
            setPadding(0, dp(8), dp(8), dp(8)); setOnClickListener { chooseReceiveFolder() }
        })
        val auto = CheckBox(this).apply { setText(R.string.auto_accept); isChecked = prefs.autoAccept }
        box.addView(auto)
        box.addView(label(R.string.forget_trusted, 14f, R.color.primary, true).apply {
            setPadding(0, dp(8), dp(8), dp(8))
            setOnClickListener { prefs.clearTrusted(); Toast.makeText(this@MainActivity, R.string.trusted_cleared, Toast.LENGTH_SHORT).show() }
        })
        AlertDialog.Builder(this).setTitle(R.string.settings).setView(ScrollView(this).apply { addView(box) })
            .setPositiveButton(R.string.save) { _, _ ->
                prefs.name = name.text.toString()
                prefs.autoAccept = auto.isChecked
                TransferService.instance?.refreshIdentity()
                val newLang = LANG_CODES[spinner.selectedItemPosition.coerceIn(0, LANG_CODES.size - 1)]
                if (newLang != prefs.lang) {
                    prefs.lang = newLang
                    recreate()  // the whole screen in the new language
                } else {
                    refreshPeers()
                }
            }
            .setNegativeButton(android.R.string.cancel, null)
            .setOnDismissListener { settingsFolderLabel = null }
            .show()
    }

    private fun showAddIp() {
        val edit = EditText(this).apply {
            setHint(R.string.ip_hint); setSingleLine(); inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_URI
        }
        val box = LinearLayout(this).apply { setPadding(dp(20), dp(8), dp(20), 0); addView(edit, lp(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT)) }
        AlertDialog.Builder(this).setTitle(R.string.add_by_ip).setView(box)
            .setPositiveButton(R.string.add) { _, _ -> addManualIp(edit.text.toString()) }
            .setNegativeButton(android.R.string.cancel, null).show()
    }

    // ================================================================== picking and sending
    private fun pick(code: Int) {
        if (selectedPeer() == null) {  // the person sees why nothing is sent, before choosing the files
            status.setText(R.string.pick_device)
            return
        }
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
        val items = sharedUris
        if (selectedPeer() == null) { status.setText(R.string.pick_device); return }
        send(items, emptyList())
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

    private fun addManualIp(input: String) {
        var s = input.trim()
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
        refreshPeers()
    }

    // ================================================================== updates from the service
    private fun platform(p: Char) = when (p) { 'W' -> "Windows"; 'A' -> "Android"; 'L' -> "Linux"; else -> "?" }

    private fun updateTarget() {
        val p = selectedPeer()
        if (p != null) {
            targetLabel.text = getString(R.string.send_to_fmt, p.device.name)
            targetLabel.setTextColor(col(R.color.text))
        } else {
            targetLabel.setText(R.string.send_to_none)
            targetLabel.setTextColor(col(R.color.muted))
        }
    }

    private fun refreshPeers() {
        val addrs = Net.localAddresses().joinToString(", ") { it.ip }
        subtitle.text = prefs.name + "   \u00B7   " + (if (addrs.isEmpty()) getString(R.string.no_wifi) else addrs)
        val all = Hub.peers().sortedBy { it.device.name.lowercase() }
        val newRows = all.map { it.device.name + "|" + it.device.platform + "|" + it.ip }
        if (newRows == rows && all.size == peers.size) return
        peers = all
        rows = newRows
        if (selectedPeer() == null) selectedKey = if (all.size == 1) key(all[0]) else null  // a single device is selected already
        adapter.items = all
        adapter.notifyDataSetChanged()
        emptyCard.visibility = if (all.isEmpty()) View.VISIBLE else View.GONE
        updateTarget()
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

    override fun onFinished(message: String, ok: Boolean) {
        status.text = message
        progress.progress = if (ok) 1000 else 0
        cancelButton.visibility = View.GONE
        if (ok) removeHint()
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
