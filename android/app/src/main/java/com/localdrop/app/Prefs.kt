package com.localdrop.app

import android.content.Context
import android.os.Build
import java.security.SecureRandom

/** Small settings store (SharedPreferences): device id (made once), name, receive folder, trusted devices. */
class Prefs(context: Context) {
    private val sp = context.applicationContext.getSharedPreferences("localdrop", Context.MODE_PRIVATE)

    val deviceId: ByteArray
        get() {
            val saved = sp.getString("id", null)?.let { fromHex(it, 16) }
            if (saved != null) return saved
            val id = ByteArray(16).also { SecureRandom().nextBytes(it) }
            id[0] = (id[0].toInt() or 1).toByte()
            sp.edit().putString("id", toHex(id)).apply()
            return id
        }

    var name: String
        get() = cleanName(sp.getString("name", null) ?: (Build.MODEL ?: "Android"))
        set(v) { sp.edit().putString("name", cleanName(v)).apply() }

    var receiveTree: String?
        get() = sp.getString("tree", null)
        set(v) { sp.edit().putString("tree", v).apply() }

    var autoAccept: Boolean
        get() = sp.getBoolean("auto", true)
        set(v) { sp.edit().putBoolean("auto", v).apply() }

    /** "auto", "en", "hy" or "ru". */
    var lang: String
        get() = sp.getString("lang", "auto") ?: "auto"
        set(v) { sp.edit().putString("lang", if (v == "en" || v == "hy" || v == "ru") v else "auto").apply() }

    /** The "How it works" card was closed, or a transfer already worked. */
    var hintDone: Boolean
        get() = sp.getBoolean("hint_done", false)
        set(v) { sp.edit().putBoolean("hint_done", v).apply() }

    var askedNotifications: Boolean
        get() = sp.getBoolean("asked_notif", false)
        set(v) { sp.edit().putBoolean("asked_notif", v).apply() }

    var askedFolder: Boolean
        get() = sp.getBoolean("asked_folder", false)
        set(v) { sp.edit().putBoolean("asked_folder", v).apply() }

    val port: Int get() = Proto.DEFAULT_TCP_PORT

    fun device(): DeviceInfo = DeviceInfo(deviceId, name, 'A')

    private fun trustedSet(): MutableSet<String> = HashSet(sp.getStringSet("trusted", emptySet()) ?: emptySet())

    fun isTrusted(d: DeviceInfo): Boolean = trustedSet().any { it.startsWith(d.idHex + "|") }

    fun addTrusted(d: DeviceInfo) {
        val s = trustedSet()
        if (s.any { it.startsWith(d.idHex + "|") }) return
        s.add(d.idHex + "|" + cleanName(d.name))
        sp.edit().putStringSet("trusted", s).apply()
    }

    fun clearTrusted() { sp.edit().remove("trusted").apply() }
}
