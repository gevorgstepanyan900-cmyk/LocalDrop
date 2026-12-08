package com.localdrop.app

import android.content.Context
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.NetworkRequest
import android.os.Build

/**
 * Makes everything the app sends go through the Wi-Fi network.
 *
 * Why: when the Wi-Fi has no internet (a router without WAN, a phone hotspot, a local network) Android makes the mobile
 * data the "default" network. Sockets of an app then leave through the mobile network, and a connection to a local
 * address such as 192.168.1.20 simply times out - while incoming connections (the PC sending to the phone) still work.
 * Binding the process to the Wi-Fi network fixes exactly that. The app talks to nothing but the local network.
 */
class LanBinder(context: Context, private val onChanged: () -> Unit) {
    private val cm = context.applicationContext.getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager
    private var callback: ConnectivityManager.NetworkCallback? = null
    @Volatile private var bound: Network? = null

    fun start() {
        stop()
        try {
            val request = NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI).build()
            val cb = object : ConnectivityManager.NetworkCallback() {
                override fun onAvailable(network: Network) {
                    bind(network)
                    Hub.log("Wi-Fi network found: all traffic goes through it")
                    onChanged()  // the discovery socket must be opened again: it has to use this network
                }

                override fun onLost(network: Network) {
                    if (bound == network) {
                        Hub.log("Wi-Fi network lost")
                        bind(null)
                        onChanged()
                    }
                }
            }
            cm.registerNetworkCallback(request, cb)
            callback = cb
        } catch (_: Exception) {
            // without the permission / on a strange device the app simply behaves as before
        }
    }

    fun stop() {
        callback?.let { try { cm.unregisterNetworkCallback(it) } catch (_: Exception) {} }
        callback = null
        bind(null)
    }

    private fun bind(n: Network?) {
        try {
            if (Build.VERSION.SDK_INT >= 23) cm.bindProcessToNetwork(n)
            else @Suppress("DEPRECATION") ConnectivityManager.setProcessDefaultNetwork(n)
            bound = n
        } catch (_: Exception) {}
    }
}
