package com.localdesk.app

import android.app.Application

class DeskApp : Application() {
    /** A connection from a PC that called, on its way from the list screen to the control screen. */
    @Volatile var invited: java.net.Socket? = null

    /** The mirror service's start, kept while Android asks whether the screen may be captured. */
    var pendingMirror: android.content.Intent? = null

    @Volatile var onNetworkChanged: (() -> Unit)? = null  // the list screen reopens its discovery socket

    override fun onCreate() {
        super.onCreate()
        // everything goes through the Wi-Fi, even when that Wi-Fi has no internet and mobile data is on
        LanBinder(this) { onNetworkChanged?.invoke() }.start()
    }
}
