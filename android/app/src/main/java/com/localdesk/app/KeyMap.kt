package com.localdesk.app

/** Android key codes -> Windows virtual key codes (for hardware keyboards). Numbers are android.view.KeyEvent's. */
object KeyMap {
    class Vk(val vk: Int, val extended: Boolean = false)

    fun fromAndroid(code: Int): Vk? = when (code) {
        in 29..54 -> Vk('A'.code + (code - 29))           // KEYCODE_A .. Z
        in 7..16 -> Vk('0'.code + (code - 7))             // KEYCODE_0 .. 9
        in 131..142 -> Vk(0x70 + (code - 131))            // F1 .. F12
        in 144..153 -> Vk(0x60 + (code - 144))            // numpad 0 .. 9
        66 -> Vk(0x0D)                                    // ENTER
        160 -> Vk(0x0D, true)                             // numpad ENTER
        67 -> Vk(0x08)                                    // DEL (backspace)
        112 -> Vk(0x2E, true)                             // FORWARD_DEL (delete)
        111 -> Vk(0x1B)                                   // ESCAPE
        61 -> Vk(0x09)                                    // TAB
        62 -> Vk(0x20)                                    // SPACE
        19 -> Vk(0x26, true); 20 -> Vk(0x28, true); 21 -> Vk(0x25, true); 22 -> Vk(0x27, true)  // arrows
        122 -> Vk(0x24, true); 123 -> Vk(0x23, true)      // HOME, END
        92 -> Vk(0x21, true); 93 -> Vk(0x22, true)        // PAGE UP / DOWN
        124 -> Vk(0x2D, true)                             // INSERT
        59, 60 -> Vk(0x10)                                // SHIFT
        113, 114 -> Vk(0x11)                              // CTRL
        57, 58 -> Vk(0x12)                                // ALT
        117, 118 -> Vk(0x5B, true)                        // META (Windows key)
        115 -> Vk(0x14)                                   // CAPS LOCK
        143 -> Vk(0x90, true)                             // NUM LOCK
        116 -> Vk(0x91)                                   // SCROLL LOCK
        120 -> Vk(0x2C, true)                             // PRINT SCREEN
        121 -> Vk(0x13)                                   // BREAK
        55 -> Vk(0xBC); 56 -> Vk(0xBE); 69 -> Vk(0xBD); 70 -> Vk(0xBB)  // , . - =
        71 -> Vk(0xDB); 72 -> Vk(0xDD); 73 -> Vk(0xDC)                  // [ ] \
        74 -> Vk(0xBA); 75 -> Vk(0xDE); 76 -> Vk(0xBF); 68 -> Vk(0xC0)  // ; ' / `
        154 -> Vk(0x6F, true); 155 -> Vk(0x6A); 156 -> Vk(0x6D); 157 -> Vk(0x6B); 158 -> Vk(0x6E)  // numpad / * - + .
        24, 25, 164 -> null                               // volume keys stay with the phone
        else -> null
    }
}
