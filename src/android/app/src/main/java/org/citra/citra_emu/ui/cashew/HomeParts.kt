// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.graphics.Color
import android.text.TextUtils
import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import org.citra.citra_emu.R
import org.citra.citra_emu.model.Game

/** As partes do Início do Cashew Native: as palavras do topo, o palco do jogo, os recentes e a barra de baixo */
class HomeParts(private val ui: Ui, private val actions: GameActions) {
    /** Início / Biblioteca / Instalar, com o traço coral embaixo da escolhida */
    fun words(labels: List<Int>, selected: Int, pick: (Int) -> Unit): LinearLayout {
        val nav = ui.row()
        labels.forEachIndexed { i, label ->
            val on = i == selected
            val tab = ui.column()
            tab.gravity = Gravity.CENTER_HORIZONTAL
            tab.minimumHeight = ui.dp(48)
            tab.setPadding(ui.dp(14), ui.dp(11), ui.dp(14), 0)
            tab.addView(ui.text(ui.str(label), 16, if (on) ui.text else ui.text2, if (on) 700 else 500), ui.wrap())
            val line = View(ui.ctx)
            line.background = ui.round(if (on) ui.primary else Color.TRANSPARENT, 2)
            tab.addView(line, LinearLayout.LayoutParams(ui.dp(22), ui.dp(4)).apply { topMargin = ui.dp(5) })
            tab.isSelected = on
            tab.contentDescription = ui.str(label)
            ui.tappable(tab, 14) { pick(i) }
            nav.addView(tab, ui.wrap())
        }
        return nav
    }

    /** O jogo em destaque: capa na castanha, nome, tempo jogado, Jogar, Ajustar e Saves, e com o que ele começa */
    fun stage(game: Game, wide: Boolean, heightDp: Int, facts: GameFacts?, onAuto: () -> Unit): View {
        val art = CashewFrameView(ui.ctx)
        art.art = Covers.of(game)
        art.setOnClickListener { actions.openPage(game) }

        val words = ui.column()
        val name = ui.ellipsized(ui.text(GameActions.title(game), if (wide) 32 else 30, ui.text, 800), 2)
        name.letterSpacing = -0.02f
        words.addView(name)
        ui.add(
            words,
            ui.text(
                GameActions.playTime(game)?.let { ui.str(R.string.cashew_played_for, it) }
                    ?: ui.str(R.string.cashew_home_first),
                14,
                ui.text2,
                500
            ),
            4
        )
        val buttons = ui.row()
        val play = ui.button(ui.str(R.string.cashew_home_play), Ui.Kind.PRIMARY, R.drawable.ic_cw_play) {
            actions.play(game)
        }
        play.minHeight = ui.dp(52)
        play.minWidth = ui.dp(148)
        play.isFocusedByDefault = true
        play.contentDescription = ui.str(R.string.cashew_play_game, game.title)
        buttons.addView(play, if (wide) ui.wrap() else ui.weight())
        listOf<Pair<Int, () -> Unit>>(
            R.string.cashew_home_settings to { actions.openPage(game) },
            R.string.cashew_saves to { actions.saveFolder(game) }
        ).forEach { (label, run) ->
            val b = ui.button(ui.str(label), Ui.Kind.QUIET) { run() }
            b.setTextColor(ui.text)
            buttons.addView(b, ui.wrap(4))
        }
        ui.add(words, buttons, 16)
        val auto = facts?.let { auto(it, onAuto) }

        if (!wide) {
            val col = ui.column()
            col.addView(art, LinearLayout.LayoutParams(Ui.MATCH, ui.dp(250)))
            ui.add(col, words, 14)
            if (auto != null) ui.add(col, auto, 18)
            return col
        }
        if (auto != null) ui.add(words, auto, 16)
        val stage = ui.row()
        stage.addView(words, LinearLayout.LayoutParams(0, Ui.WRAP, 1.25f))
        stage.addView(
            art,
            LinearLayout.LayoutParams(0, ui.dp((heightDp - 170).coerceIn(200, 340)), 1f)
                .apply { marginStart = ui.dp(20) }
        )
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

    /** Os outros jogos: um toque põe no palco, segurar abre a página */
    fun recents(games: List<Game>, selected: Game, pick: (Game) -> Unit): View {
        val list = ui.row()
        games.take(10).forEach { game ->
            val on = game == selected
            val ring = FrameLayout(ui.ctx)
            val gap = ui.dp(4)
            ring.setPadding(gap, gap, gap, gap)
            ui.tappable(
                ring,
                20,
                ui.round(Color.TRANSPARENT, 20, if (on) ui.primary else 0, if (on) 3 else 0)
            ) { pick(game) }
            ring.setOnLongClickListener {
                actions.openPage(game)
                true
            }
            val art = android.widget.ImageView(ui.ctx)
            art.scaleType = android.widget.ImageView.ScaleType.CENTER_CROP
            CoverAdapter.clip(ui, art, 16)
            CoverAdapter.showCover(ui, art, game)
            ring.addView(art, FrameLayout.LayoutParams(ui.dp(56), ui.dp(56)))
            ring.isSelected = on
            ring.contentDescription = ui.str(R.string.cashew_show_game, game.title)
            list.addView(ring, ui.wrap().apply { marginEnd = ui.dp(6) })
        }
        return HorizontalScrollView(ui.ctx).apply {
            isHorizontalScrollBarEnabled = false
            overScrollMode = View.OVER_SCROLL_NEVER
            addView(list)
        }
    }

    fun summary(title: Int, count: Int): View = ui.row().apply {
        addView(ui.text(ui.str(title), 20, ui.text, 700), ui.weight())
        addView(
            ui.text(ui.ctx.resources.getQuantityString(R.plurals.cashew_games, count, count), 13, ui.text2, 500),
            ui.wrap()
        )
    }

    /** Uma célula da barra de baixo: ícone sobre a palavra */
    fun dockCell(icon: Int, label: Int, run: () -> Unit): View {
        val c = ui.column()
        c.gravity = Gravity.CENTER
        c.minimumWidth = ui.dp(76)
        c.minimumHeight = ui.dp(52)
        c.setPadding(ui.dp(8), ui.dp(7), ui.dp(8), ui.dp(6))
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

    fun dock(vararg cells: View): LinearLayout = ui.row().apply {
        background = ui.round(ui.tint, 24, ui.stroke, 1)
        elevation = ui.dp(8).toFloat()
        val e = ui.dp(4)
        setPadding(e, e, e, e)
        cells.forEach { addView(it) }
    }
}
