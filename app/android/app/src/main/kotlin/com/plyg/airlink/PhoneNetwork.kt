package com.plyg.airlink

import android.Manifest
import android.app.Activity
import android.content.Context
import android.content.pm.PackageManager
import android.net.wifi.WifiManager
import android.os.Build
import android.os.Handler
import android.os.Looper

/**
 * The phone's own Wi-Fi network, for a computer that shares no network with it (no router, or a
 * guest network that keeps devices apart): Android's local-only hotspot, a WPA2/WPA3 network with
 * a name and password Android makes up each time, without internet. The computer joins it with
 * that name and password, then reaches AirLink on the phone at the network's gateway; pairing
 * goes on as on any network. It stays up until closed here, or until AirLink's process ends.
 */
object PhoneNetwork {
    const val PERMISSION = 7101

    // What the app shows (read by the native side): 0 closed, 1 opening, 2 open, 3 failed.
    @Volatile private var state = 0
    @Volatile private var ssid = ""
    @Volatile private var password = ""
    @Volatile private var error = ""
    private var reservation: WifiManager.LocalOnlyHotspotReservation? = null

    // Android 13 and newer ask for nearby Wi-Fi devices (without location); older ones, location
    // (precise; Android 12 asks for it together with approximate).
    private fun permission(): String =
        if (Build.VERSION.SDK_INT >= 33) Manifest.permission.NEARBY_WIFI_DEVICES
        else Manifest.permission.ACCESS_FINE_LOCATION

    private fun asked(): Array<String> =
        if (Build.VERSION.SDK_INT in 31..32) arrayOf(permission(), Manifest.permission.ACCESS_COARSE_LOCATION)
        else arrayOf(permission())

    /** `state\tname\tpassword\terror`. */
    fun snapshot(): String = "$state\t$ssid\t$password\t$error"

    fun start(activity: Activity?) {
        val context = activity ?: AirLinkService.appContext ?: return
        if (state == 1 || state == 2) return
        if (context.checkSelfPermission(permission()) != PackageManager.PERMISSION_GRANTED) {
            if (activity == null) return fail("permission")
            state = 1
            activity.requestPermissions(asked(), PERMISSION)
            return
        }
        open(context)
    }

    fun permissionResult(activity: Activity) {
        if (state != 1) return
        if (activity.checkSelfPermission(permission()) == PackageManager.PERMISSION_GRANTED) open(activity)
        else fail("permission")
    }

    fun stop() {
        Handler(Looper.getMainLooper()).post {
            reservation?.close()
            reservation = null
            state = 0
            ssid = ""
            password = ""
            error = ""
        }
    }

    private fun fail(why: String) {
        reservation?.close()
        reservation = null
        state = 3
        ssid = ""
        password = ""
        error = why
    }

    private fun open(context: Context) {
        val wifi = context.applicationContext.getSystemService(WifiManager::class.java) ?: return fail("generic")
        state = 1
        error = ""
        val main = Handler(Looper.getMainLooper())
        main.post {
            try {
                wifi.startLocalOnlyHotspot(object : WifiManager.LocalOnlyHotspotCallback() {
                    override fun onStarted(r: WifiManager.LocalOnlyHotspotReservation) {
                        reservation = r
                        if (Build.VERSION.SDK_INT >= 30) {
                            val config = r.softApConfiguration
                            @Suppress("DEPRECATION")
                            ssid = (if (Build.VERSION.SDK_INT >= 33) config.wifiSsid?.toString() else config.ssid)
                                ?.removeSurrounding("\"") ?: ""
                            password = config.passphrase ?: ""
                        } else {
                            @Suppress("DEPRECATION")
                            val config = r.wifiConfiguration
                            @Suppress("DEPRECATION")
                            ssid = config?.SSID?.removeSurrounding("\"") ?: ""
                            @Suppress("DEPRECATION")
                            password = config?.preSharedKey?.removeSurrounding("\"") ?: ""
                        }
                        state = if (ssid.isEmpty()) { r.close(); reservation = null; error = "generic"; 3 } else 2
                    }

                    override fun onStopped() {
                        reservation = null
                        if (state == 2) {
                            state = 0
                            ssid = ""
                            password = ""
                        }
                    }

                    override fun onFailed(reason: Int) {
                        fail(when (reason) {
                            ERROR_TETHERING_DISALLOWED -> "disallowed"
                            ERROR_INCOMPATIBLE_MODE -> "tethering"
                            ERROR_NO_CHANNEL -> "channel"
                            else -> "generic"
                        })
                    }
                }, main)
            } catch (_: SecurityException) {
                fail(if (Build.VERSION.SDK_INT >= 33) "permission" else "location")
            } catch (_: IllegalStateException) {
                fail("busy")  // (another of this app's requests is still open)
            }
        }
    }
}
