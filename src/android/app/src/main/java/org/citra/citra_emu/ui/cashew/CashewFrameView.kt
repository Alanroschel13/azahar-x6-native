// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.content.Context
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Matrix
import android.graphics.Paint
import android.graphics.Path
import android.graphics.RectF
import android.graphics.Shader
import android.util.AttributeSet
import androidx.appcompat.widget.AppCompatImageView

/**
 * Cashew 3DS: a capa do jogo vista pela silhueta da castanha, com a borda indo do coral à manga.
 * Mesma forma do Cashew Native (PeanutArt / CashewFrame), em unidades de 108.
 * Sem capa, a castanha é preenchida com as duas cores.
 */
class CashewFrameView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null,
    defStyle: Int = 0
) : AppCompatImageView(context, attrs, defStyle) {
    private val unit = wide(nut())
    private val shape = Path()
    private val box = RectF()
    private val m = Matrix()
    private val edge = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        style = Paint.Style.STROKE
        strokeCap = Paint.Cap.ROUND
        strokeJoin = Paint.Join.ROUND
        strokeWidth = 5f * resources.displayMetrics.density
    }
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)

    init {
        scaleType = ScaleType.CENTER_CROP
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        if (w <= 0 || h <= 0) return
        val room = edge.strokeWidth
        unit.computeBounds(box, true)
        val s = minOf((w - 2 * room) / box.width(), (h - 2 * room) / box.height())
        m.setTranslate(-box.centerX(), -box.centerY())
        m.postScale(s, s)
        m.postTranslate(w / 2f, h / 2f)
        shape.reset()
        unit.transform(m, shape)
        shape.computeBounds(box, true)
        val gradient = LinearGradient(box.left, box.bottom, box.right, box.top, CORAL, MANGO, Shader.TileMode.CLAMP)
        edge.shader = gradient
        fill.shader = LinearGradient(box.left, box.bottom, box.right, box.top, CORAL, MANGO, Shader.TileMode.CLAMP)
    }

    override fun onDraw(canvas: Canvas) {
        if (shape.isEmpty) return
        if (drawable == null) {
            canvas.drawPath(shape, fill)
        } else {
            val save = canvas.save()
            canvas.clipPath(shape)
            super.onDraw(canvas)
            canvas.restoreToCount(save)
        }
        canvas.drawPath(shape, edge)
    }

    companion object {
        const val CORAL = 0xFFFF6F5B.toInt()
        const val MANGO = 0xFFFFC65C.toInt()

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
