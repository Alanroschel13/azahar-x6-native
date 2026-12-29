// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.graphics.Canvas
import android.graphics.Rect
import android.view.View
import androidx.recyclerview.widget.RecyclerView

/** Desenha um cartão do Cashew atrás de cada sequência de linhas entre dois rótulos */
class GroupedCards(ui: Ui, private val isLabel: (Int) -> Boolean) : RecyclerView.ItemDecoration() {
    private val card = ui.round(ui.card, 20, ui.stroke, 1)
    private val pad = ui.dp(6)
    private val radius = ui.dp(24)

    private fun first(p: Int) = !isLabel(p) && (p == 0 || isLabel(p - 1))
    private fun last(p: Int, count: Int) = !isLabel(p) && (p == count - 1 || isLabel(p + 1))

    override fun getItemOffsets(out: Rect, view: View, parent: RecyclerView, state: RecyclerView.State) {
        val p = parent.getChildAdapterPosition(view)
        if (p == RecyclerView.NO_POSITION || isLabel(p)) return
        out.set(pad, if (first(p)) pad else 0, pad, if (last(p, state.itemCount)) pad else 0)
    }

    override fun onDraw(c: Canvas, parent: RecyclerView, state: RecyclerView.State) {
        var i = 0
        while (i < parent.childCount) {
            val top = parent.getChildAt(i)
            val p = parent.getChildAdapterPosition(top)
            if (p == RecyclerView.NO_POSITION || isLabel(p)) {
                i++
                continue
            }
            var end = i
            var q = p
            while (!last(q, state.itemCount) && end + 1 < parent.childCount) {
                end++
                q = parent.getChildAdapterPosition(parent.getChildAt(end))
                if (q == RecyclerView.NO_POSITION) break
            }
            val bottom = parent.getChildAt(end)
            // Fora da tela, o cartão continua: os cantos redondos só aparecem no começo e no fim do grupo
            val y0 = if (first(p)) top.top - pad else minOf(top.top, 0) - radius
            val closed = q != RecyclerView.NO_POSITION && last(q, state.itemCount)
            val y1 = if (closed) bottom.bottom + pad else maxOf(bottom.bottom, parent.height) + radius
            card.setBounds(top.left - pad, y0, top.right + pad, y1)
            card.draw(c)
            i = end + 1
        }
    }
}
