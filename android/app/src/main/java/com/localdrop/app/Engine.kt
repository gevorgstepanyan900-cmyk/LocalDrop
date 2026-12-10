package com.localdrop.app

import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.EOFException
import java.io.IOException
import java.io.InputStream
import java.util.zip.CRC32

/** The transfer engine: platform independent (streams in, streams out), the same flow as the C++ engine. */
interface FileSource {
    /** Opens the content of the entry with this index (null = cannot be read). */
    fun open(index: Int): InputStream?
}

interface SinkFile {
    fun write(buf: ByteArray, off: Int, len: Int)
    fun finish(mtimeMs: Long): Boolean
    fun discard()
}

interface FileSink {
    fun makeDir(wirePath: String): Boolean
    fun createFile(wirePath: String): SinkFile?
}

interface ProgressListener {
    fun onProgress(done: Long, total: Long, current: String)
    fun cancelled(): Boolean
}

enum class Result { OK, REJECTED, CANCELLED, IO_ERROR, PROTOCOL_ERROR, CHECKSUM_ERROR }

/** Extra results of a send: who answered and why a transfer was rejected. */
class SendInfo {
    var peer: DeviceInfo? = null
    var rejectReason: Int = -1
}

object Engine {
    fun sendMessage(out: DataOutputStream, type: Int, payload: ByteArray) {
        out.writeByte(type)
        out.writeInt(payload.size)
        out.write(payload)
        out.flush()
    }

    /** Returns null when the stream ended or the message is too big. */
    fun recvMessage(inp: DataInputStream): Pair<Int, ByteArray>? {
        val type = inp.readUnsignedByte()
        val len = inp.readInt()
        if (len < 0 || len > Proto.MAX_CONTROL) return null
        val out = java.io.ByteArrayOutputStream(minOf(len, 1 shl 16))
        val buf = ByteArray(minOf(len, 1 shl 20).coerceAtLeast(1))
        var left = len
        while (left > 0) {  // in steps: a lying peer cannot make us allocate 128 MiB at once
            val n = inp.read(buf, 0, minOf(buf.size, left))
            if (n < 0) throw EOFException()
            out.write(buf, 0, n)
            left -= n
        }
        return Pair(type, out.toByteArray())
    }

    fun sendTransfer(
        inp: DataInputStream, out: DataOutputStream, self: DeviceInfo, entries: List<Entry>,
        src: FileSource, pr: ProgressListener, info: SendInfo? = null,
    ): Result {
        try {
            sendMessage(out, Proto.M_HELLO, encodeHello(self))
            val ack = recvMessage(inp) ?: return Result.PROTOCOL_ERROR
            val peer = if (ack.first == Proto.M_HELLO_ACK) decodeHello(ack.second) else null
            if (peer == null) return Result.PROTOCOL_ERROR
            info?.peer = peer

            val tid = System.nanoTime() * -0x61c8864680b583ebL xor System.identityHashCode(entries).toLong()
            var total = 0L
            for (e in entries) if (!e.isDir) total += e.size
            sendMessage(out, Proto.M_OFFER, encodeOffer(tid, entries))
            val ans = recvMessage(inp) ?: return Result.PROTOCOL_ERROR
            if (ans.first == Proto.M_REJECT) {
                val r = Rd(ans.second)
                r.u64()
                info?.rejectReason = r.u8()
                return Result.REJECTED
            }
            if (ans.first != Proto.M_ACCEPT || ans.second.size != 8 || Rd(ans.second).u64() != tid) return Result.PROTOCOL_ERROR

            val buf = ByteArray(Proto.CHUNK)
            var done = 0L
            for (i in entries.indices) {
                val e = entries[i]
                if (e.isDir) continue
                val rd = src.open(i) ?: return Result.IO_ERROR
                rd.use {
                    var remaining = e.size
                    val crc = CRC32()
                    pr.onProgress(done, total, e.path)
                    while (remaining > 0) {
                        if (pr.cancelled()) return Result.CANCELLED
                        val want = minOf(buf.size.toLong(), remaining).toInt()
                        val n = rd.read(buf, 0, want)
                        if (n <= 0) return Result.IO_ERROR  // the file became shorter while it was sent
                        crc.update(buf, 0, n)
                        out.write(buf, 0, n)
                        remaining -= n
                        done += n
                        pr.onProgress(done, total, e.path)
                    }
                    out.writeInt(crc.value.toInt())
                }
            }
            out.flush()
            pr.onProgress(done, total, "")

            val fin = recvMessage(inp) ?: return Result.PROTOCOL_ERROR
            if (fin.first != Proto.M_DONE || fin.second.size != 21) return Result.PROTOCOL_ERROR
            val r = Rd(fin.second)
            r.u64()
            return when (r.u8()) {
                Proto.D_OK -> Result.OK
                Proto.D_IO_ERROR -> Result.IO_ERROR
                Proto.D_CHECKSUM -> Result.CHECKSUM_ERROR
                else -> Result.PROTOCOL_ERROR
            }
        } catch (e: IOException) {
            return Result.IO_ERROR
        }
    }

    private fun sendDone(out: DataOutputStream, tid: Long, status: Int, files: Int, bytes: Long) {
        try {
            val w = Wr()
            w.u64(tid); w.u8(status); w.u32(files.toLong()); w.u64(bytes)
            sendMessage(out, Proto.M_DONE, w.bytes())
        } catch (_: IOException) {
        }
    }

    private fun sendReject(out: DataOutputStream, tid: Long, reason: Int) {
        try {
            val w = Wr()
            w.u64(tid); w.u8(reason)
            sendMessage(out, Proto.M_REJECT, w.bytes())
        } catch (_: IOException) {
        }
    }

    /** Answers HELLO, reads the OFFER, asks `ask`, receives everything, answers DONE. */
    fun receiveTransfer(
        inp: DataInputStream, out: DataOutputStream, self: DeviceInfo, ask: (Incoming) -> Boolean,
        sink: FileSink, pr: ProgressListener, infoOut: Array<Incoming?>? = null,
        first: Pair<Int, ByteArray>? = null,   // the first message, when the caller has already read it
    ): Result {
        var current: SinkFile? = null
        try {
            val hello = first ?: recvMessage(inp) ?: return Result.PROTOCOL_ERROR
            val peer = if (hello.first == Proto.M_HELLO) decodeHello(hello.second) else null
            if (peer == null) return Result.PROTOCOL_ERROR
            sendMessage(out, Proto.M_HELLO_ACK, encodeHello(self))

            val of = recvMessage(inp) ?: return Result.PROTOCOL_ERROR
            if (of.first != Proto.M_OFFER) return Result.PROTOCOL_ERROR
            val offer = decodeOffer(of.second)
            if (offer == null) {
                sendReject(out, 0, Proto.R_BAD_REQUEST)
                return Result.PROTOCOL_ERROR
            }
            val incoming = Incoming(peer, offer.entries, offer.totalBytes, offer.transferId)
            infoOut?.set(0, incoming)
            if (!ask(incoming)) {
                sendReject(out, incoming.transferId, Proto.R_DECLINED)
                return Result.REJECTED
            }
            run {
                val w = Wr()
                w.u64(incoming.transferId)
                sendMessage(out, Proto.M_ACCEPT, w.bytes())
            }

            val buf = ByteArray(Proto.CHUNK)
            var done = 0L
            var files = 0
            for (e in incoming.entries) {
                if (e.isDir) {
                    if (!sink.makeDir(e.path)) {
                        sendDone(out, incoming.transferId, Proto.D_IO_ERROR, files, done)
                        return Result.IO_ERROR
                    }
                    continue
                }
                val f = sink.createFile(e.path)
                if (f == null) {
                    sendDone(out, incoming.transferId, Proto.D_IO_ERROR, files, done)
                    return Result.IO_ERROR
                }
                current = f
                var remaining = e.size
                val crc = CRC32()
                pr.onProgress(done, incoming.totalBytes, e.path)
                while (remaining > 0) {
                    if (pr.cancelled()) {
                        f.discard(); current = null
                        return Result.CANCELLED
                    }
                    val n = minOf(buf.size.toLong(), remaining).toInt()
                    inp.readFully(buf, 0, n)
                    crc.update(buf, 0, n)
                    try {
                        f.write(buf, 0, n)
                    } catch (io: IOException) {
                        f.discard(); current = null
                        sendDone(out, incoming.transferId, Proto.D_IO_ERROR, files, done)
                        return Result.IO_ERROR
                    }
                    remaining -= n
                    done += n
                    pr.onProgress(done, incoming.totalBytes, e.path)
                }
                val tail = inp.readInt().toLong() and 0xFFFFFFFFL
                if (tail != crc.value) {
                    f.discard(); current = null
                    sendDone(out, incoming.transferId, Proto.D_CHECKSUM, files, done)
                    return Result.CHECKSUM_ERROR
                }
                if (!f.finish(e.mtimeMs)) {
                    current = null
                    sendDone(out, incoming.transferId, Proto.D_IO_ERROR, files, done)
                    return Result.IO_ERROR
                }
                current = null
                files++
            }
            pr.onProgress(done, incoming.totalBytes, "")
            sendDone(out, incoming.transferId, Proto.D_OK, files, done)
            return Result.OK
        } catch (e: IOException) {
            try { current?.discard() } catch (_: Exception) {}  // a half-written file is removed
            return Result.IO_ERROR
        }
    }
}
