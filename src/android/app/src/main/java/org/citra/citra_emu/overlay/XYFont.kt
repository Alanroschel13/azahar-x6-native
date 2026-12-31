// Copyright Cashew 3DS Project. GPL-2.0-or-later.
package org.citra.citra_emu.overlay

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** CFNT 3.0 from XY. Decode only the glyphs actually requested by the overlay. */
internal class XYFont private constructor(private val data: ByteBuffer) {
    private val glyphs = HashMap<Char, Glyph>()
    private val brush = Paint(Paint.FILTER_BITMAP_FLAG)
    private val target = RectF()
    private fun byte(p: Int) = data.get(p).toInt() and 255
    private fun half(p: Int) = data.getShort(p).toInt() and 65535
    private fun offset(p: Int) = data.getInt(p).also { require(it in 0 until data.limit()) }

    private val sheets = offset(80)
    private val count = half(68)
    private val metrics = offset(40)
    private val codes = HashMap<Char, Int>()

    init {
        require(data.getInt(0) == 0x544e4643 && data.getInt(20) == 0x464e4946)
        require(offset(36) == 60 && data.getInt(52) == 0x504c4754)
        require(byte(60) == 24 && byte(61) == 30 && half(70) == 11)
        require(data.getInt(64) == 2048 && half(72) == 5 && half(74) == 1)
        require(half(76) == 128 && half(78) == 32 && sheets + count * 2048 <= data.limit())
        require(half(metrics) == 0 && metrics + 8 + (half(metrics + 2) + 1) * 3 <= data.limit())
        var map = offset(44)
        var remaining = 128
        var budget = 65536
        while (map != 0) {
            require(--remaining > 0 && data.getInt(map - 8) == 0x50414d43)
            val first = half(map)
            val mode = half(map + 4)
            val n = if (mode == 2) half(map + 12) else half(map + 2) - first + 1
            require(n in 0..budget)
            budget -= n
            for (i in 0 until n) {
                val code = if (mode == 2) half(map + 14 + 4 * i) else first + i
                val id = when (mode) {
                    0 -> half(map + 12) + i
                    1 -> half(map + 12 + 2 * i)
                    2 -> half(map + 16 + 4 * i)
                    else -> error("CMAP")
                }
                if (id < count * 5 && id <= half(metrics + 2)) codes[code.toChar()] = id
            }
            map = offset(map + 8)
        }
        require("Pokémon".all { it in codes })
    }

    private class Glyph(val image: Bitmap, val left: Int, val advance: Int)
    private fun spread(v: Int) = (v and 1) or ((v and 2) shl 1) or ((v and 4) shl 2)

    private fun glyph(c: Char): Glyph = glyphs.getOrPut(c) {
        val id = codes.getValue(c)
        val p = metrics + 8 + id * 3
        val width = byte(p + 1).coerceAtMost(24)
        val bitmap = Bitmap.createBitmap(24, 30, Bitmap.Config.ALPHA_8)
        val buf = ByteBuffer.allocate(bitmap.rowBytes * 30)
        for (y in 1..30) for (i in 0 until width) {
            val x = id % 5 * 25 + 1 + i
            val index = (y / 8 * 16 + x / 8) * 64 + spread(x) + 2 * spread(y)
            val bits = byte(sheets + id / 5 * 2048 + index / 2)
            val alpha = ((bits shr (4 * (index % 2))) and 15) * 17
            buf.put((y - 1) * bitmap.rowBytes + i, alpha.toByte())
        }
        bitmap.copyPixelsFromBuffer(buf)
        Glyph(bitmap, data.get(p).toInt(), byte(p + 2))
    }

    fun measure(s: String, size: Float): Float? {
        if (s.any { it !in codes }) return null
        return s.sumOf { glyph(it).advance } * size / 26f
    }

    fun draw(canvas: Canvas, s: String, x: Float, y: Float, size: Float, color: Int,
             align: Paint.Align, outline: Boolean = false): Boolean {
        val width = measure(s, size) ?: return false
        val left = when (align) {
            Paint.Align.LEFT -> x
            Paint.Align.CENTER -> x - width / 2
            Paint.Align.RIGHT -> x - width
        }
        val scale = size / 26f
        fun line(dx: Float, dy: Float, tint: Int) {
            brush.color = tint
            var pen = left + dx
            for (c in s) {
                val g = glyph(c)
                val l = pen + g.left * scale
                val top = y + dy - 15.5f * scale
                target.set(l, top, l + 24 * scale, top + 30 * scale)
                canvas.drawBitmap(g.image, null, target, brush)
                pen += g.advance * scale
            }
        }
        if (outline) {
            val d = size * 0.075f
            line(-d, 0f, 0xcc1a1a1a.toInt())
            line(d, 0f, 0xcc1a1a1a.toInt())
            line(0f, -d, 0xcc1a1a1a.toInt())
            line(0f, d, 0xcc1a1a1a.toInt())
        }
        line(0f, 0f, color)
        return true
    }

    companion object {
        fun load(bytes: ByteArray): XYFont? = runCatching {
            XYFont(ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN))
        }.getOrNull()
    }
}
