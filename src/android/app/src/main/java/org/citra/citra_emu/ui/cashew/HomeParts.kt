// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.graphics.Color
import android.text.TextUtils
import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.TextView
import android.widget.LinearLayout
import org.citra.citra_emu.R
import org.citra.citra_emu.model.Game

class HomeParts(private val ui: Ui, private val actions: GameActions) {
    fun stage(game: Game, wide: Boolean, played: Boolean): View {
        val stage = FrameLayout(ui.ctx)
        CoverAdapter.clip(ui, stage, 26)
        stage.minimumHeight = ui.dp(if (wide) 220 else 286)
        // A cena do jogo (a última captura da tela de cima), lida fora da thread da tela; até lá (ou sem ela),
        // a paisagem do tema
        val landscape = ImageView(ui.ctx).apply {
            setImageResource(if (wide) R.drawable.cw_panorama else R.drawable.cw_sunset)
            drawable?.isFilterBitmap = false
            scaleType = ImageView.ScaleType.CENTER_CROP
        }
        val appContext = ui.ctx.applicationContext
        Thread {
            val scene = Covers.scene(appContext, game) ?: return@Thread
            landscape.post { landscape.setImageBitmap(scene) }
        }.start()
        stage.addView(landscape, FrameLayout.LayoutParams(Ui.MATCH, Ui.MATCH))
        val shade = View(ui.ctx)
        val direction = if (wide) android.graphics.drawable.GradientDrawable.Orientation.LEFT_RIGHT
        else android.graphics.drawable.GradientDrawable.Orientation.BOTTOM_TOP
        shade.background = android.graphics.drawable.GradientDrawable(
            direction,
            intArrayOf(0xFF170E29.toInt(), 0xC4170E29.toInt(), 0x10170E29)
        )
        stage.addView(shade, FrameLayout.LayoutParams(Ui.MATCH, Ui.MATCH))

        val body = ui.column()
        val pad = ui.dp(20)
        body.setPadding(pad, pad, pad, pad)
        val label = if (played) R.string.cw_session else R.string.cashew_home_first
        body.addView(ui.text(ui.str(label).uppercase(), 11, 0xFFFFCF68.toInt(), 800).apply {
            letterSpacing = 0.12f
        })
        val details = ui.row()
        val icon = ImageView(ui.ctx)
        CoverAdapter.showCover(ui, icon, game)
        CoverAdapter.clip(ui, icon, 12)
        details.addView(icon, LinearLayout.LayoutParams(ui.dp(50), ui.dp(50)))
        val names = ui.column()
        names.addView(ui.ellipsized(ui.text(GameActions.title(game), 25, Color.WHITE, 800), 2))
        val time = GameActions.playTime(game)?.let { ui.str(R.string.cashew_played_for, it) }
        ui.add(names, ui.text(time ?: "Nintendo 3DS", 13, Color.WHITE, 500), 3)
        details.addView(names, ui.weight(12))
        ui.add(body, details, 12)
        val controls = ui.row()
        val play = ui.button(ui.str(R.string.cashew_home_play), Ui.Kind.PRIMARY, R.drawable.ic_cw_play) {
            actions.play(game)
        }
        play.isFocusedByDefault = true
        play.minWidth = ui.dp(136)
        play.contentDescription = ui.str(R.string.cashew_play_game, game.title)
        controls.addView(play, if (wide) ui.wrap() else ui.weight())
        val more = ui.iconButton(R.drawable.ic_cw_more, R.string.cashew_home_settings) { actions.openPage(game) }
        more.background = ui.ripple(ui.round(ui.tint, 16), 16)
        controls.addView(more, LinearLayout.LayoutParams(ui.dp(48), ui.dp(48)).apply { marginStart = ui.dp(8) })
        ui.add(body, controls, 16)
        stage.addView(body, FrameLayout.LayoutParams(Ui.MATCH, Ui.WRAP, Gravity.BOTTOM))
        return stage
    }

    /** O que vale para este jogo e a volta para os ajustes gerais */
    fun auto(facts: GameFacts, onAuto: () -> Unit): View {
        val col = ui.column()
        val head = ui.row()
        val words = when (facts.own) {
            0 -> ui.str(R.string.cashew_auto_all)
            1 -> ui.str(R.string.cashew_auto_one)
            else -> ui.str(R.string.cashew_auto_some, facts.own)
        }
        head.addView(ui.text(words, 14, if (facts.own == 0) ui.leaf else ui.accent, 700), ui.weight())
        if (facts.own > 0) {
            head.addView(ui.button(ui.str(R.string.cashew_auto_reset), Ui.Kind.TONAL) { onAuto() }, ui.wrap(8))
        }
        col.addView(head, ui.fill())
        ui.add(col, GameFacts.table(ui, facts), 10)
        return col
    }

    fun summary(title: Int, count: Int): View = ui.row().apply {
        addView(ui.text(ui.str(title), 18, ui.text, 700), ui.weight())
        addView(ui.small(ui.ctx.resources.getQuantityString(R.plurals.cashew_games, count, count)))
    }

    fun select(dock: LinearLayout, tab: Int) {
        for (index in 0 until dock.childCount) {
            val cell = dock.getChildAt(index) as LinearLayout
            val active = index == tab
            val ink = if (active) ui.primary else ui.text2
            cell.isSelected = active
            cell.background = ui.ripple(ui.round(if (active) ui.stroke else Color.TRANSPARENT, 18), 18)
            (cell.getChildAt(0) as ImageView).setColorFilter(ink)
            (cell.getChildAt(1) as TextView).setTextColor(ink)
        }
    }

    /** Uma célula da barra de baixo: ícone sobre a palavra */
    fun dockCell(icon: Int, label: Int, run: () -> Unit): View {
        val c = ui.column()
        c.gravity = Gravity.CENTER
        c.minimumHeight = ui.dp(52)
        c.setPadding(0, ui.dp(8), 0, ui.dp(8))
        c.addView(ui.image(ui.icon(icon), 22))
        val t = ui.text(ui.str(label), 11, ui.text2, 600)
        t.gravity = Gravity.CENTER
        t.maxLines = 1
        t.ellipsize = TextUtils.TruncateAt.END
        c.addView(t, ui.wrap().apply { topMargin = ui.dp(3) })
        ui.tappable(c, 18) { run() }
        ui.role(c, "android.widget.Button")
        c.contentDescription = ui.str(label)
        return c
    }

    /** A barra dos destinos: embaixo, com o celular em pé; na lateral esquerda, deitado (não cobre os jogos) */
    fun dock(vertical: Boolean, vararg cells: View): LinearLayout = ui.row().apply {
        orientation = if (vertical) LinearLayout.VERTICAL else LinearLayout.HORIZONTAL
        background = ui.round(ui.tint, 24, ui.stroke, 1)
        elevation = ui.dp(8).toFloat()
        val e = ui.dp(4)
        setPadding(e, e, e, e)
        cells.forEach {
            addView(it, if (vertical) LinearLayout.LayoutParams(Ui.MATCH, Ui.WRAP).apply { topMargin = ui.dp(2) } else ui.weight())
        }
    }
}
