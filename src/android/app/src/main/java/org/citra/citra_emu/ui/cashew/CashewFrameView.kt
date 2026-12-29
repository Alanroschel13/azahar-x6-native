// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapShader
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.graphics.PathMeasure
import android.graphics.RectF
import android.graphics.Shader
import android.util.AttributeSet
import android.view.View
import com.google.android.material.R as MaterialR
import com.google.android.material.color.MaterialColors

/** A borda da castanha acompanha o progresso de carregamento do jogo. */
class CashewFrameView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null,
    defStyle: Int = 0
) : View(context, attrs, defStyle) {
    private val unit = Path().apply {
        moveTo(36f, 19f)
        cubicTo(41f, 34f, 26f, 47f, 12f, 41f)
        cubicTo(0f, 36f, 2f, 18f, 12f, 19f)
        cubicTo(18f, 19f, 17f, 28f, 23f, 26f)
        cubicTo(29f, 23f, 17f, 11f, 26f, 7f)
        quadTo(34f, 4f, 36f, 19f)
        close()
    }
    private val sprout = Path().apply {
        moveTo(35f, 11f)
        quadTo(35f, 1f, 47f, 2f)
        quadTo(46f, 13f, 35f, 11f)
        close()
    }
    private val leaf = Path()
    private val green = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = MaterialColors.getColor(this@CashewFrameView, MaterialR.attr.colorTertiary)
    }
    private val shape = Path()
    private val done = Path()
    private val length = PathMeasure()
    private val box = RectF()
    private val m = Matrix()
    private val edge = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
        strokeWidth = 5f * resources.displayMetrics.density
    }
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private val start = MaterialColors.getColor(this, MaterialR.attr.colorPrimary)
    private val end = MaterialColors.getColor(this, MaterialR.attr.colorSecondary)

    var art: Bitmap? = null
        set(value) {
            if (field === value) return
            field = value
            fit(width, height)
            invalidate()
        }

    /** Quanto da borda aparece, de 0 a 1 */
    var progress = 1f
        set(value) {
            field = value.coerceIn(0f, 1f)
            invalidate()
        }

    init {
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) = fit(w, h)

    private fun fit(w: Int, h: Int) {
        if (w <= 0 || h <= 0) return
        val room = edge.strokeWidth
        box.set(0f, 0f, 48f, 48f)
        val s = minOf((w - 2 * room) / box.width(), (h - 2 * room) / box.height())
        m.setTranslate(-box.centerX(), -box.centerY())
        m.postScale(s, s)
        m.postTranslate(w / 2f, h / 2f)
        shape.reset()
        unit.transform(m, shape)
        sprout.transform(m, leaf)
        length.setPath(shape, false)
        shape.computeBounds(box, true)
        val colours =
            LinearGradient(box.left, box.bottom, box.right, box.top, start, end, Shader.TileMode.CLAMP)
        edge.shader = colours
        val b = art
        if (b == null) {
            fill.shader = colours
            return
        }
        val cover = BitmapShader(b, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP)
        val k = maxOf(box.width() / b.width, box.height() / b.height)
        m.setScale(k, k)
        m.postTranslate(box.centerX() - b.width * k / 2f, box.centerY() - b.height * k / 2f)
        cover.setLocalMatrix(m)
        fill.shader = cover
    }

    override fun onDraw(canvas: Canvas) {
        canvas.drawPath(leaf, green)
        canvas.drawPath(shape, fill)
        edge.alpha = 60
        canvas.drawPath(shape, edge)
        edge.alpha = 255
        if (progress >= 1f) {
            canvas.drawPath(shape, edge)
        } else if (progress > 0f) {
            done.rewind()
            length.getSegment(0f, length.length * progress, done, true)
            canvas.drawPath(done, edge)
        }
    }
}
