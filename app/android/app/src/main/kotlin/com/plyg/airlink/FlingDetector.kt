package com.plyg.airlink

import android.app.KeyguardManager
import android.content.ClipboardManager
import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.os.Build
import android.os.PowerManager
import android.os.SystemClock
import android.os.VibrationEffect
import android.os.Vibrator
import kotlin.math.abs
import kotlin.math.sqrt

/**
 * "Fling to send" (phase 4B): a quick push of the phone away from the user, toward the computer,
 * sends what is waiting (shared files, or the clipboard's text) to the last used computer.
 *
 * The phone is held facing the user, so the push is along the screen's normal, away from the
 * user: device -Z. What counts as one (so that handling the phone, walking with it or putting it
 * down doesn't):
 *  - the screen is on and unlocked, and the phone is held up (its screen tilted toward the face,
 *    not lying flat nor upside down);
 *  - it was still just before (a push starts from a held phone, not in the middle of shaking it);
 *  - the push is strong and lasts: linear acceleration along -Z past [PUSH] for a while, building
 *    a speed of at least [MIN_SPEED] toward the computer, with little sideways (X, Y) motion;
 *  - then the stop: +Z past [STOP] within [WINDOW_MS].
 * Listens only while a paired computer can take a fling ([setActive], from the app's core: none
 * online, or all set not to take flings, and the sensors are left alone). With AirLink on screen
 * it sends the shared files or the clipboard, with another app on screen what that app shows
 * (ForegroundContent).
 */
object FlingDetector : SensorEventListener {
    private const val PREFS = "airlink"
    private const val KEY = "fling_enabled"
    private const val PUSH = 11f           // m/s², the push's peak (away from the user)
    private const val STOP = 8f            // m/s², the stop's peak (opposite)
    private const val MIN_SPEED = 0.55f    // m/s the push builds toward the computer
    private const val SIDEWAYS = 0.6f     // left-right (X) motion may be at most this share of Z's, over the push
    private const val UPWARD = 1.6f       // up-down (Y, a wrist's arc) at most this share
    private const val STILL = 3f           // m/s²: the phone was this calm before the push
    private const val STILL_MS = 300L      //   for this long,
    private const val ONSET_MS = 150L      //   up to this long before the push's peak (its own start may move it)
    private const val WINDOW_MS = 450L     // push to stop
    private const val COOLDOWN_MS = 2000L
    private const val FLAT = 0.8f          // |gravity Z| / g past this: lying flat (screen up or down)

    private var manager: SensorManager? = null
    private var listening = false
    @Volatile private var active = false
    private var context: Context? = null
    private var lastFling = 0L
    private var gravity = floatArrayOf(0f, 9.81f, 0f)

    // The push under way: when it began, the speed it built (m/s, along -Z) and the sideways speed.
    private var pushAt = 0L
    private var speed = 0f
    private var sideways = 0f
    private var upward = 0f
    private var lastSampleNs = 0L
    // The last moments' motion (time, |linear acceleration|): how calm the phone was before a push.
    private val recent = ArrayDeque<Pair<Long, Float>>()

    @JvmStatic
    fun available(context: Context): Boolean =
        context.getSystemService(SensorManager::class.java)?.getDefaultSensor(Sensor.TYPE_LINEAR_ACCELERATION) != null

    /** The user's default for every computer (a computer's own setting may say otherwise). */
    @JvmStatic
    fun enabled(context: Context): Boolean =
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getBoolean(KEY, true)

    @JvmStatic
    fun setEnabled(context: Context, on: Boolean) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit().putBoolean(KEY, on).apply()
        AirLinkApi.changed(context)
    }

    /** A computer that takes flings is online (the core tells it as devices come and go). */
    @JvmStatic
    fun setActive(on: Boolean) {
        active = on
        val context = AirLinkService.appContext
        if (on && context != null) resume(context) else pause()
    }

    /** AirLink's service runs (the detector keeps the application context). */
    @JvmStatic
    fun resume(context: Context) {
        if (listening || !active) return
        @Suppress("NAME_SHADOWING") val context = context.applicationContext
        val sensors = context.getSystemService(SensorManager::class.java) ?: return
        val linear = sensors.getDefaultSensor(Sensor.TYPE_LINEAR_ACCELERATION) ?: return
        this.context = context
        manager = sensors
        listening = sensors.registerListener(this, linear, SensorManager.SENSOR_DELAY_GAME)
        sensors.getDefaultSensor(Sensor.TYPE_GRAVITY)?.let { sensors.registerListener(this, it, SensorManager.SENSOR_DELAY_UI) }
        reset()
        recent.clear()
    }

    @JvmStatic
    fun pause() {
        if (listening) manager?.unregisterListener(this)
        listening = false
        reset()
        context = null
    }

    private fun reset() {
        pushAt = 0L
        speed = 0f
        sideways = 0f
        upward = 0f
        lastSampleNs = 0L
    }

    override fun onSensorChanged(event: SensorEvent) {
        if (event.sensor.type == Sensor.TYPE_GRAVITY) {
            gravity = event.values.copyOf(3)
            return
        }
        val (x, y, z) = Triple(event.values[0], event.values[1], event.values[2])
        val now = SystemClock.elapsedRealtime()
        val dt = if (lastSampleNs == 0L) 0f else ((event.timestamp - lastSampleNs) / 1e9f).coerceIn(0f, 0.05f)
        lastSampleNs = event.timestamp
        val magnitude = sqrt(x * x + y * y + z * z)
        recent.addLast(now to magnitude)
        while (recent.isNotEmpty() && now - recent.first().first > STILL_MS + ONSET_MS + 100) recent.removeFirst()
        if (now - lastFling < COOLDOWN_MS) return
        if (pushAt == 0L) {
            // A push may start only from a held-up phone that was calm just before it began.
            if (z < -PUSH && abs(x) < SIDEWAYS * abs(z) && heldUp() && calmBefore(now)) {
                pushAt = now
                speed = -z * dt
                sideways = abs(x) * dt
                upward = abs(y) * dt
            }
            return
        }
        if (now - pushAt > WINDOW_MS) {
            reset()
            return
        }
        if (z < 0f) speed += -z * dt  // (still pushing: speed toward the computer)
        sideways += abs(x) * dt
        upward += abs(y) * dt
        if (z > STOP) {
            // The stop: a fling if the push was long and straight enough.
            val pushed = speed  // (kept: reset() clears it)
            val straight = sideways < SIDEWAYS * speed && upward < UPWARD * speed
            reset()
            if (pushed >= MIN_SPEED && straight && usable()) {
                lastFling = now
                flung()
            }
        }
    }

    /** Calm from [STILL_MS] + [ONSET_MS] before `now` to [ONSET_MS] before it (the push's own rise left out). */
    private fun calmBefore(now: Long): Boolean {
        val window = recent.filter { now - it.first in ONSET_MS..(ONSET_MS + STILL_MS) }
        return window.size >= 5 && window.all { it.second < STILL }
    }

    /** The screen faces the user: tilted up, neither flat nor upside down. */
    private fun heldUp(): Boolean {
        val (gx, gy, gz) = Triple(gravity[0], gravity[1], gravity[2])
        val g = sqrt(gx * gx + gy * gy + gz * gz).takeIf { it > 1f } ?: return false
        return abs(gz) / g < FLAT && gy > -0.3f * g
    }

    /** On and unlocked: a phone in a pocket or on the lock screen doesn't send. */
    private fun usable(): Boolean {
        val context = context ?: return false
        val power = context.getSystemService(PowerManager::class.java)
        val keyguard = context.getSystemService(KeyguardManager::class.java)
        return power?.isInteractive != false && keyguard?.isKeyguardLocked != true
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}

    private fun flung() {
        val context = context ?: return
        vibrate(context)
        if (!MainActivity.visible) {
            // Another app on screen: what it shows (Android keeps the clipboard from the background).
            if (MainActivity.nativeReady) ForegroundContent.fling(context)
            return
        }
        val text = try {
            context.getSystemService(ClipboardManager::class.java)?.primaryClip
                ?.takeIf { it.itemCount > 0 }?.getItemAt(0)?.coerceToText(context)?.toString().orEmpty()
        } catch (_: Exception) { "" }
        if (MainActivity.nativeReady) nativeFlung(text)
    }

    @Suppress("DEPRECATION")
    private fun vibrate(context: Context) {
        val vibrator = context.getSystemService(Vibrator::class.java) ?: return
        if (Build.VERSION.SDK_INT >= 26) vibrator.vibrate(VibrationEffect.createOneShot(40, VibrationEffect.DEFAULT_AMPLITUDE))
        else vibrator.vibrate(40)
    }

    @JvmStatic private external fun nativeFlung(clipboardText: String)
}
