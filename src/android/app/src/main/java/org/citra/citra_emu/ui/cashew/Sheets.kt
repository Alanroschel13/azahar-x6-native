// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.content.Context
import android.view.Gravity
import android.view.View
import android.widget.ScrollView
import androidx.annotation.DrawableRes
import com.google.android.material.bottomsheet.BottomSheetBehavior
import com.google.android.material.bottomsheet.BottomSheetDialog
import org.citra.citra_emu.R

/** Folhas que sobem de baixo, com as linhas do Cashew Native no lugar dos menus suspensos */
object Sheets {
    class Item(
        @DrawableRes val icon: Int,
        val name: CharSequence,
        val value: CharSequence? = null,
        val enabled: Boolean = true,
        val dangerous: Boolean = false,
        val selected: Boolean = false,
        val run: () -> Unit
    )

    fun show(context: Context, title: CharSequence, items: List<Item>, note: CharSequence? = null): BottomSheetDialog {
        val ui = Ui(context)
        val dialog = BottomSheetDialog(context)
        val col = ui.column()
        col.setPadding(ui.dp(20), ui.dp(10), ui.dp(20), ui.dp(24))
        val handle = View(context)
        handle.background = ui.round(ui.stroke, 2)
        val hl = ui.wrap()
        hl.width = ui.dp(36)
        hl.height = ui.dp(4)
        hl.gravity = Gravity.CENTER_HORIZONTAL
        col.addView(handle, hl)
        ui.add(col, ui.title(title), 16)
        if (note != null) ui.add(col, ui.small(note), 6)
        val card = ui.listCard()
        items.forEach { item ->
            val row = ui.Row(item.icon, item.name, item.value, chevron = false, dangerous = item.dangerous) {
                dialog.dismiss()
                item.run()
            }
            if (item.selected) {
                row.view.addView(ui.image(ui.tinted(R.drawable.pi_check, ui.primary), 22))
                row.view.isSelected = true
            }
            row.enabled(item.enabled)
            ui.add(card, row.view)
        }
        ui.add(col, card, 14)
        val scroll = ScrollView(context)
        scroll.isVerticalScrollBarEnabled = false
        scroll.addView(col)
        dialog.setContentView(scroll)
        dialog.behavior.skipCollapsed = true
        dialog.behavior.state = BottomSheetBehavior.STATE_EXPANDED
        dialog.show()
        return dialog
    }
}
