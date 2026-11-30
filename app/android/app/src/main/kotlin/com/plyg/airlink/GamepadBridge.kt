package com.plyg.airlink

import android.content.Context
import android.content.pm.ActivityInfo
import android.Manifest
import android.content.pm.PackageManager
import android.hardware.Sensor
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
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

    /** A press felt under the finger, by its kind: 0 tick, 1 click, 2 heavy click, 3 double click.
     *  Short pulses of their own strength (the system's predefined effects are too faint on some
     *  phones, and follow its touch-feedback setting). */
    fun haptic(context: Context, kind: Int) {
        val vibrator = if (Build.VERSION.SDK_INT >= 31) context.getSystemService(VibratorManager::class.java)?.defaultVibrator
            else @Suppress("DEPRECATION") context.getSystemService(Vibrator::class.java)
        vibrator ?: return
        if (Build.VERSION.SDK_INT < 26) {
            @Suppress("DEPRECATION") vibrator.vibrate(if (kind == 2) 30L else 20L)
            return
        }
        val strong = vibrator.hasAmplitudeControl()
        val effect = when (kind) {
            0 -> VibrationEffect.createOneShot(14L, if (strong) 150 else VibrationEffect.DEFAULT_AMPLITUDE)
            2 -> VibrationEffect.createOneShot(30L, if (strong) 255 else VibrationEffect.DEFAULT_AMPLITUDE)
            3 -> if (strong) VibrationEffect.createWaveform(longArrayOf(0, 18, 60, 18), intArrayOf(0, 230, 0, 230), -1)
                 else VibrationEffect.createWaveform(longArrayOf(0, 18, 60, 18), -1)
            else -> VibrationEffect.createOneShot(22L, if (strong) 210 else VibrationEffect.DEFAULT_AMPLITUDE)
        }
        vibrator.vibrate(effect)
    }

    // ---- The microphone, as the DualSense's: 48 kHz mono, 40 ms at a time, to the computer.
    @Volatile private var mic: Thread? = null
    @Volatile private var micOn = false

    /** False: no permission yet (it is asked for; the button is pressed again). */
    fun startMic(activity: MainActivity?, peerId: String): Boolean {
        val context = activity ?: AirLinkService.appContext ?: return false
        if (context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            activity?.requestPermissions(arrayOf(Manifest.permission.RECORD_AUDIO), 7)
            return false
        }
        stopMic()
        micOn = true
        mic = Thread({
            var record: AudioRecord? = null
            try {
                val size = maxOf(3840 * 4, AudioRecord.getMinBufferSize(48000, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT))
                @Suppress("MissingPermission")
                val r = AudioRecord(MediaRecorder.AudioSource.VOICE_COMMUNICATION, 48000, AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_16BIT, size)
                record = r
                r.startRecording()
                val buffer = ByteArray(3840)
                while (micOn) {
                    val n = r.read(buffer, 0, buffer.size, AudioRecord.READ_BLOCKING)
                    if (n > 0) nativeSendMic(peerId, if (n == buffer.size) buffer else buffer.copyOf(n))
                }
            } catch (error: Exception) {
                android.util.Log.w("AirLink", "microphone", error)
            } finally {
                try { record?.stop() } catch (_: Exception) {}
                record?.release()
                nativeMicStopped(peerId)
            }
        }, "airlink-mic").apply { start() }
        return true
    }

    fun stopMic() {
        micOn = false
        mic?.join(500)
        mic = null
    }

    @JvmStatic private external fun nativeSendMic(peerId: String, pcm: ByteArray)
    @JvmStatic private external fun nativeMicStopped(peerId: String)

    // ---- Do Not Disturb while the gamepad is open (a setting) ----
    /** The filter there was before AirLink turned Do Not Disturb on; null: AirLink didn't. */
    private var dndBefore: Int? = null

    /** Whether AirLink may change Do Not Disturb: the system's access to it, or (as it is the
     *  notification listener) the listener's own request. */
    fun dndAllowed(context: Context): Boolean {
        val nm = context.getSystemService(android.app.NotificationManager::class.java) ?: return false
        return nm.isNotificationPolicyAccessGranted || AirLinkNotificationListener.connected()
    }

    fun openDndAccess(activity: MainActivity?) {
        try {
            activity?.startActivity(android.content.Intent(android.provider.Settings.ACTION_NOTIFICATION_POLICY_ACCESS_SETTINGS))
        } catch (_: Exception) {
        }
    }

    fun setDnd(context: Context, on: Boolean) {
        val nm = context.getSystemService(android.app.NotificationManager::class.java) ?: return
        val current = nm.currentInterruptionFilter
        fun request(filter: Int) {
            if (nm.isNotificationPolicyAccessGranted) nm.setInterruptionFilter(filter)
            else AirLinkNotificationListener.requestFilter(filter)
        }
        if (on) {
            // (already in Do Not Disturb by the user: left as it is, and not undone later)
            if (dndBefore != null || current != android.app.NotificationManager.INTERRUPTION_FILTER_ALL) return
            dndBefore = current
            request(android.app.NotificationManager.INTERRUPTION_FILTER_PRIORITY)
        } else {
            val before = dndBefore ?: return
            dndBefore = null
            // (changed meanwhile by the user: theirs stays)
            if (current == android.app.NotificationManager.INTERRUPTION_FILTER_PRIORITY) request(before)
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
