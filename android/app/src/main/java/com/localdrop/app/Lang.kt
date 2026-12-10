package com.localdrop.app

import android.content.Context
import android.content.res.Configuration
import java.util.Locale

/** The language of the app: "auto" = the phone's language, or "en" / "hy" / "ru" chosen in the settings. */
object Lang {
    /** A context whose strings are in the chosen language (the same context when the choice is "auto"). */
    fun wrap(base: Context): Context {
        val lang = base.getSharedPreferences("localdrop", Context.MODE_PRIVATE).getString("lang", "auto") ?: "auto"
        if (lang != "en" && lang != "hy" && lang != "ru") return base
        val cfg = Configuration(base.resources.configuration)
        cfg.setLocale(Locale(lang))
        return base.createConfigurationContext(cfg)
    }
}
