package com.plyg.airlink

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.OpenableColumns
import java.io.File
import java.io.FileOutputStream
import java.util.concurrent.ConcurrentHashMap

/**
 * Copies shared content (content:// or file://) into the cache, as files the core can send, and
 * remembers where each copy came from: once sent, the Files tab records the original (its URI and
 * name) and the copy goes.
 */
object Staging {
    private class Origin(val uri: String, val name: String)
    private val origins = ConcurrentHashMap<String, Origin>()
    private const val DIR = "airlink_send"

    /** Blocking: call off the main thread. Returns the copies that could be read. */
    @JvmStatic
    fun copy(context: Context, uris: List<Uri>): List<String> {
        val paths = mutableListOf<String>()
        val staging = File(File(context.cacheDir, DIR), System.nanoTime().toString())
        for ((index, uri) in uris.withIndex()) {
            if (isTree(uri)) {
                copyTree(context, uri, File(staging, index.toString()))?.let(paths::add)
                continue
            }
            val name = displayName(context, uri)
            val destination = File(File(staging, index.toString()), name)
            destination.parentFile?.mkdirs()
            if (copyOne(context, uri, destination, name)) paths.add(destination.absolutePath)
        }
        return paths
    }

    private fun copyOne(context: Context, uri: Uri, destination: File, name: String): Boolean = try {
        context.contentResolver.openInputStream(uri)?.use { input ->
            FileOutputStream(destination).use { output -> input.copyTo(output, 256 * 1024) }
            origins[destination.absolutePath] = Origin(uri.toString(), name)
            true
        } ?: false
    } catch (_: Exception) {
        destination.delete()
        false
    }

    private fun isTree(uri: Uri): Boolean = try {
        DocumentsContract.isTreeUri(uri)
    } catch (_: Exception) { false }

    /** A folder (a tree URI the caller granted): copied with its structure under `into`; the
     *  copied folder's path, or null if nothing in it could be read. Each file remembers its own
     *  document as its original. Empty folders are not kept (the core sends files). */
    private fun copyTree(context: Context, tree: Uri, into: File): String? {
        val rootId = try { DocumentsContract.getTreeDocumentId(tree) } catch (_: Exception) { return null }
        val rootName = documentName(context, DocumentsContract.buildDocumentUriUsingTree(tree, rootId)) ?: "folder"
        val root = File(into, rootName)
        var any = false
        fun walk(documentId: String, dir: File, rel: String) {
            val children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, documentId)
            val rows = mutableListOf<Triple<String, String, String>>()  // id, name, mime
            try {
                context.contentResolver.query(children, arrayOf(DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                    DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE),
                    null, null, null)?.use { c ->
                    while (c.moveToNext()) {
                        val id = c.getString(0)
                        val name = c.getString(1)
                        if (id != null && !name.isNullOrEmpty()) rows.add(Triple(id, name.replace('/', '_'), c.getString(2).orEmpty()))
                    }
                }
            } catch (_: Exception) { return }
            for ((id, name, mime) in rows) {
                if (name == "." || name == "..") continue
                if (mime == DocumentsContract.Document.MIME_TYPE_DIR) {
                    walk(id, File(dir, name), "$rel/$name")
                } else {
                    val destination = File(dir, name)
                    destination.parentFile?.mkdirs()
                    if (copyOne(context, DocumentsContract.buildDocumentUriUsingTree(tree, id), destination, "$rel/$name")) any = true
                }
            }
        }
        walk(rootId, root, rootName)
        return if (any) root.absolutePath else { root.deleteRecursively(); null }
    }

    private fun documentName(context: Context, uri: Uri): String? = try {
        context.contentResolver.query(uri, arrayOf(DocumentsContract.Document.COLUMN_DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) c.getString(0)?.takeIf { it.isNotEmpty() }?.replace('/', '_') else null
        }
    } catch (_: Exception) { null }

    /** "uri\nname" of a copy's original, or "" if it isn't one. */
    @JvmStatic
    fun originOf(path: String): String = origins[path]?.let { "${it.uri}\n${it.name}" }.orEmpty()

    /** A copy that was sent: gone, with its folders. */
    @JvmStatic
    fun release(path: String) {
        val file = File(path)
        val root = AirLinkService.appContext?.let { File(it.cacheDir, DIR) } ?: return
        if (!file.absolutePath.startsWith(root.absolutePath + "/")) return origins.remove(path).let { }
        if (file.isDirectory) {  // a copied folder that could not be sent
            origins.keys.removeIf { it.startsWith(file.absolutePath + "/") }
            file.deleteRecursively()
        } else {
            origins.remove(path)
            file.delete()
        }
        var dir = file.parentFile
        while (dir != null && dir != root && (dir.list()?.isEmpty() == true)) {
            dir.delete()
            dir = dir.parentFile
        }
    }

    /** Copies left behind (a send that failed, or the app stopped first), at the service's start:
     *  those older than ten minutes (no send is still reading them). */
    @JvmStatic
    fun cleanOld(context: Context) {
        val root = File(context.cacheDir, DIR)
        val cutoff = System.currentTimeMillis() - 10L * 60 * 1000
        root.listFiles()?.forEach { if (it.lastModified() < cutoff) it.deleteRecursively() }
    }

    private fun displayName(context: Context, uri: Uri): String {
        try {
            context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { cursor ->
                if (cursor.moveToFirst()) cursor.getString(0)?.takeIf { it.isNotEmpty() }?.let { return it.replace('/', '_') }
            }
        } catch (_: Exception) { }
        return (uri.lastPathSegment ?: "file").replace('/', '_')
    }
}
