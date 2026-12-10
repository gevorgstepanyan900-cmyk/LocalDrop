package com.localdrop.app

import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.ConcurrentHashMap

/**
 * "Connect back": when this device (the sender) cannot open a connection to the receiver, it asks the receiver to open
 * one to us instead. Any connection works in both directions, and it is usually the receiver's outgoing connection that
 * is allowed by firewalls and routers. The server thread that gets such a connection hands it over here.
 */
class PullBroker {
    class Waiter {
        private val state = AtomicInteger(WAITING)
        private val latch = CountDownLatch(1)
        @Volatile var conn: Conn? = null

        /** Waits up to `ms` for the connection (null = not yet). */
        fun await(ms: Long): Conn? {
            latch.await(ms, TimeUnit.MILLISECONDS)
            return conn
        }

        internal fun deliver(c: Conn): Boolean {
            if (!state.compareAndSet(WAITING, DELIVERED)) return false
            conn = c
            latch.countDown()
            return true
        }

        /** Stops waiting. A connection that arrived at the same moment is returned (never lost). */
        fun finish(): Conn? {
            if (state.compareAndSet(WAITING, CANCELLED)) return null
            latch.await(1, TimeUnit.SECONDS)
            return conn
        }
    }

    private val waiting = ConcurrentHashMap<Long, Waiter>()

    fun register(token: Long): Waiter = Waiter().also { waiting[token] = it }

    fun unregister(token: Long) { waiting.remove(token) }

    /** A connection announced itself with this token. False = nobody waits for it (it must be closed). */
    fun offer(token: Long, conn: Conn): Boolean {
        val w = waiting.remove(token) ?: return false
        return w.deliver(conn)
    }

    private companion object {
        const val WAITING = 0
        const val DELIVERED = 1
        const val CANCELLED = 2
    }
}
