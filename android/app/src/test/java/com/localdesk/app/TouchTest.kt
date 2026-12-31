package com.localdesk.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class TouchTest {
    private class Rec : TouchOutput {
        val ev = ArrayList<String>()
        override fun mouseAbs(x: Int, y: Int) { ev.add("abs $x $y") }
        override fun mouseButton(button: Int, down: Boolean) { ev.add("btn $button ${if (down) "down" else "up"}") }
        override fun wheel(dx: Int, dy: Int) { ev.add("wheel $dx $dy") }
        override fun viewChanged() {}
        override fun feedback() { ev.add("vibrate") }
        fun buttons() = ev.filter { it.startsWith("btn") }
    }

    private fun setup(direct: Boolean = false): Triple<Viewport, TouchController, Rec> {
        val v = Viewport(); v.setView(1000, 500)
        val r = Rec()
        val c = TouchController(v, r, 1f); c.direct = direct; c.sensitivity = 1f
        c.setImage(2000, 1000)  // fit: scale 0.5
        return Triple(v, c, r)
    }

    private fun tap(c: TouchController, x: Float, y: Float, t: Long) { c.down(0, x, y, t); c.up(0, t + 60) }

    @Test fun tapClicksAndDoesNotMove() {
        val (_, c, r) = setup()
        tap(c, 100f, 100f, 1000)
        assertEquals("the place is said first, then the click", listOf("abs 0 0", "btn 0 down", "btn 0 up"), r.ev)
    }

    @Test fun dragMovesThePointerRelatively() {
        val (_, c, r) = setup()
        c.down(0, 100f, 100f, 0)
        c.move(listOf(Pointer(0, 150f, 120f)), 20)  // 50 x 20 view px at scale 0.5 = 100 x 40 picture px
        c.move(listOf(Pointer(0, 160f, 120f)), 30)
        c.up(0, 400)
        assertEquals("abs 120 40", r.ev.last())
        assertTrue(r.buttons().isEmpty())
    }

    @Test fun holdingStillIsARightClick() {
        val (_, c, r) = setup()
        c.down(0, 100f, 100f, 0)
        c.tick(200); assertTrue(r.ev.isEmpty())
        c.tick(500)
        c.up(0, 600)
        assertEquals(listOf("vibrate", "abs 0 0", "btn 1 down", "btn 1 up"), r.ev)
    }

    @Test fun doubleTapAndHoldDrags() {
        val (_, c, r) = setup()
        tap(c, 100f, 100f, 1000)
        c.down(0, 102f, 101f, 1200)
        c.move(listOf(Pointer(0, 152f, 101f)), 1250)
        c.up(0, 1700)
        assertEquals(listOf("btn 0 down", "btn 0 up", "btn 0 down", "btn 0 up"), r.buttons())
        val pressed = r.ev.lastIndexOf("btn 0 down")
        assertTrue("the movement comes while the button is held", r.ev.drop(pressed + 1).any { it.startsWith("abs") && it != "abs 0 0" })
    }

    @Test fun twoFingerTapIsRightAndThreeIsMiddle() {
        val (_, c, r) = setup()
        c.down(0, 100f, 100f, 0); c.down(1, 200f, 100f, 10); c.up(1, 60); c.up(0, 70)
        assertEquals(listOf("abs 0 0", "btn 1 down", "btn 1 up"), r.ev)
        r.ev.clear()
        c.down(0, 100f, 100f, 1000); c.down(1, 200f, 100f, 1010); c.down(2, 300f, 100f, 1020); c.up(0, 1060); c.up(1, 1061); c.up(2, 1062)
        assertEquals(listOf("abs 0 0", "btn 2 down", "btn 2 up"), r.ev)
    }

    @Test fun twoFingersScrollAndTheContentFollows() {
        val (_, c, r) = setup()
        c.down(0, 100f, 100f, 0); c.down(1, 200f, 100f, 5)
        for (k in 1..10) c.move(listOf(Pointer(0, 100f, 100f + k * 6), Pointer(1, 200f, 100f + k * 6)), 10L + k)  // fingers go down
        c.up(0, 100); c.up(1, 101)
        val wheels = r.ev.filter { it.startsWith("wheel") }
        assertTrue(wheels.isNotEmpty())
        val dy = wheels.sumOf { it.split(' ')[2].toInt() }
        assertTrue("fingers down = wheel up (positive), $dy", dy > 300)
        assertTrue("no clicks while scrolling", r.buttons().isEmpty())
    }

    @Test fun pinchZoomsWithoutScrolling() {
        val (v, c, r) = setup()
        c.down(0, 450f, 250f, 0); c.down(1, 550f, 250f, 5)
        for (k in 1..10) c.move(listOf(Pointer(0, 450f - k * 15, 250f), Pointer(1, 550f + k * 15, 250f)), 10L + k)
        c.up(0, 100); c.up(1, 101)
        assertTrue("zoomed: ${v.zoom}", v.zoom > 2f)
        assertTrue(r.ev.none { it.startsWith("wheel") || it.startsWith("btn") })
    }

    @Test fun directModeTapsAndDragsWhereTheFingerIs() {
        val (_, c, r) = setup(direct = true)
        tap(c, 500f, 250f, 0)  // the middle of the picture
        assertEquals(listOf("abs 1000 500", "abs 1000 500", "btn 0 down", "btn 0 up"), r.ev)
        r.ev.clear()
        c.down(0, 100f, 100f, 1000)
        c.move(listOf(Pointer(0, 200f, 100f)), 1100)
        c.up(0, 1300)
        assertEquals("abs 200 200", r.ev[0]); assertEquals("btn 0 down", r.ev[1]); assertEquals("abs 400 200", r.ev[2]); assertEquals("btn 0 up", r.ev.last())
    }

    @Test fun thePcPointerIsIgnoredWhileTheFingerMoves() {
        val (_, c, _) = setup()
        c.down(0, 100f, 100f, 0); c.move(listOf(Pointer(0, 150f, 100f)), 10); c.up(0, 20)
        val x = c.cursorX
        c.remoteCursor(900, 900, 100); assertEquals(x, c.cursorX, 0.01f)
        c.remoteCursor(900, 900, 1000); assertEquals(900f, c.cursorX, 0.01f)
    }

    @Test fun viewportFollowsThePointerWhenZoomedAndStaysInside() {
        val v = Viewport(); v.setView(1000, 500); v.setImage(2000, 1000)
        v.zoomAt(3f, 0f, 0f)
        v.ensureVisible(1999f, 999f, 40f)
        assertTrue(v.toViewX(1999f) <= 1000f && v.toViewY(999f) <= 500f)
        assertTrue("never shows outside the picture", v.left <= 0f && v.left + 2000 * v.scale >= 1000f)
        v.zoomAt(0.01f, 500f, 250f); assertEquals(1f, v.zoom, 0.001f); assertEquals(0f, v.left, 0.5f)
    }

    @Test fun keyMapCoversTheMainKeys() {
        assertEquals('A'.code, KeyMap.fromAndroid(29)!!.vk); assertEquals('Z'.code, KeyMap.fromAndroid(54)!!.vk)
        assertEquals(0x70, KeyMap.fromAndroid(131)!!.vk); assertEquals(0x7B, KeyMap.fromAndroid(142)!!.vk)
        assertTrue(KeyMap.fromAndroid(21)!!.extended); assertNotNull(KeyMap.fromAndroid(117)); assertNull("volume stays", KeyMap.fromAndroid(24))
    }
}
