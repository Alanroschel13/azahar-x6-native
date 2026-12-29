// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.graphics.Color
import android.graphics.Outline
import android.graphics.drawable.InsetDrawable
import android.graphics.drawable.LayerDrawable
import android.graphics.drawable.StateListDrawable
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.ViewOutlineProvider
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.recyclerview.widget.DiffUtil
import androidx.recyclerview.widget.ListAdapter
import androidx.recyclerview.widget.RecyclerView
import org.citra.citra_emu.R
import org.citra.citra_emu.model.Game

/** Os jogos em capas (com ou sem nome) ou em linhas, toque abre a página, segurar inicia o jogo */
class CoverAdapter(
    private val ui: Ui,
    private val actions: GameActions,
    private val onFavorite: (Game) -> Unit
) : ListAdapter<Game, CoverAdapter.Cell>(Diff) {
    var view = LibraryView.GRID
        set(value) {
            if (field == value) return
            field = value
            notifyItemRangeChanged(0, itemCount)
        }

    abstract class Cell(v: View) : RecyclerView.ViewHolder(v) {
        abstract fun bind(game: Game)
    }

    override fun getItemViewType(position: Int): Int = when (view) {
        LibraryView.LIST -> LINE
        LibraryView.COVERS -> COVER_ONLY
        else -> COVER_NAMED
    }

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Cell =
        if (viewType == LINE) LineCell() else CoverCell(viewType == COVER_NAMED)

    override fun onBindViewHolder(holder: Cell, position: Int) = holder.bind(getItem(position))

    private fun touch(v: View, game: Game) {
        v.setOnClickListener { actions.openPage(game) }
        // Toque longo: um menu rápido, para não abrir um jogo sem querer
        v.setOnLongClickListener {
            quick(game)
            true
        }
    }

    private fun quick(game: Game) {
        val liked = actions.isFavorite(game)
        Sheets.show(
            ui.ctx,
            GameActions.title(game),
            listOf(
                Sheets.Item(R.drawable.ic_cw_play, ui.str(R.string.cashew_home_play)) { actions.play(game) },
                Sheets.Item(R.drawable.pi_game, ui.str(R.string.cw_game_page)) { actions.openPage(game) },
                Sheets.Item(
                    if (liked) R.drawable.cw_liked else R.drawable.cw_heart,
                    ui.str(if (liked) R.string.cw_unlike else R.string.cw_like)
                ) {
                    onFavorite(game)
                    currentList.indexOf(game).takeIf { it >= 0 }?.let { notifyItemChanged(it) }
                }
            )
        )
    }

    private fun describe(game: Game) = listOf(GameActions.title(game), game.company)
        .filter { it.isNotEmpty() }.joinToString(", ")

    private inner class CoverCell(named: Boolean) : Cell(ui.column()) {
        private val art = SquareImageView(ui.ctx)
        private val mark = mark()
        private val name: TextView? =
            if (named) ui.ellipsized(ui.text("", 14, ui.text, 600), 2) else null
        private val frame = FrameLayout(ui.ctx)
        // Só aparece nos favoritos; marcar e desmarcar ficam no toque longo e na página do jogo
        private val favorite = ImageView(ui.ctx).apply {
            importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
        }
        private val time = if (named) ui.small("") else null

        private fun updateFavorite(game: Game) {
            favorite.setImageResource(R.drawable.cw_liked)
            favorite.visibility = if (actions.isFavorite(game)) View.VISIBLE else View.GONE
        }

        init {
            val p = ui.dp(4)
            art.scaleType = ImageView.ScaleType.CENTER_CROP
            clip(art, 16)
            frame.setPadding(p, p, p, p)
            frame.addView(art, FrameLayout.LayoutParams(Ui.MATCH, Ui.WRAP))
            frame.addView(
                mark,
                FrameLayout.LayoutParams(ui.dp(26), ui.dp(26), Gravity.TOP or Gravity.END).apply {
                    setMargins(0, ui.dp(6), ui.dp(6), 0)
                }
            )
            frame.addView(
                favorite,
                FrameLayout.LayoutParams(ui.dp(30), ui.dp(30), Gravity.TOP or Gravity.START).apply {
                    setMargins(ui.dp(9), ui.dp(9), 0, 0)
                }
            )
            val ring = StateListDrawable()
            ring.addState(
                intArrayOf(android.R.attr.state_focused),
                ui.round(Color.TRANSPARENT, 20, ui.primary, 3)
            )
            frame.foreground = LayerDrawable(
                arrayOf(InsetDrawable(ui.ripple(null, 16), p), ring)
            )
            frame.isFocusable = true
            frame.isClickable = true
            frame.setOnFocusChangeListener { _, on ->
                name?.setTextColor(if (on) ui.primary else ui.text)
                val s = if (on) 1.04f else 1f
                art.animate().scaleX(s).scaleY(s).setDuration(140).start()
            }
            val col = itemView as LinearLayout
            col.addView(frame, ui.fill())
            name?.let {
                it.importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
                val lp = ui.fill()
                lp.setMargins(p, p, p, 0)
                col.addView(it, lp)
            }
            time?.let { col.addView(it, ui.fill(2).apply { marginStart = p }) }
            val side = ui.dp(2)
            col.layoutParams = RecyclerView.LayoutParams(Ui.MATCH, Ui.WRAP).apply {
                setMargins(side, 0, side, ui.dp(if (named) 16 else 4))
            }
        }

        override fun bind(game: Game) {
            showCover(ui, art, game)
            name?.text = GameActions.title(game)
            time?.apply {
                text = GameActions.playTime(game)
                visibility = if (text.isNullOrEmpty()) View.GONE else View.VISIBLE
            }
            updateFavorite(game)
            mark.visibility = if (actions.isInserted(game)) View.VISIBLE else View.GONE
            frame.contentDescription = describe(game) +
                (if (actions.isFavorite(game)) ", " + ui.str(R.string.cw_favorites) else "")
            touch(frame, game)
        }
    }

    private inner class LineCell : Cell(ui.row()) {
        private val art = ImageView(ui.ctx)
        private val name = ui.ellipsized(ui.text("", 16, ui.text, 600), 1)
        private val line = ui.ellipsized(ui.text("", 13, ui.text2, 500), 1)
        private val time = ui.text("", 13, ui.text, 600)
        private val clock = ui.image(ui.icon(R.drawable.pi_clock, R.style.Cashew_Icon_Quiet), 16)
        private val mark = mark()

        init {
            val row = itemView as LinearLayout
            row.minimumHeight = ui.dp(70)
            row.setPadding(ui.dp(9), ui.dp(8), ui.dp(14), ui.dp(8))
            ui.tappable(row, 18, ui.round(ui.card, 18, ui.stroke, 1)) {}
            art.scaleType = ImageView.ScaleType.CENTER_CROP
            clip(art, 12)
            row.addView(art, LinearLayout.LayoutParams(ui.dp(52), ui.dp(52)))
            val words = ui.column()
            words.setPadding(ui.dp(14), 0, ui.dp(10), 0)
            words.addView(name)
            words.addView(line, ui.fill(3))
            row.addView(words, ui.weight())
            row.addView(mark, LinearLayout.LayoutParams(ui.dp(26), ui.dp(26)).apply { marginEnd = ui.dp(10) })
            row.addView(clock)
            row.addView(time, ui.wrap(6))
            row.layoutParams = RecyclerView.LayoutParams(Ui.MATCH, Ui.WRAP).apply {
                setMargins(ui.dp(4), 0, ui.dp(4), ui.dp(10))
            }
        }

        override fun bind(game: Game) {
            showCover(ui, art, game)
            name.text = GameActions.title(game)
            line.text = game.company.ifEmpty { game.fileType }
            val played = GameActions.playTime(game)
            time.text = played
            time.visibility = if (played == null) View.GONE else View.VISIBLE
            clock.visibility = time.visibility
            mark.visibility = if (actions.isInserted(game)) View.VISIBLE else View.GONE
            itemView.contentDescription = describe(game)
            touch(itemView, game)
        }
    }

    /** Cartucho inserido: a marca verde redonda no canto da capa */
    private fun mark() = ImageView(ui.ctx).apply {
        background = ui.round(ui.leaf, 999)
        setImageDrawable(ui.tinted(R.drawable.pi_cartridge, ui.onLeaf))
        val p = ui.dp(5)
        setPadding(p, p, p, p)
        contentDescription = ui.str(R.string.cashew_inserted)
    }

    private fun clip(v: View, radiusDp: Int) = clip(ui, v, radiusDp)

    private object Diff : DiffUtil.ItemCallback<Game>() {
        // The title is taken into account to support 3DSX, which all have the titleID 0.
        override fun areItemsTheSame(oldItem: Game, newItem: Game) =
            oldItem.titleId == newItem.titleId && oldItem.title == newItem.title

        override fun areContentsTheSame(oldItem: Game, newItem: Game) = oldItem == newItem
    }

    companion object {
        private const val COVER_NAMED = 1
        private const val COVER_ONLY = 2
        private const val LINE = 3

        fun clip(ui: Ui, v: View, radiusDp: Int) {
            v.outlineProvider = object : ViewOutlineProvider() {
                override fun getOutline(view: View, outline: Outline) =
                    outline.setRoundRect(0, 0, view.width, view.height, ui.dp(radiusDp).toFloat())
            }
            v.clipToOutline = true
        }

        fun showCover(ui: Ui, art: ImageView, game: Game) {
            val b = Covers.of(game)
            if (b != null) {
                art.setImageBitmap(b)
                art.background = null
            } else {
                art.setImageResource(R.drawable.no_icon)
                art.setBackgroundColor(ui.tint)
            }
        }
    }
}

enum class LibraryView(val key: String, val label: Int, val icon: Int) {
    GRID("grid", R.string.cashew_view_grid, R.drawable.pi_copies),
    LIST("list", R.string.cashew_view_list, R.drawable.pi_list),
    COVERS("covers", R.string.cashew_view_covers, R.drawable.pi_view_covers),
    CAROUSEL("carousel", R.string.cashew_view_carousel, R.drawable.pi_view_carousel)
}

enum class LibrarySort(val key: String, val label: Int, val icon: Int) {
    NAME("name", R.string.cashew_sort_name, R.drawable.pi_text),
    PLAYED("played", R.string.cashew_sort_played, R.drawable.pi_history),
    ADDED("added", R.string.cashew_sort_added, R.drawable.pi_add),
    TIME("time", R.string.cashew_sort_time, R.drawable.pi_clock)
}

enum class LibraryFilter(val label: Int) {
    ALL(R.string.cashew_filter_all),
    FAVORITES(R.string.cw_favorites),
    PLAYED(R.string.cashew_filter_played),
    ADDED(R.string.cashew_filter_added),
    INSTALLED(R.string.cashew_filter_installed)
}
