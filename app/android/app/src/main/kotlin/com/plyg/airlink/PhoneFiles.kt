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

    private fun jpeg(bitmap: Bitmap): String {
        val scaled = if (bitmap.width > THUMB || bitmap.height > THUMB) {
            val f = THUMB.toFloat() / maxOf(bitmap.width, bitmap.height)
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
            MediaStore.Files.FileColumns.DATE_MODIFIED, "datetaken", "duration", "bucket_display_name")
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
                        .put("duration", c.getLong(7)).put("album", c.getString(8).orEmpty()))
                } while (items.length() < PAGE && c.moveToNext())
            }
        }
        return JSONObject().put("offset", offset).put("total", total).put("items", items)
    }
}
