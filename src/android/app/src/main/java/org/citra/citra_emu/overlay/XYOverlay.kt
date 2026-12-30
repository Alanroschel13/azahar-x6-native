// Copyright Cashew 3DS Project. GPL-2.0-or-later.
package org.citra.citra_emu.overlay

import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.view.MotionEvent
import android.view.View
import org.citra.citra_emu.NativeLibrary
import kotlin.math.min

/** One 400 x 240 coordinate space for drawing and picking. IDs follow xy/xy.h. */
internal class XYOverlay(private val host: View) {
    private val state = IntArray(69)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val hits = ArrayList<Pair<RectF, Int>>()
    private var finger = -1
    private var down: Pair<RectF, Int>? = null
    private var stamp = 0
    private var scale = 1f
    private var dx = 0f
    private var dy = 0f
    private var selected = -1
    private var polling = false
    private val next = IntArray(69)

    private val poll = object : Runnable {
        override fun run() {
            if (!host.isAttachedToWindow) {
                polling = false
                return
            }
            val active = NativeLibrary.cashewXYState(next)
            if (!active) next.fill(0)
            if (!state.contentEquals(next)) {
                val old = state[1]
                next.copyInto(state)
                if (state[1] != old) {
                    selected = -1
                    down = null
                    hits.clear()
                }
                host.invalidate()
            }
            host.postDelayed(this, if (active) 32L else 120L)
        }
    }

    fun stop() {
        host.removeCallbacks(poll)
        polling = false
        hits.clear()
        finger = -1
        down = null
        state.fill(0)
    }

    fun draw(c: Canvas) {
        if (!polling) {
            polling = true
            host.post(poll)
        }
        hits.clear()
        if (state[0] == 0 || host.width == 0 || host.height == 0) return
        scale = min(host.width / 400f, host.height / 240f)
        dx = (host.width - 400 * scale) / 2
        dy = if (host.width < host.height) 0f else (host.height - 240 * scale) / 2
        c.save()
        c.translate(dx, dy)
        c.scale(scale, scale)
        when (state[0]) {
            1 -> chip(c, RectF(173f, 215f, 227f, 237f), 0, "X  Menu")
            2 -> menu(c)
            3, 4 -> battle(c)
        }
        c.restore()
    }

    private fun text(c: Canvas, value: String, x: Float, y: Float, size: Float, color: Int = 0xff183323.toInt()) {
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.textSize = size
        paint.color = color
        paint.typeface = Typeface.DEFAULT_BOLD
        paint.textAlign = Paint.Align.CENTER
        c.drawText(value, x, y - (paint.ascent() + paint.descent()) / 2f, paint)
    }

    private fun plate(c: Canvas, r: RectF, radius: Float, start: Int, end: Int) {
        paint.style = Paint.Style.FILL
        paint.color = -1
        paint.shader = LinearGradient(0f, r.top, 0f, r.bottom, start, end, Shader.TileMode.CLAMP)
        c.drawRoundRect(r, radius, radius, paint)
        paint.shader = null
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 1.1f
        paint.color = 0xff569345.toInt()
        c.drawRoundRect(r, radius, radius, paint)
    }

    private fun chip(c: Canvas, r: RectF, action: Int, title: String) {
        hits.add(r to action)
        plate(c, r, 5f, -1, if (down?.second == action || action == selected) 0xff91de59.toInt() else 0xffd8eace.toInt())
        text(c, title, r.centerX(), r.centerY(), 9f)
    }

    private fun menu(c: Canvas) {
        c.drawColor(0x64061710)
        plate(c, RectF(52f, 10f, 348f, 230f), 6f, 0xffdbf1bf.toInt(), 0xff9ecf8c.toInt())
        chip(c, RectF(318f, 15f, 342f, 38f), 1, "✕")
        val known = state[3] > 0
        text(c, if (known) "Equipe  ·  última batalha" else "Menu de aventura", 200f, 27f, 11f)
        if (known) {
            for (i in 0 until 6) {
                val at = 3 + 11 * i
                if (state[at] == 0) continue
                val x = 64f + 139f * (i % 2)
                val y = 46f + 40f * (i / 2) + 6f * (i % 2)
                val r = RectF(x, y, x + 132f, y + 34f)
                hits.add(r to (20 + i))
                plate(c, r, 16f, -1, if (selected == 20 + i) 0xffc6f692.toInt() else 0xffe6f0df.toInt())
                val hp = state[at + 1]
                val max = state[at + 2]
                text(c, "#${i + 1}   Nv. ${state[at]}", x + 36f, y + 11f, 8.2f)
                text(c, "$hp / $max", x + 95f, y + 11f, 8.2f)
                paint.strokeCap = Paint.Cap.ROUND
                paint.strokeWidth = 5f
                paint.color = 0xff243728.toInt()
                c.drawLine(x + 15f, y + 23f, x + 117f, y + 23f, paint)
                if (hp > 0) {
                    paint.color = if (hp * 4 < max) 0xfffc8246.toInt() else 0xff6bde48.toInt()
                    c.drawLine(x + 15f, y + 23f, x + 15f + 102f * hp / max, y + 23f, paint)
                }
            }
            val hint = if (selected in 20..25) {
                val k = 6 + (selected - 20) * 11
                "PP    " + (0..3).joinToString("     ") {
                    val j = k + it * 2
                    if (state[j+1] == 0) "—" else "${state[j]}/${state[j+1]}"
                }
            } else "Toque em um integrante para ver os PP"
            text(c, hint, 200f, 182f, 8.5f)
        } else {
            chip(c, RectF(74f, 65f, 193f, 145f), 2, "Equipe")
            chip(c, RectF(207f, 65f, 326f, 145f), 3, "Bolsa")
            text(c, "Abra o menu do jogo para as outras opções", 200f, 171f, 9f)
        }
        if (known) {
            chip(c, RectF(61f, 195f, 147f, 222f), 2, "Equipe")
            chip(c, RectF(152f, 195f, 238f, 222f), 3, "Bolsa")
        }
        chip(c, RectF(if (known) 243f else 74f, 195f, if (known) 339f else 326f, 222f), 4, "Menu do jogo")
        hits.add(RectF(52f, 10f, 348f, 230f) to -1)
    }

    private fun battle(c: Canvas) {
        val right = if (host.width < host.height) 400f else min(400f, (host.width * .81f - dx) / scale)
        c.save()
        val shift = right - 400f
        if (state[0] == 3) {
            val labels = arrayOf("LUTAR", "Bolsa", "Fugir", "Time")
            val colors = intArrayOf(0xffcf3945.toInt(), 0xffdb942b.toInt(), 0xff418cde.toInt(), 0xff58ad51.toInt())
            for (i in 0..3) {
                val x = (if (i == 0) 335.5f else 293.5f + (i - 1) * 42f) + shift
                val y = if (i == 0) 163f else 214.5f
                val w = if (i == 0) 50f else 19f
                val h = if (i == 0) 29f else 19f
                val r = RectF(x - w, y - h, x + w, y + h)
                hits.add(r to (5 + i))
                paint.style = Paint.Style.FILL
                paint.color = -1
                paint.shader = LinearGradient(0f, r.top, 0f, r.bottom, 0xffffffff.toInt(), colors[i], Shader.TileMode.CLAMP)
                c.drawOval(r, paint)
                paint.shader = null
                paint.style = Paint.Style.STROKE
                paint.strokeWidth = 1.4f
                paint.color = if (down?.second == 5+i) 0xffffdd62.toInt() else 0xff34352c.toInt()
                c.drawOval(r, paint)
                text(c, labels[i], x, y, if (i == 0) 13f else 8f, 0xff171c1a.toInt())
            }
        } else {
            // Preserve localized names, type and PP drawn by the running game.
            for (i in 0..3) {
                val x = 242f + 78f * (i % 2) + shift
                val y = 121f + 34f * (i / 2)
                hits.add(RectF(x, y, x + 75f, y + 31f) to (9 + i))
            }
            hits.add(RectF(359f + shift, 194f, 395f + shift, 230f) to 13)
        }
        c.restore()
    }

    fun touch(e: MotionEvent): Boolean {
        val index = e.actionIndex
        val id = e.getPointerId(index)
        if (e.actionMasked == MotionEvent.ACTION_CANCEL) {
            finger = -1
            down = null
            host.invalidate()
            return false
        }
        if (e.actionMasked == MotionEvent.ACTION_MOVE) return finger != -1 && e.pointerCount == 1
        if (id == finger && (e.actionMasked == MotionEvent.ACTION_UP || e.actionMasked == MotionEvent.ACTION_POINTER_UP)) {
            val hit = down
            finger = -1
            down = null
            if (hit != null && stamp == state[1] && hit.first.contains((e.getX(index)-dx)/scale, (e.getY(index)-dy)/scale)) {
                if (hit.second >= 20) selected = hit.second
                else if (hit.second >= 0) NativeLibrary.cashewXYAction(hit.second, stamp)
            }
            host.invalidate()
            return true
        }
        if (finger != -1 || (e.actionMasked != MotionEvent.ACTION_DOWN && e.actionMasked != MotionEvent.ACTION_POINTER_DOWN)) return false
        val hit = hits.firstOrNull { it.first.contains((e.getX(index)-dx)/scale, (e.getY(index)-dy)/scale) } ?: return false
        down = hit
        stamp = state[1]
        finger = id
        host.invalidate()
        return true
    }

    fun owns(id: Int) = finger == id
}
