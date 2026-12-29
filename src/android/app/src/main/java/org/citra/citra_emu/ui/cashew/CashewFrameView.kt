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

/**
 * Cashew 3DS: a capa do jogo vista pela silhueta da castanha, com a borda indo do coral à manga.
 * Mesma forma do Cashew Native (PeanutArt / CashewFrame), em unidades de 108. A tela de carregamento desenha só a
 * parte da borda que já foi feita ([progress]). Sem capa, a castanha é preenchida com as duas cores.
 */
class CashewFrameView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null,
    defStyle: Int = 0
) : View(context, attrs, defStyle) {
    private val unit = wide(nut())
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
        unit.computeBounds(box, true)
        val s = minOf((w - 2 * room) / box.width(), (h - 2 * room) / box.height())
        m.setTranslate(-box.centerX(), -box.centerY())
        m.postScale(s, s)
        m.postTranslate(w / 2f, h / 2f)
        shape.reset()
        unit.transform(m, shape)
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

    companion object {
        /** A castanha do Cashew Native, em 108 unidades */
        fun nut(): Path = Path().apply {
            moveTo(70f, 20f)
            cubicTo(86f, 30f, 90f, 55f, 76f, 73f)
            cubicTo(64f, 89f, 42f, 93f, 30f, 83f)
            cubicTo(21f, 75f, 25f, 63f, 36f, 62f)
            cubicTo(49f, 61f, 56f, 54f, 55f, 43f)
            cubicTo(54f, 33f, 50f, 28f, 53f, 22f)
            cubicTo(56f, 16f, 64f, 16f, 70f, 20f)
            close()
        }

        /** A castanha bem mais grossa, com a curva mantida: espaço para reconhecer a capa */
        private fun wide(nut: Path): Path {
            val p = Paint().apply {
                style = Paint.Style.FILL_AND_STROKE
                strokeJoin = Paint.Join.ROUND
                strokeWidth = 22f
            }
            val out = Path()
            p.getFillPath(nut, out)
            out.op(nut, Path.Op.UNION)
            return out
        }
    }
}
