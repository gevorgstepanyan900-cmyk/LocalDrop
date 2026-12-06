package com.localdrop.app

import java.io.File
import java.net.ServerSocket
import kotlin.system.exitProcess

/** Command line used by tools/interop_test.sh: the Kotlin engine talking to the C++ engine over real TCP. */
object Interop {
    private val me = DeviceInfo(ByteArray(16) { (0xA0 + it).toByte() }, "kotlin-peer", 'A')

    private class Prog : ProgressListener {
        var done = 0L
        override fun onProgress(done: Long, total: Long, current: String) { this.done = done }
        override fun cancelled() = false
    }

    @JvmStatic
    fun main(args: Array<String>) {
        if (args.size >= 3 && args[0] == "recv") {
            val server = ServerSocket(args[1].toInt())
            println("LISTENING"); System.out.flush()
            server.soTimeout = 60000
            val s = server.accept(); s.soTimeout = 30000
            val pr = Prog()
            val accept = !(args.size >= 4 && args[3] == "decline")
            val r = Engine.receiveTransfer(
                s.getInputStream().let { java.io.DataInputStream(it.buffered(Proto.CHUNK)) },
                java.io.DataOutputStream(s.getOutputStream().buffered(Proto.CHUNK)), me,
                { i -> println("OFFER from=${i.peer.name} files=${i.fileCount} bytes=${i.totalBytes}"); accept },
                TreeSink(JavaDirOps(File(args[2]))), pr,
            )
            println("RESULT $r bytes=${pr.done}")
            exitProcess(if (r == Result.OK) 0 else 1)
        }
        if (args.size >= 4 && args[0] == "send") {
            val s = java.net.Socket(args[1], args[2].toInt()); s.soTimeout = 30000
            val plan = buildPlan(args.drop(3).map { JavaFileNode(File(it)) })
            val pr = Prog(); val info = SendInfo()
            val r = Engine.sendTransfer(
                java.io.DataInputStream(s.getInputStream().buffered(Proto.CHUNK)),
                java.io.DataOutputStream(s.getOutputStream().buffered(Proto.CHUNK)), me, plan.entries, PlanSource(plan), pr, info,
            )
            println("RESULT $r bytes=${pr.done} peer=${info.peer?.name}")
            exitProcess(if (r == Result.OK) 0 else 1)
        }
        System.err.println("usage: Interop recv <port> <dir> [decline] | send <host> <port> <path>...")
        exitProcess(64)
    }
}
