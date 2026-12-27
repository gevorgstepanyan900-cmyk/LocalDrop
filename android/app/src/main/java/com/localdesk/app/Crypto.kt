package com.localdesk.app

import java.security.MessageDigest
import java.security.SecureRandom
import javax.crypto.Cipher
import javax.crypto.Mac
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.SecretKeySpec

/** SHA-256 / HMAC / HKDF / AES-GCM from the Java platform (fast, hardware accelerated), X25519 written here (Android < 13 has none). */
object Crypto {
    private val rnd = SecureRandom()

    fun random(n: Int): ByteArray = ByteArray(n).also { rnd.nextBytes(it) }

    fun sha256(vararg parts: ByteArray): ByteArray {
        val md = MessageDigest.getInstance("SHA-256")
        for (p in parts) md.update(p)
        return md.digest()
    }

    fun hmacSha256(key: ByteArray, data: ByteArray): ByteArray {
        val mac = Mac.getInstance("HmacSHA256")
        mac.init(SecretKeySpec(if (key.isEmpty()) ByteArray(1) else key, "HmacSHA256"))  // (an empty key and a single zero byte are the same HMAC key)
        return mac.doFinal(data)
    }

    fun hkdfExtract(salt: ByteArray, ikm: ByteArray): ByteArray = hmacSha256(if (salt.isEmpty()) ByteArray(32) else salt, ikm)

    fun hkdfExpand(prk: ByteArray, info: ByteArray, len: Int): ByteArray {
        val out = ByteArray(len)
        var t = ByteArray(0)
        var done = 0
        var counter = 1
        while (done < len) {
            t = hmacSha256(prk, t + info + byteArrayOf(counter++.toByte()))
            val take = minOf(32, len - done)
            System.arraycopy(t, 0, out, done, take)
            done += take
        }
        return out
    }

    // ------------------------------------------------------------------ X25519 (TweetNaCl style, 16 limbs of 16 bits)
    private fun car(o: LongArray) {
        for (i in 0 until 16) {
            o[i] += 1L shl 16
            val c = o[i] shr 16
            o[(i + 1) * (if (i < 15) 1 else 0)] += c - 1 + 37 * (c - 1) * (if (i == 15) 1 else 0)
            o[i] -= c shl 16
        }
    }

    private fun sel(p: LongArray, q: LongArray, b: Int) {
        val c = (b - 1).toLong().inv()
        for (i in 0 until 16) {
            val t = c and (p[i] xor q[i])
            p[i] = p[i] xor t
            q[i] = q[i] xor t
        }
    }

    private fun pack(o: ByteArray, n: LongArray) {
        val m = LongArray(16)
        val t = n.copyOf(16)
        car(t); car(t); car(t)
        for (j in 0 until 2) {
            m[0] = t[0] - 0xffed
            for (i in 1 until 15) {
                m[i] = t[i] - 0xffff - ((m[i - 1] shr 16) and 1)
                m[i - 1] = m[i - 1] and 0xffff
            }
            m[15] = t[15] - 0x7fff - ((m[14] shr 16) and 1)
            val b = ((m[15] shr 16) and 1).toInt()
            m[14] = m[14] and 0xffff
            sel(t, m, 1 - b)
        }
        for (i in 0 until 16) {
            o[2 * i] = (t[i] and 0xff).toByte()
            o[2 * i + 1] = (t[i] shr 8).toByte()
        }
    }

    private fun unpack(o: LongArray, n: ByteArray) {
        for (i in 0 until 16) o[i] = (n[2 * i].toLong() and 0xff) + ((n[2 * i + 1].toLong() and 0xff) shl 8)
        o[15] = o[15] and 0x7fff
    }

    private fun add(o: LongArray, a: LongArray, b: LongArray) { for (i in 0 until 16) o[i] = a[i] + b[i] }
    private fun sub(o: LongArray, a: LongArray, b: LongArray) { for (i in 0 until 16) o[i] = a[i] - b[i] }

    private fun mul(o: LongArray, a: LongArray, b: LongArray) {
        val t = LongArray(31)
        for (i in 0 until 16) for (j in 0 until 16) t[i + j] += a[i] * b[j]
        for (i in 0 until 15) t[i] += 38 * t[i + 16]
        for (i in 0 until 16) o[i] = t[i]
        car(o); car(o)
    }

    private fun sqr(o: LongArray, a: LongArray) = mul(o, a, a)

    private fun inv(o: LongArray, i: LongArray) {
        val c = i.copyOf(16)
        for (a in 253 downTo 0) {
            sqr(c, c)
            if (a != 2 && a != 4) mul(c, c, i)
        }
        System.arraycopy(c, 0, o, 0, 16)
    }

    private val k121665 = LongArray(16).also { it[0] = 0xDB41; it[1] = 1 }

    /** scalar * point; null when the result is all zero (a bad public key). */
    fun x25519(scalar: ByteArray, point: ByteArray): ByteArray? {
        val z = scalar.copyOf(32)
        z[31] = ((z[31].toInt() and 127) or 64).toByte()
        z[0] = (z[0].toInt() and 248).toByte()
        val x = LongArray(80)
        unpack(x, point)
        val a = LongArray(16); val b = LongArray(16); val c = LongArray(16); val d = LongArray(16)
        val e = LongArray(16); val f = LongArray(16)
        val xp = x.copyOf(16)
        for (i in 0 until 16) b[i] = x[i]
        a[0] = 1; d[0] = 1
        for (i in 254 downTo 0) {
            val r = (z[i shr 3].toInt() shr (i and 7)) and 1
            sel(a, b, r); sel(c, d, r)
            add(e, a, c); sub(a, a, c); add(c, b, d); sub(b, b, d)
            sqr(d, e); sqr(f, a); mul(a, c, a); mul(c, b, e)
            add(e, a, c); sub(a, a, c); sqr(b, a); sub(c, d, f)
            mul(a, c, k121665); add(a, a, d); mul(c, c, a); mul(a, d, f)
            mul(d, b, xp); sqr(b, e)
            sel(a, b, r); sel(c, d, r)
        }
        val inv0 = LongArray(16)
        System.arraycopy(c, 0, inv0, 0, 16)
        inv(inv0, inv0)
        val res = LongArray(16)
        mul(res, a, inv0)
        val out = ByteArray(32)
        pack(out, res)
        return if (out.any { it.toInt() != 0 }) out else null
    }

    fun x25519Public(priv: ByteArray): ByteArray = x25519(priv, ByteArray(32).also { it[0] = 9 })!!

    // ------------------------------------------------------------------ AES-GCM
    /** One direction of the channel: encrypt or decrypt with a fresh nonce for every record. */
    class Gcm(key: ByteArray) {
        private val spec = SecretKeySpec(key, "AES")
        private val cipher = Cipher.getInstance("AES/GCM/NoPadding")

        @Synchronized
        fun encrypt(iv: ByteArray, aad: ByteArray, plain: ByteArray): ByteArray {
            cipher.init(Cipher.ENCRYPT_MODE, spec, GCMParameterSpec(128, iv))
            if (aad.isNotEmpty()) cipher.updateAAD(aad)
            return cipher.doFinal(plain)  // ciphertext || tag
        }

        @Synchronized
        fun decrypt(iv: ByteArray, aad: ByteArray, ctAndTag: ByteArray): ByteArray? = try {
            cipher.init(Cipher.DECRYPT_MODE, spec, GCMParameterSpec(128, iv))
            if (aad.isNotEmpty()) cipher.updateAAD(aad)
            cipher.doFinal(ctAndTag)
        } catch (e: Exception) {
            null
        }
    }

    fun constantTimeEquals(a: ByteArray, b: ByteArray): Boolean = MessageDigest.isEqual(a, b)

    fun toHex(b: ByteArray): String {
        val d = "0123456789abcdef"
        val sb = StringBuilder(b.size * 2)
        for (x in b) { val v = x.toInt() and 0xFF; sb.append(d[v shr 4]).append(d[v and 15]) }
        return sb.toString()
    }

    fun fromHex(s: String): ByteArray {
        if (s == "-") return ByteArray(0)
        val out = ByteArray(s.length / 2)
        for (i in out.indices) out[i] = ((Character.digit(s[2 * i], 16) shl 4) or Character.digit(s[2 * i + 1], 16)).toByte()
        return out
    }
}
