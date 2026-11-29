package com.plyg.airlink

import android.content.Context
import android.database.ContentObserver
import android.os.Handler
import android.os.Looper
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.util.Base64
import org.json.JSONArray
import org.json.JSONObject
import java.io.ByteArrayOutputStream

/**
 * Photo messages (MMS) as the phone's message store has them: the newest of each conversation,
 * a conversation's, and their pictures (scaled, as JPEG) for a paired computer.
 */
object Mms {
    private val MMS = Uri.parse("content://mms")
    private val PART = Uri.parse("content://mms/part")
    /** An MMS's id among a conversation's SMS ids (theirs are far smaller). */
    private const val ID_BASE = 1_000_000_000_000L
    private const val BOX_INBOX = 1
    private const val ADDR_FROM = 137
    private const val ADDR_TO = 151

    private var watching = false
    private var newest = -1L

    /** A new photo message: the computers refresh the conversation (as SmsBridge.received does for SMS). */
    fun watch(context: Context) {
        if (watching) return
        watching = true
        newest = newestId(context)
        val app = context.applicationContext
        try {
            app.contentResolver.registerContentObserver(MMS, true, object : ContentObserver(Handler(Looper.getMainLooper())) {
                override fun onChange(selfChange: Boolean) {
                    Thread {
                        try {
                            val id = newestId(app)
                            if (id <= newest) return@Thread
                            newest = id
                            app.contentResolver.query(MMS, arrayOf("thread_id", "msg_box"), "_id=?", arrayOf(id.toString()), null)?.use { c ->
                                if (c.moveToFirst() && c.getInt(1) == BOX_INBOX)
                                    SmsBridge.broadcastAll("sms.received", JSONObject().put("thread_id", c.getLong(0)).put("mms", true).toString())
                            }
                        } catch (_: Exception) {
                        }
                    }.start()
                }
            })
        } catch (_: Exception) {
            // (no MMS store, or no permission yet: watched as AirLink starts next)
            watching = false
        }
    }

    private fun newestId(context: Context): Long = try {
        context.contentResolver.query(MMS, arrayOf("_id"), null, null, "_id DESC")?.use { if (it.moveToFirst()) it.getLong(0) else 0L } ?: 0L
    } catch (_: Exception) {
        0L
    }

    class Latest(val thread: Long, val date: Long, val address: String, val text: String, val pictures: Int, val unread: Boolean) {
        fun snippet(): String = when {
            text.isNotEmpty() -> text
            pictures > 1 -> "📷 $pictures"
            else -> "📷"
        }
    }

    fun latestPerThread(context: Context): List<Latest> {
        val out = linkedMapOf<Long, Latest>()
        try {
            context.contentResolver.query(MMS, arrayOf("_id", "thread_id", "date", "msg_box", "read"), null, null, "date DESC")?.use { c ->
                var scanned = 0
                while (c.moveToNext() && scanned++ < 2000) {
                    val thread = c.getLong(1)
                    if (out.containsKey(thread)) continue
                    val id = c.getLong(0)
                    val inbox = c.getInt(3) == BOX_INBOX
                    val (text, pictures) = parts(context, id)
                    out[thread] = Latest(thread, c.getLong(2) * 1000, address(context, id, inbox), text.joinToString("\n"),
                        pictures.length(), inbox && c.getInt(4) == 0)
                }
            }
        } catch (_: Exception) {
            // No MMS store on this phone, or no access to it.
        }
        return out.values.toList()
    }

    fun inThread(context: Context, threadId: Long, max: Int): List<JSONObject> {
        val list = ArrayList<JSONObject>()
        try {
            context.contentResolver.query(MMS, arrayOf("_id", "date", "msg_box"), "thread_id=?", arrayOf(threadId.toString()),
                "date DESC")?.use { c ->
                while (c.moveToNext() && list.size < max) {
                    val id = c.getLong(0)
                    val (text, pictures) = parts(context, id)
                    val box = c.getInt(2)
                    list.add(JSONObject().put("id", ID_BASE + id).put("body", text.joinToString("\n")).put("date", c.getLong(1) * 1000)
                        .put("outgoing", box != BOX_INBOX).put("failed", box == 5).put("pictures", pictures))
                }
            }
        } catch (_: Exception) {
        }
        return list
    }

    /** An MMS's text parts and its pictures ({"part", "mime"}). */
    private fun parts(context: Context, mmsId: Long): Pair<List<String>, JSONArray> {
        val text = ArrayList<String>()
        val pictures = JSONArray()
        context.contentResolver.query(PART, arrayOf("_id", "ct", "text"), "mid=?", arrayOf(mmsId.toString()), null)?.use { c ->
            while (c.moveToNext()) {
                val mime = c.getString(1).orEmpty()
                when {
                    mime == "text/plain" -> c.getString(2)?.takeIf { it.isNotBlank() }?.let(text::add)
                    mime.startsWith("image/") -> pictures.put(JSONObject().put("part", c.getLong(0)).put("mime", mime))
                }
            }
        }
        return text to pictures
    }

    private fun address(context: Context, mmsId: Long, inbox: Boolean): String {
        context.contentResolver.query(Uri.parse("content://mms/$mmsId/addr"), arrayOf("address", "type"), null, null, null)?.use { c ->
            while (c.moveToNext()) {
                val type = c.getInt(1)
                if ((inbox && type == ADDR_FROM) || (!inbox && type == ADDR_TO)) return c.getString(0).orEmpty()
            }
        }
        return ""
    }

    /** A picture part, its longest side at most `side`, as base64 JPEG. */
    fun picture(context: Context, part: Long, side: Int): String? = try {
        val uri = Uri.parse("content://mms/part/$part")
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        context.contentResolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, bounds) }
        var sample = 1
        while (maxOf(bounds.outWidth, bounds.outHeight) / (sample * 2) >= side) sample *= 2
        val bitmap = context.contentResolver.openInputStream(uri)?.use {
            BitmapFactory.decodeStream(it, null, BitmapFactory.Options().apply { inSampleSize = sample })
        }
        bitmap?.let {
            val f = side.toFloat() / maxOf(it.width, it.height)
            val scaled = if (f < 1f) Bitmap.createScaledBitmap(it, (it.width * f).toInt().coerceAtLeast(1), (it.height * f).toInt().coerceAtLeast(1), true) else it
            val out = ByteArrayOutputStream()
            scaled.compress(Bitmap.CompressFormat.JPEG, 85, out)
            Base64.encodeToString(out.toByteArray(), Base64.NO_WRAP)
        }
    } catch (_: Exception) {
        null
    }
}
