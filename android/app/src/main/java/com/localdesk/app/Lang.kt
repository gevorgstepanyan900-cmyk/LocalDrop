package com.localdesk.app

import android.content.Context
import android.content.res.Configuration
import java.util.Locale

/** The language of the app: "auto" = the phone's, or "en" / "hy" / "ru" chosen in the settings. */
object Lang {
    fun wrap(base: Context): Context {
        val lang = base.getSharedPreferences("localdesk", Context.MODE_PRIVATE).getString("lang", "auto") ?: "auto"
        if (lang != "en" && lang != "hy" && lang != "ru") return base
        val cfg = Configuration(base.resources.configuration)
        cfg.setLocale(Locale(lang))
        return base.createConfigurationContext(cfg)
    }
}
