package com.plyg.airlink

import android.content.Context
import android.content.pm.ActivityInfo
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.os.Build
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.view.Surface
import org.json.JSONArray
import org.json.JSONObject

/**
 * The phone as a gamepad: its gyroscope and accelerometer sent as the controller's motion
 * (`gamepad.motion`, in the controller's axes: the phone held sideways), and the game's rumble.
 */
object GamepadBridge : SensorEventListener {
    private var peer: String? = null
    private val accel = FloatArray(3)
    private var lastSent = 0L
    private var seq = 0L  // (the computer drops a reading older than one it has)

    fun setLandscape(activity: MainActivity?, on: Boolean) {
        activity?.runOnUiThread {
            activity.requestedOrientation = if (on) ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
                else ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
            // The whole screen for the controls: the status and navigation bars hidden (a swipe
            // from the edge shows them for a moment).
            val window = activity.window
            if (Build.VERSION.SDK_INT >= 30) {
                window.insetsController?.let { c ->
                    if (on) {
                        c.hide(android.view.WindowInsets.Type.systemBars())
                        c.systemBarsBehavior = android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                    } else {
                        c.show(android.view.WindowInsets.Type.systemBars())
                    }
                }
            } else {
                @Suppress("DEPRECATION")
                window.decorView.systemUiVisibility = if (on) (android.view.View.SYSTEM_UI_FLAG_FULLSCREEN or
                    android.view.View.SYSTEM_UI_FLAG_HIDE_NAVIGATION or android.view.View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY) else 0
            }
            if (Build.VERSION.SDK_INT >= 28) {
                window.attributes = window.attributes.apply {
                    layoutInDisplayCutoutMode = if (on) android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
                        else android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_DEFAULT
                }
            }
            if (on) window.addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
            else window.clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
    }

    fun startMotion(context: Context, peerId: String) {
        stopMotion(context)
        val sensors = context.getSystemService(SensorManager::class.java) ?: return
        peer = peerId
        sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER)?.let { sensors.registerListener(this, it, SensorManager.SENSOR_DELAY_GAME) }
        sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE)?.let { sensors.registerListener(this, it, SensorManager.SENSOR_DELAY_GAME) }
    }

    fun stopMotion(context: Context) {
        peer = null
        context.getSystemService(SensorManager::class.java)?.unregisterListener(this)
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}

    override fun onSensorChanged(event: SensorEvent) {
        val to = peer ?: return
        if (event.sensor.type == Sensor.TYPE_ACCELEROMETER) {
            event.values.copyInto(accel, 0, 0, 3)
            return
        }
        // Gyroscope: one message a reading, at most ~100 a second.
        val now = System.nanoTime()
        if (now - lastSent < 9_000_000L) return
        lastSent = now
        val rotation = (AirLinkService.appContext?.getSystemService(android.view.WindowManager::class.java))
            ?.defaultDisplay?.rotation ?: Surface.ROTATION_90
        val a = controllerAxes(accel, rotation)
        val g = controllerAxes(event.values, rotation)
        val body = JSONObject().put("a", JSONArray(a.map { it.toDouble() })).put("g", JSONArray(g.map { it.toDouble() })).put("s", ++seq)
        SmsBridge.send(to, "gamepad.motion", body)
    }

    /** The phone's axes (x right, y up, z out of the screen, upright) as a controller's held in
     *  front: x right, y up, z toward the player. */
    private fun controllerAxes(v: FloatArray, rotation: Int): FloatArray = when (rotation) {
        Surface.ROTATION_270 -> floatArrayOf(v[1], -v[0], v[2])
        Surface.ROTATION_90 -> floatArrayOf(-v[1], v[0], v[2])
        else -> floatArrayOf(v[0], v[1], v[2])
    }

    /** A press felt under the finger, by its kind: 0 tick, 1 click, 2 heavy click, 3 double click
     *  (the system's own short effects, as its keyboard's). */
    fun haptic(context: Context, kind: Int) {
        val vibrator = if (Build.VERSION.SDK_INT >= 31) context.getSystemService(VibratorManager::class.java)?.defaultVibrator
            else @Suppress("DEPRECATION") context.getSystemService(Vibrator::class.java)
        vibrator ?: return
        if (Build.VERSION.SDK_INT >= 29) {
            val effect = when (kind) {
                0 -> VibrationEffect.EFFECT_TICK
                2 -> VibrationEffect.EFFECT_HEAVY_CLICK
                3 -> VibrationEffect.EFFECT_DOUBLE_CLICK
                else -> VibrationEffect.EFFECT_CLICK
            }
            vibrator.vibrate(VibrationEffect.createPredefined(effect))
        } else {
            vibrator.vibrate(VibrationEffect.createOneShot(if (kind == 2) 18L else 10L, VibrationEffect.DEFAULT_AMPLITUDE))
        }
    }

    fun rumble(context: Context, strong: Int, weak: Int) {
        val vibrator = if (Build.VERSION.SDK_INT >= 31) context.getSystemService(VibratorManager::class.java)?.defaultVibrator
            else @Suppress("DEPRECATION") context.getSystemService(Vibrator::class.java)
        vibrator ?: return
        val level = maxOf(strong, weak)
        if (level <= 0) {
            vibrator.cancel()
            return
        }
        // (until the game says otherwise, as long as a rumble could last)
        val amplitude = if (vibrator.hasAmplitudeControl()) level.coerceIn(1, 255) else VibrationEffect.DEFAULT_AMPLITUDE
        vibrator.vibrate(VibrationEffect.createOneShot(5000, amplitude))
    }
}
