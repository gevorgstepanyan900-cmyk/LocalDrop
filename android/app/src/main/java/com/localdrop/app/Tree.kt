package com.localdrop.app

import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.io.InputStream
import java.io.OutputStream

// ====================================================================== what is sent
/** A file or a folder that can be sent (java.io.File for tests, Storage Access Framework documents on Android). */
interface SrcNode {
    val name: String
    val isDir: Boolean
    val size: Long
    val mtimeMs: Long
    fun children(): List<SrcNode>
    fun open(): InputStream?
}

class SendPlan(
    val entries: List<Entry>, val nodes: List<SrcNode?>,
    val totalBytes: Long, val fileCount: Int, val skipped: Int,
)

/** Chosen files / folders -> manifest. Top-level names are made unique, items the receiver would refuse are skipped. */
fun buildPlan(roots: List<SrcNode>): SendPlan {
    val entries = ArrayList<Entry>()
    val nodes = ArrayList<SrcNode?>()
    val usedTop = HashSet<String>()
    var total = 0L
    var files = 0
    var skipped = 0

    fun uniqueTop(name: String): String {
        var c = name
        var n = 1
        while (usedTop.contains(c) && n < 100000) c = "$name (${n++})"
        usedTop.add(c)
        return c
    }

    fun walk(dir: SrcNode, wire: String, depth: Int) {
        val kids = try { dir.children() } catch (e: Exception) { skipped++; return }
        for (k in kids) {
            val path = wire + "/" + k.name
            if (path.toByteArray(Charsets.UTF_8).size > 1000 || depth + 1 > 60 || entries.size >= Proto.MAX_ENTRIES ||
                k.name.isEmpty() || k.name.contains('/')
            ) {
                skipped++
                continue
            }
            if (k.isDir) {
                entries.add(Entry(true, path, 0, 0)); nodes.add(null)
                walk(k, path, depth + 1)
            } else if (k.size >= 0) {
                entries.add(Entry(false, path, k.size, k.mtimeMs)); nodes.add(k)
                total += k.size; files++
            } else {
                skipped++  // unknown size (e.g. a cloud-only file)
            }
        }
    }

    for (r in roots) {
        if (r.name.isEmpty() || r.name.contains('/') || entries.size >= Proto.MAX_ENTRIES) { skipped++; continue }
        val top = uniqueTop(r.name)
        if (r.isDir) {
            entries.add(Entry(true, top, 0, 0)); nodes.add(null)
            walk(r, top, 1)
        } else if (r.size >= 0) {
            entries.add(Entry(false, top, r.size, r.mtimeMs)); nodes.add(r)
            total += r.size; files++
        } else {
            skipped++
        }
    }
    return SendPlan(entries, nodes, total, files, skipped)
}

class PlanSource(private val plan: SendPlan) : FileSource {
    override fun open(index: Int): InputStream? = plan.nodes.getOrNull(index)?.open()
}

class JavaFileNode(private val f: File) : SrcNode {
    override val name: String get() = f.name
    override val isDir: Boolean get() = f.isDirectory
    override val size: Long get() = if (f.isFile) f.length() else 0
    override val mtimeMs: Long get() = f.lastModified()
    override fun children(): List<SrcNode> =
        (f.listFiles() ?: emptyArray()).filter { !isSymlink(it) }.sortedBy { it.name }.map { JavaFileNode(it) }

    // (no java.nio here: it needs Android 8; a link is a file whose real path is somewhere else)
    private fun isSymlink(x: File): Boolean {
        val parent = x.parentFile ?: return false
        return try { x.canonicalPath != File(parent.canonicalFile, x.name).path } catch (e: Exception) { true }
    }
    override fun open(): InputStream? = try { FileInputStream(f) } catch (e: Exception) { null }
}

// ====================================================================== where it is saved
class NewFile(val out: OutputStream, val delete: () -> Unit, val setMtime: (Long) -> Unit)

/** One folder tree (java.io.File for tests / fallback, SAF documents on Android). D = a folder handle. */
interface DirOps<D> {
    fun root(): D?
    fun listNames(dir: D): Set<String>
    fun createDir(parent: D, name: String): D?
    fun createFile(parent: D, name: String): NewFile?
}

/** Same behaviour as the C++ DiskSink: names made safe, nothing overwritten ("name (1).ext", "Folder (1)"). */
class TreeSink<D : Any>(private val ops: DirOps<D>) : FileSink {
    private class Dir<D>(val handle: D, val names: MutableSet<String>)

    private var rootDir: Dir<D>? = null
    private val top = HashMap<String, String>()   // first path component -> the unique name it was given
    private val dirs = HashMap<String, Dir<D>>()  // folders made so far, by their path of final names

    private fun root(): Dir<D>? {
        if (rootDir == null) {
            val h = ops.root() ?: return null
            rootDir = Dir(h, ops.listNames(h).toMutableSet())
        }
        return rootDir
    }

    private fun unique(used: Set<String>, wanted: String, isFile: Boolean): String {
        if (!used.contains(wanted)) return wanted
        val dot = if (isFile) wanted.lastIndexOf('.') else -1
        val stem = if (dot > 0) wanted.substring(0, dot) else wanted
        val ext = if (dot > 0) wanted.substring(dot) else ""
        for (n in 1 until 100000) {
            val c = "$stem ($n)$ext"
            if (!used.contains(c)) return c
        }
        return wanted
    }

    /** The folder made of the first `count` components (created where missing); the first one is mapped to its unique name. */
    private fun ensureDir(comps: List<String>, count: Int): Dir<D>? {
        var cur = root() ?: return null
        var key = ""
        for (i in 0 until count) {
            val name: String
            if (i == 0) {
                var mapped = top[comps[0]]
                if (mapped == null) {
                    mapped = unique(cur.names, comps[0], false)
                    cur.names.add(mapped)
                    top[comps[0]] = mapped
                }
                name = mapped
            } else {
                name = comps[i]
            }
            key += "/$name"
            val known = dirs[key]
            if (known != null) { cur = known; continue }
            val handle = ops.createDir(cur.handle, name) ?: return null
            if (i > 0) cur.names.add(name)
            val d = Dir(handle, HashSet<String>())
            dirs[key] = d
            cur = d
        }
        return cur
    }

    override fun makeDir(wirePath: String): Boolean {
        val comps = safePath(wirePath) ?: return false
        return ensureDir(comps, comps.size) != null
    }

    override fun createFile(wirePath: String): SinkFile? {
        val comps = safePath(wirePath) ?: return null
        val parent: Dir<D>
        val finalName: String
        if (comps.size == 1) {
            parent = root() ?: return null
            val mapped = top[comps[0]]
            if (mapped == null) {  // first time: unique against what exists
                finalName = unique(parent.names, comps[0], true)
                top[comps[0]] = finalName
            } else {               // the same name again: never overwrite
                finalName = unique(parent.names, mapped, true)
            }
        } else {
            parent = ensureDir(comps, comps.size - 1) ?: return null
            finalName = unique(parent.names, comps.last(), true)
        }
        parent.names.add(finalName)
        val nf = ops.createFile(parent.handle, finalName) ?: return null
        return object : SinkFile {
            override fun write(buf: ByteArray, off: Int, len: Int) = nf.out.write(buf, off, len)
            override fun finish(mtimeMs: Long): Boolean {
                return try {
                    nf.out.close()
                    if (mtimeMs > 0) nf.setMtime(mtimeMs)
                    true
                } catch (e: Exception) {
                    false
                }
            }
            override fun discard() {
                try { nf.out.close() } catch (_: Exception) {}
                try { nf.delete() } catch (_: Exception) {}
            }
        }
    }
}

class JavaDirOps(private val rootDir: File) : DirOps<File> {
    override fun root(): File? { rootDir.mkdirs(); return if (rootDir.isDirectory) rootDir else null }
    override fun listNames(dir: File): Set<String> = (dir.list() ?: emptyArray()).toSet()
    override fun createDir(parent: File, name: String): File? { val d = File(parent, name); return if (d.isDirectory || d.mkdir()) d else null }
    override fun createFile(parent: File, name: String): NewFile? {
        val f = File(parent, name)
        return try {
            NewFile(FileOutputStream(f), { f.delete() }, { f.setLastModified(it) })
        } catch (e: Exception) { null }
    }
}
