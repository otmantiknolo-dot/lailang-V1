package com.lailang.laidroid

import android.content.ContentProvider
import android.content.ContentValues
import android.content.Context
import android.database.Cursor
import android.net.Uri
import android.os.ParcelFileDescriptor
import android.provider.DocumentsContract
import android.provider.OpenableColumns
import java.io.File

/** Minimal SAF document wrapper (zero-dependency replacement for DocumentFile). */
class DocFile(private val ctx: Context, val uri: Uri, private val docId: String) {
    val name: String? get() = forcedName ?: query(DocumentsContract.Document.COLUMN_DISPLAY_NAME)
    val isDirectory: Boolean
        get() = query(DocumentsContract.Document.COLUMN_MIME_TYPE) ==
                DocumentsContract.Document.MIME_TYPE_DIR

    private fun query(col: String): String? = try {
        ctx.contentResolver.query(uri, arrayOf(col), null, null, null)?.use {
            if (it.moveToFirst()) it.getString(0) else null
        }
    } catch (e: Exception) { null }

    fun listFiles(): Array<DocFile> {
        val childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(uri, docId)
        val out = mutableListOf<DocFile>()
        try {
            ctx.contentResolver.query(childrenUri,
                arrayOf(DocumentsContract.Document.COLUMN_DOCUMENT_ID), null, null, null)?.use { c ->
                while (c.moveToNext()) {
                    val id = c.getString(0)
                    out.add(DocFile(ctx, DocumentsContract.buildDocumentUriUsingTree(uri, id), id))
                }
            }
        } catch (e: Exception) { }
        return out.toTypedArray()
    }

    fun createFile(mime: String, displayName: String): DocFile? = try {
        val u = DocumentsContract.createDocument(ctx.contentResolver, uri, mime, displayName)
        u?.let { DocFile(ctx, it, DocumentsContract.getDocumentId(it)) }
    } catch (e: Exception) { null }

    fun createDirectory(displayName: String): DocFile? =
        createFile(DocumentsContract.Document.MIME_TYPE_DIR, displayName)

    fun renameTo(newName: String): Boolean = try {
        DocumentsContract.renameDocument(ctx.contentResolver, uri, newName) != null
    } catch (e: Exception) { false }

    fun delete(): Boolean = try {
        DocumentsContract.deleteDocument(ctx.contentResolver, uri)
    } catch (e: Exception) { false }

    companion object {
        fun tree(ctx: Context, treeUri: Uri): DocFile {
            val id = DocumentsContract.getTreeDocumentId(treeUri)
            return DocFile(ctx, DocumentsContract.buildDocumentUriUsingTree(treeUri, id), id)
        }
        fun single(ctx: Context, uri: Uri): DocFile {
            var name: String? = null
            try {
                ctx.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use {
                    if (it.moveToFirst()) name = it.getString(0)
                }
            } catch (e: Exception) { }
            return DocFile(ctx, uri, "").also { it.forcedName = name }
        }
    }
    var forcedName: String? = null
}

/** Serves exported project ZIPs from cacheDir for sharing. */
class ZipProvider : ContentProvider() {
    override fun onCreate() = true
    override fun openFile(uri: Uri, mode: String): ParcelFileDescriptor? {
        val f = File(context!!.cacheDir, uri.lastPathSegment ?: return null)
        return if (f.exists()) ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY) else null
    }
    override fun query(uri: Uri, p: Array<out String>?, s: String?, a: Array<out String>?, o: String?): Cursor? = null
    override fun getType(uri: Uri) = "application/zip"
    override fun insert(uri: Uri, values: ContentValues?): Uri? = null
    override fun delete(uri: Uri, s: String?, a: Array<out String>?) = 0
    override fun update(uri: Uri, v: ContentValues?, s: String?, a: Array<out String>?) = 0
}
