package com.localdesk.app

import android.content.Context
import android.os.Build

/** A computer we have logged into before: with `key` the next login needs no PIN. */
class SavedHost(val id: String, val name: String, val ip: String, val port: Int, val key: ByteArray)

class Prefs(context: Context) {
    private val sp = context.getSharedPreferences("localdesk", Context.MODE_PRIVATE)

    val deviceId: ByteArray
        get() {
            val saved = sp.getString("id", null)
            if (saved != null && saved.length == 32) return Crypto.fromHex(saved)
            val id = Crypto.random(16)
            sp.edit().putString("id", Crypto.toHex(id)).apply()
            return id
        }

    var name: String
        get() = sp.getString("name", null) ?: (Build.MODEL ?: "Android")
        set(v) { sp.edit().putString("name", v.trim().take(40).ifEmpty { Build.MODEL ?: "Android" }).apply() }

    var lang: String
        get() = sp.getString("lang", "auto") ?: "auto"
        set(v) { sp.edit().putString("lang", if (v == "en" || v == "hy" || v == "ru") v else "auto").apply() }

    var directTouch: Boolean
        get() = sp.getBoolean("direct", false)
        set(v) { sp.edit().putBoolean("direct", v).apply() }

    /** 0 slow, 1 normal, 2 fast */
    var speed: Int
        get() = sp.getInt("speed", 1)
        set(v) { sp.edit().putInt("speed", v.coerceIn(0, 2)).apply() }

    fun sensitivity(): Float = when (speed) { 0 -> 1.0f; 2 -> 2.2f; else -> 1.5f }

    /** 0 best, 1 balanced, 2 fastest */
    var quality: Int
        get() = sp.getInt("quality", 1)
        set(v) { sp.edit().putInt("quality", v.coerceIn(0, 2)).apply() }

    var hintDone: Boolean
        get() = sp.getBoolean("hint_done", false)
        set(v) { sp.edit().putBoolean("hint_done", v).apply() }

    /** "Second screen" mode: connect straight to the PC's second screen. */
    var secondScreen: Boolean
        get() = sp.getBoolean("second_screen", false)
        set(v) { sp.edit().putBoolean("second_screen", v).apply() }

    var helpShown: Boolean
        get() = sp.getBoolean("help_shown", false)
        set(v) { sp.edit().putBoolean("help_shown", v).apply() }

    fun hosts(): List<SavedHost> {
        val out = ArrayList<SavedHost>()
        for (e in sp.getStringSet("hosts", emptySet()) ?: emptySet()) {
            val p = e.split('|', limit = 5)
            if (p.size != 5 || p[0].length != 32 || p[1].length != 64) continue
            val port = p[3].toIntOrNull() ?: continue
            out.add(SavedHost(p[0], p[4], p[2], port, Crypto.fromHex(p[1])))
        }
        return out.sortedBy { it.name.lowercase() }
    }

    fun saveHost(h: SavedHost) {
        val set = HashSet((sp.getStringSet("hosts", emptySet()) ?: emptySet()).filter { !it.startsWith(h.id + "|") })
        set.add(h.id + "|" + Crypto.toHex(h.key) + "|" + h.ip + "|" + h.port + "|" + h.name.replace('\n', ' '))
        sp.edit().putStringSet("hosts", set).apply()
    }

    fun forget(id: String) {
        val set = HashSet((sp.getStringSet("hosts", emptySet()) ?: emptySet()).filter { !it.startsWith("$id|") })
        sp.edit().putStringSet("hosts", set).apply()
    }

    fun forgetAll() { sp.edit().remove("hosts").apply() }
}
