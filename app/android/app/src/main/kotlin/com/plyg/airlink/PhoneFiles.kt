package com.plyg.airlink

import android.Manifest
import android.app.Activity
import android.content.ContentUris
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.media.ThumbnailUtils
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.provider.MediaStore
import android.provider.Settings
import android.util.Base64
import android.util.Size
import org.json.JSONArray
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.io.File
import java.util.concurrent.Executors

/**
 * The phone's files and gallery for a paired computer: small pictures of files and the photos and
 * videos as MediaStore has them, newest first. (Listing folders, deleting, renaming and sending
 * files is native: app_state.cpp.)
 */
object PhoneFiles {
    private val worker = Executors.newFixedThreadPool(3) { task -> Thread(task, "airlink-files") }
    private const val THUMB = 256
    private const val PAGE = 120

    /** All files (Android 11+: "All files access"; before: storage read and write). */
    @JvmStatic
    fun granted(context: Context): Boolean =
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) Environment.isExternalStorageManager()
        else context.checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED &&
            context.checkSelfPermission(Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED

    @JvmStatic
    fun request(activity: Activity) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val app = Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:${activity.packageName}"))
            try {
                activity.startActivity(app)
            } catch (_: Exception) {
                activity.startActivity(Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION))
            }
        } else {
            activity.requestPermissions(arrayOf(Manifest.permission.READ_EXTERNAL_STORAGE, Manifest.permission.WRITE_EXTERNAL_STORAGE), 6)
        }
    }

    /** The storage's root as the computer sees it ("/storage/emulated/0"). */
    @JvmStatic
    fun root(): String = Environment.getExternalStorageDirectory().absolutePath

    fun handle(context: Context, peerId: String, kind: String, request: JSONObject) {
        worker.execute {
            try {
                val req = request.opt("req")
                if (kind == "media.list" || kind == "media.thumb") {
                    // API 5 (asked for an app through the computer's or another phone's AirLink): the
                    // answer carries the asker's req; an error comes as files.error.
                    fun answer(k: String, body: JSONObject) {
                        SmsBridge.send(peerId, k, body.put("req", req))
                    }
                    if (!granted(context)) {
                        answer("files.error", JSONObject().put("path", "").put("error", "no_permission"))
                        return@execute
                    }
                    val audio = request.optString("kind") == "audio"
                    if (kind == "media.list") {
                        val offset = request.optInt("offset").coerceAtLeast(0)
                        answer("media.page", if (audio) music(context, offset) else gallery(context, offset))
                    } else {
                        val id = request.optLong("id")
                        val size = request.optInt("size", THUMB).coerceIn(32, 1024)
                        val jpeg = if (audio) coverThumb(context, id, size) else visualThumb(context, id, size)
                        if (jpeg != null) answer("media.picture", JSONObject().put("id", id).put("jpeg", jpeg))
                        else answer("files.error", JSONObject().put("path", "").put("error", "no_thumb"))
                    }
                    return@execute
                }
                if (!granted(context)) {
                    reply(peerId, kind, JSONObject().put("error", "no_permission")
                        .put("path", request.optString("path")).put("id", request.optLong("id")))
                    return@execute
                }
                when (kind) {
                    "files.thumb_request" -> {
                        val path = request.getString("path")
                        val out = JSONObject().put("path", path)
                        val jpeg = fileThumb(File(path))
                        if (jpeg != null) out.put("jpeg", jpeg) else out.put("error", "none")
                        reply(peerId, "files.thumb", out)
                    }
                    "gallery.list" -> reply(peerId, "gallery.page", gallery(context, request.optInt("offset").coerceAtLeast(0)))
                    "gallery.thumb_request" -> {
                        val id = request.getLong("id")
                        val out = JSONObject().put("id", id)
                        val jpeg = mediaThumb(context, id, request.optBoolean("video"))
                        if (jpeg != null) out.put("jpeg", jpeg) else out.put("error", "none")
                        reply(peerId, "gallery.thumb", out)
                    }
                }
            } catch (error: Exception) {
                android.util.Log.w("AirLink", "files request $kind failed", error)
            }
        }
    }

    private fun reply(peerId: String, kind: String, body: JSONObject) {
        val answer = when (kind) {
            "gallery.list" -> "gallery.page"
            "files.thumb_request" -> "files.thumb"
            "gallery.thumb_request" -> "gallery.thumb"
            else -> kind
        }
        SmsBridge.send(peerId, answer, body)
    }

    private val videoExtensions = setOf("mp4", "m4v", "mov", "mkv", "webm", "3gp", "avi")
    private val imageExtensions = setOf("jpg", "jpeg", "png", "gif", "webp", "bmp", "heic", "heif", "avif")

    private fun fileThumb(file: File): String? {
        val ext = file.extension.lowercase()
        val bitmap: Bitmap? = try {
            when {
                Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q && ext in videoExtensions ->
                    ThumbnailUtils.createVideoThumbnail(file, Size(THUMB, THUMB), null)
                Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q && ext in imageExtensions ->
                    ThumbnailUtils.createImageThumbnail(file, Size(THUMB, THUMB), null)
                ext in imageExtensions -> sampled(file)
                else -> null
            }
        } catch (_: Exception) {
            null
        }
        return bitmap?.let(::jpeg)
    }

    private fun sampled(file: File): Bitmap? {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(file.path, bounds)
        var sample = 1
        while (bounds.outWidth / (sample * 2) >= THUMB && bounds.outHeight / (sample * 2) >= THUMB) sample *= 2
        return BitmapFactory.decodeFile(file.path, BitmapFactory.Options().apply { inSampleSize = sample })
    }

    private fun mediaThumb(context: Context, id: Long, video: Boolean): String? {
        val base = if (video) MediaStore.Video.Media.EXTERNAL_CONTENT_URI else MediaStore.Images.Media.EXTERNAL_CONTENT_URI
        val uri = ContentUris.withAppendedId(base, id)
        val bitmap: Bitmap? = try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) context.contentResolver.loadThumbnail(uri, Size(THUMB, THUMB), null)
            else if (video) @Suppress("DEPRECATION") MediaStore.Video.Thumbnails.getThumbnail(
                context.contentResolver, id, MediaStore.Video.Thumbnails.MINI_KIND, null)
            else @Suppress("DEPRECATION") MediaStore.Images.Thumbnails.getThumbnail(
                context.contentResolver, id, MediaStore.Images.Thumbnails.MINI_KIND, null)
        } catch (_: Exception) {
            null
        }
        return bitmap?.let(::jpeg)
    }

    /** A photo's or video's small picture, at most `size` pixels on its longer side. */
    private fun visualThumb(context: Context, id: Long, size: Int): String? {
        var video = false
        context.contentResolver.query(ContentUris.withAppendedId(MediaStore.Files.getContentUri("external"), id),
            arrayOf(MediaStore.Files.FileColumns.MEDIA_TYPE), null, null, null)?.use { c ->
            if (!c.moveToFirst()) return null
            video = c.getInt(0) == MediaStore.Files.FileColumns.MEDIA_TYPE_VIDEO
        } ?: return null
        val base = if (video) MediaStore.Video.Media.EXTERNAL_CONTENT_URI else MediaStore.Images.Media.EXTERNAL_CONTENT_URI
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return mediaThumb(context, id, video)
        return try {
            jpeg(context.contentResolver.loadThumbnail(ContentUris.withAppendedId(base, id), Size(size, size), null), size)
        } catch (_: Exception) {
            null
        }
    }

    /** A song's cover (its album's picture), at most `size` pixels on its longer side. */
    private fun coverThumb(context: Context, id: Long, size: Int): String? {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return null
        return try {
            jpeg(context.contentResolver.loadThumbnail(ContentUris.withAppendedId(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, id),
                Size(size, size), null), size)
        } catch (_: Exception) {
            null
        }
    }

    /** A page of the music, by artist, album and track. */
    private fun music(context: Context, offset: Int): JSONObject {
        val cols = arrayOf(MediaStore.Audio.Media._ID, MediaStore.Audio.Media.DISPLAY_NAME, MediaStore.Audio.Media.DATA,
            MediaStore.Audio.Media.SIZE, MediaStore.Audio.Media.DATE_MODIFIED, MediaStore.Audio.Media.TITLE, MediaStore.Audio.Media.ARTIST,
            MediaStore.Audio.Media.ALBUM, MediaStore.Audio.Media.TRACK, MediaStore.Audio.Media.DURATION)
        val items = JSONArray()
        var total = 0
        context.contentResolver.query(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, cols, "${MediaStore.Audio.Media.IS_MUSIC} != 0", null,
            "${MediaStore.Audio.Media.ARTIST} COLLATE NOCASE, ${MediaStore.Audio.Media.ALBUM} COLLATE NOCASE, " +
                "${MediaStore.Audio.Media.TRACK}, ${MediaStore.Audio.Media.TITLE} COLLATE NOCASE")?.use { c ->
            total = c.count
            if (offset < total && c.moveToPosition(offset)) {
                do {
                    val artist = c.getString(6).orEmpty().let { if (it == "<unknown>") "" else it }
                    items.put(JSONObject().put("id", c.getLong(0)).put("name", c.getString(1).orEmpty())
                        .put("path", c.getString(2).orEmpty()).put("size", c.getLong(3)).put("date", c.getLong(4) * 1000)
                        .put("title", c.getString(5).orEmpty()).put("artist", artist).put("album", c.getString(7).orEmpty())
                        .put("track", c.getInt(8) % 1000).put("duration", c.getLong(9)))
                } while (items.length() < PAGE && c.moveToNext())
            }
        }
        return JSONObject().put("offset", offset).put("total", total).put("items", items)
    }

    private fun jpeg(bitmap: Bitmap, side: Int = THUMB): String {
        val scaled = if (bitmap.width > side || bitmap.height > side) {
            val f = side.toFloat() / maxOf(bitmap.width, bitmap.height)
            Bitmap.createScaledBitmap(bitmap, (bitmap.width * f).toInt().coerceAtLeast(1), (bitmap.height * f).toInt().coerceAtLeast(1), true)
        } else bitmap
        val out = ByteArrayOutputStream()
        scaled.compress(Bitmap.CompressFormat.JPEG, 80, out)
        return Base64.encodeToString(out.toByteArray(), Base64.NO_WRAP)
    }

    /** A page of the photos and videos, newest first. */
    private fun gallery(context: Context, offset: Int): JSONObject {
        val uri = MediaStore.Files.getContentUri("external")
        val cols = arrayOf(MediaStore.Files.FileColumns._ID, MediaStore.Files.FileColumns.DISPLAY_NAME,
            MediaStore.Files.FileColumns.DATA, MediaStore.Files.FileColumns.SIZE, MediaStore.Files.FileColumns.MEDIA_TYPE,
            MediaStore.Files.FileColumns.DATE_MODIFIED, "datetaken", "duration", "bucket_display_name", "width", "height")
        val selection = "${MediaStore.Files.FileColumns.MEDIA_TYPE} IN (${MediaStore.Files.FileColumns.MEDIA_TYPE_IMAGE}," +
            "${MediaStore.Files.FileColumns.MEDIA_TYPE_VIDEO})"
        val items = JSONArray()
        var total = 0
        context.contentResolver.query(uri, cols, selection, null,
            "datetaken DESC, ${MediaStore.Files.FileColumns.DATE_MODIFIED} DESC")?.use { c ->
            total = c.count
            if (offset < total && c.moveToPosition(offset)) {
                do {
                    val taken = c.getLong(6)
                    items.put(JSONObject().put("id", c.getLong(0)).put("name", c.getString(1).orEmpty())
                        .put("path", c.getString(2).orEmpty()).put("size", c.getLong(3))
                        .put("video", c.getInt(4) == MediaStore.Files.FileColumns.MEDIA_TYPE_VIDEO)
                        .put("date", if (taken > 0) taken else c.getLong(5) * 1000)
                        .put("duration", c.getLong(7)).put("album", c.getString(8).orEmpty())
                        .put("width", c.getInt(9)).put("height", c.getInt(10)))
                } while (items.length() < PAGE && c.moveToNext())
            }
        }
        return JSONObject().put("offset", offset).put("total", total).put("items", items)
    }
}
