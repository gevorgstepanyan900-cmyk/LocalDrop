package com.localdesk.app

import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Typeface
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.os.Build
import android.widget.LinearLayout
import android.widget.TextView

/** Small helpers for building the screens in code. */
class Ui(private val c: Context) {
    fun dp(v: Int) = (v * c.resources.displayMetrics.density).toInt()

    @Suppress("DEPRECATION")
    fun col(id: Int): Int = if (Build.VERSION.SDK_INT >= 23) c.getColor(id) else c.resources.getColor(id)

    fun rounded(fill: Int, radiusDp: Int, stroke: Int = 0, strokeDp: Int = 0): GradientDrawable = GradientDrawable().apply {
        setColor(fill)
        cornerRadius = dp(radiusDp).toFloat()
        if (strokeDp > 0) setStroke(dp(strokeDp), stroke)
    }

    fun oval(fill: Int): GradientDrawable = GradientDrawable().apply { shape = GradientDrawable.OVAL; setColor(fill) }

    fun ripple(bg: Drawable): Drawable = RippleDrawable(ColorStateList.valueOf(0x33808080), bg, null)

    fun text(s: CharSequence, sp: Float, colorRes: Int, bold: Boolean = false): TextView = TextView(c).apply {
        text = s
        textSize = sp
        setTextColor(col(colorRes))
        if (bold) typeface = Typeface.DEFAULT_BOLD
    }

    fun text(res: Int, sp: Float, colorRes: Int, bold: Boolean = false): TextView = text(c.getString(res), sp, colorRes, bold)

    fun lp(w: Int, h: Int, weight: Float = 0f) = LinearLayout.LayoutParams(w, h, weight)
}
