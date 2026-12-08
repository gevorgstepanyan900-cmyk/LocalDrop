package com.localdrop.app

import android.content.ContentResolver
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import android.provider.OpenableColumns
import android.webkit.MimeTypeMap
import java.io.InputStream

/**
 * Files and folders through the Storage Access Framework: works on Android 5 ... 15 with no storage permission.
 * A SrcNode is a picked file, a picked folder (tree) or a child of a folder.
 */
class SafNode private constructor(
    private val resolver: ContentResolver,
    private val uri: Uri,
    override val name: String,
    override val isDir: Boolean,
    override val size: Long,
    override val mtimeMs: Long,
    private val tree: Uri?,
    private val docId: String?,
) : SrcNode {

    override fun children(): List<SrcNode> {
        if (!isDir || tree == null || docId == null) return emptyList()
        val out = ArrayList<SrcNode>()
        val kids = DocumentsContract.buildChildDocumentsUriUsingTree(tree, docId)
        val cols = arrayOf(Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED)
        resolver.query(kids, cols, null, null, null)?.use { c ->
            while (c.moveToNext()) {
                val id = c.getString(0) ?: continue
                val nm = c.getString(1) ?: continue
                val dir = c.getString(2) == Document.MIME_TYPE_DIR
                val sz = if (c.isNull(3)) -1L else c.getLong(3)
                val mt = if (c.isNull(4)) 0L else c.getLong(4)
                out.add(SafNode(resolver, DocumentsContract.buildDocumentUriUsingTree(tree, id), nm, dir, if (dir) 0 else sz, mt, tree, id))
            }
        }
        out.sortBy { it.name }
        return out
    }

    override fun open(): InputStream? = try { resolver.openInputStream(uri) } catch (e: Exception) { null }

    companion object {
        /** One picked file (ACTION_OPEN_DOCUMENT or a shared stream). */
        fun file(resolver: ContentResolver, uri: Uri): SafNode? {
            var name: String? = null
            var size = -1L
            var mtime = 0L
            try {
                resolver.query(uri, null, null, null, null)?.use { c ->
                    if (c.moveToFirst()) {
                        val ni = c.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                        val si = c.getColumnIndex(OpenableColumns.SIZE)
                        val mi = c.getColumnIndex(Document.COLUMN_LAST_MODIFIED)
                        if (ni >= 0 && !c.isNull(ni)) name = c.getString(ni)
                        if (si >= 0 && !c.isNull(si)) size = c.getLong(si)
                        if (mi >= 0 && !c.isNull(mi)) mtime = c.getLong(mi)
                    }
                }
            } catch (_: Exception) {}
            if (size < 0) {
                try { resolver.openAssetFileDescriptor(uri, "r")?.use { size = it.length } } catch (_: Exception) {}
            }
            if (size < 0) return null  // unknown size: cannot be announced
            val n = name ?: uri.lastPathSegment?.substringAfterLast('/') ?: return null
            return SafNode(resolver, uri, n, false, size, mtime, null, null)
        }

        /** A folder chosen with ACTION_OPEN_DOCUMENT_TREE. */
        fun tree(resolver: ContentResolver, treeUri: Uri): SafNode? {
            return try {
                val id = DocumentsContract.getTreeDocumentId(treeUri)
                val docUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, id)
                var name: String? = null
                resolver.query(docUri, arrayOf(Document.COLUMN_DISPLAY_NAME), null, null, null)?.use { c ->
                    if (c.moveToFirst()) name = c.getString(0)
                }
                SafNode(resolver, docUri, name ?: id.substringAfterLast(':').substringAfterLast('/').ifEmpty { "Folder" }, true, 0, 0, treeUri, id)
            } catch (e: Exception) {
                null
            }
        }
    }
}

/** Saving into the folder the user chose (a SAF tree). D = the document Uri of a folder. */
class SafDirOps(private val resolver: ContentResolver, private val tree: Uri) : DirOps<Uri> {
    override fun root(): Uri? = try {
        DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree))
    } catch (e: Exception) { null }

    override fun listNames(dir: Uri): Set<String> {
        val out = HashSet<String>()
        try {
            val kids = DocumentsContract.buildChildDocumentsUriUsingTree(tree, DocumentsContract.getDocumentId(dir))
            resolver.query(kids, arrayOf(Document.COLUMN_DISPLAY_NAME), null, null, null)?.use { c ->
                while (c.moveToNext()) c.getString(0)?.let { out.add(it) }
            }
        } catch (_: Exception) {}
        return out
    }

    override fun createDir(parent: Uri, name: String): Uri? = try {
        DocumentsContract.createDocument(resolver, parent, Document.MIME_TYPE_DIR, name)
    } catch (e: Exception) { null }

    override fun createFile(parent: Uri, name: String): NewFile? {
        return try {
            val ext = name.substringAfterLast('.', "").lowercase()
            // the mime type of the file's own extension: the provider then keeps the name as it is
            val mime = MimeTypeMap.getSingleton().getMimeTypeFromExtension(ext) ?: "application/octet-stream"
            val uri = DocumentsContract.createDocument(resolver, parent, mime, name) ?: return null
            val out = resolver.openOutputStream(uri, "w") ?: return null
            NewFile(out, { try { DocumentsContract.deleteDocument(resolver, uri) } catch (_: Exception) {} }, { /* SAF cannot set the date */ })
        } catch (e: Exception) {
            null
        }
    }
}
