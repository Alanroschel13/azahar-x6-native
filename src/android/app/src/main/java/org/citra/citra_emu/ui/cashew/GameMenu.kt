// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Color
import android.util.AttributeSet
import android.view.Gravity
import android.view.View
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import androidx.core.graphics.ColorUtils
import com.google.android.material.materialswitch.MaterialSwitch
import org.citra.citra_emu.R

/**
 * O menu dentro do jogo do Cashew Native (ingame/GameMenu): a folha à esquerda com a capa, o nome e há quanto tempo
 * se joga, linhas compactas que abrem páginas ali mesmo, e Fechar embaixo com a confirmação no lugar.
 */
class GameMenu @JvmOverloads constructor(context: Context, attrs: AttributeSet? = null) :
    LinearLayout(context, attrs) {
    /** Uma linha: ação, página ([page]), chave ou opção de uma lista ([checked] e [radio]) */
    class Entry(
        val icon: Int,
        val name: CharSequence,
        val value: CharSequence? = null,
        val page: Boolean = false,
        val checked: Boolean? = null,
        val radio: Boolean = false,
        val enabled: Boolean = true,
        val run: () -> Unit
    )

    private class Page(val title: CharSequence, val build: () -> List<Entry?>)

    private val ui = Ui(context)
    private val header = FrameLayout(context)
    private val list = ui.column()
    private val scroll = ScrollView(context)
    private val foot = FrameLayout(context)
    private val pages = ArrayList<Page>()

    private var title: CharSequence = ""
    private var cover: Bitmap? = null
    private var playing: () -> CharSequence = { "" }
    private var home: () -> List<Entry?> = { emptyList() }

    /** Fechar foi tocado, desistiu, confirmou */
    var onAskStop: () -> Unit = {}
    var onKeepPlaying: () -> Unit = {}
    var onStop: () -> Unit = {}
    private var asking = false

    init {
        orientation = VERTICAL
        isClickable = true
        setBackgroundColor(ColorUtils.setAlphaComponent(ui.bg, 0xF5))
        setPadding(ui.dp(10), ui.dp(12), ui.dp(10), ui.dp(10))
        addView(header, ui.fill())
        addView(hairline())
        scroll.isVerticalScrollBarEnabled = false
        scroll.isVerticalFadingEdgeEnabled = true
        scroll.setFadingEdgeLength(ui.dp(24))
        scroll.addView(list, LayoutParams(Ui.MATCH, Ui.WRAP))
        addView(scroll, LayoutParams(Ui.MATCH, 0, 1f))
        addView(hairline())
        addView(foot, ui.fill())
        showFoot()
    }

    fun setup(title: CharSequence, cover: Bitmap?, playing: () -> CharSequence, home: () -> List<Entry?>) {
        this.title = title
        this.cover = cover
        this.playing = playing
        this.home = home
        reload()
    }

    /** Abre uma página por cima da atual */
    fun open(title: CharSequence, build: () -> List<Entry?>) {
        pages.add(Page(title, build))
        reload()
        scroll.scrollTo(0, 0)
        focusFirst()
    }

    /** Volta uma página; falso se já estava na primeira */
    fun back(): Boolean {
        if (asking) {
            keepPlaying()
            return true
        }
        if (pages.isEmpty()) return false
        pages.removeAt(pages.size - 1)
        reload()
        scroll.scrollTo(0, 0)
        focusFirst()
        return true
    }

    /** O menu fechou: a próxima vez começa do início */
    fun closed() {
        if (asking) keepPlaying()
        pages.clear()
        reload()
        scroll.scrollTo(0, 0)
    }

    /** Lê de novo os valores da página atual, sem perder o lugar */
    fun reload() {
        val at = (0 until list.childCount).firstOrNull { list.getChildAt(it).hasFocus() }
        val page = pages.lastOrNull()
        header.removeAllViews()
        header.addView(if (page == null) gameHeader() else pageHeader(page.title))
        list.removeAllViews()
        (page?.build ?: home)().forEach { e ->
            if (e == null) list.addView(hairline()) else list.addView(row(e), ui.fill(2))
        }
        if (at != null) list.getChildAt(at.coerceAtMost(list.childCount - 1))?.requestFocus()
    }

    fun focusFirst() {
        if (!isInTouchMode) list.getChildAt(0)?.requestFocus()
    }

    private fun hairline() = View(context).apply {
        setBackgroundColor(ui.stroke)
        layoutParams = LayoutParams(Ui.MATCH, ui.dp(1)).apply {
            setMargins(ui.dp(6), ui.dp(6), ui.dp(6), ui.dp(6))
        }
    }

    private fun gameHeader(): View {
        val row = ui.row()
        row.setPadding(ui.dp(6), 0, ui.dp(6), ui.dp(4))
        val art = ImageView(context)
        art.scaleType = ImageView.ScaleType.CENTER_CROP
        CoverAdapter.clip(ui, art, 12)
        if (cover != null) art.setImageBitmap(cover) else art.setImageResource(R.drawable.no_icon)
        row.addView(art, LayoutParams(ui.dp(52), ui.dp(52)))
        val col = ui.column()
        col.addView(ui.ellipsized(ui.text(title, 16, ui.text, 700), 2))
        col.addView(ui.text(playing(), 13, ui.text2), ui.fill(3))
        row.addView(col, ui.weight(12))
        return row
    }

    private fun pageHeader(name: CharSequence): View {
        val row = ui.row()
        row.minimumHeight = ui.dp(48)
        row.addView(ui.iconButton(R.drawable.ic_cw_back, R.string.back) { back() })
        row.addView(ui.ellipsized(ui.text(name, 18, ui.text, 700), 1), ui.weight(8))
        return row
    }

    private fun row(e: Entry): View {
        val row = ui.row()
        row.minimumHeight = ui.dp(48)
        row.setPadding(ui.dp(8), ui.dp(6), ui.dp(8), ui.dp(6))
        if (e.icon != 0) row.addView(ui.tileIcon(ui.icon(e.icon), 32, 10, 20))
        val col = ui.column()
        col.addView(ui.ellipsized(ui.text(e.name, 15, ui.text, 500), 2))
        if (!e.value.isNullOrEmpty()) col.addView(ui.ellipsized(ui.text(e.value, 13, ui.text2), 2), ui.fill(2))
        row.addView(col, ui.weight(if (e.icon != 0) 12 else 4))
        when {
            e.radio -> if (e.checked == true) {
                row.addView(ui.image(ui.tinted(R.drawable.pi_check, ui.primary), 20))
            }

            e.checked != null -> row.addView(
                MaterialSwitch(context).apply {
                    isChecked = e.checked
                    isClickable = false
                    isFocusable = false
                    importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
                }
            )

            e.page -> row.addView(ui.image(ui.tinted(R.drawable.ic_cw_chevron, ui.text2), 18))
        }
        val fill = ui.round(if (e.radio && e.checked == true) ui.card else Color.TRANSPARENT, 12)
        ui.tappable(row, 12, fill) {
            e.run()
            if (isShown) reload()
        }
        if (e.checked != null) {
            row.accessibilityDelegate = object : AccessibilityDelegate() {
                override fun onInitializeAccessibilityNodeInfo(host: View, info: AccessibilityNodeInfo) {
                    super.onInitializeAccessibilityNodeInfo(host, info)
                    info.className = if (e.radio) "android.widget.RadioButton" else "android.widget.Switch"
                    info.isCheckable = true
                    @Suppress("DEPRECATION")
                    info.isChecked = e.checked
                }
            }
        }
        ui.setEnabled(row, e.enabled)
        return row
    }

    private fun showFoot() {
        foot.removeAllViews()
        if (!asking) {
            val row = ui.row()
            row.minimumHeight = ui.dp(48)
            row.setPadding(ui.dp(8), ui.dp(4), ui.dp(8), ui.dp(4))
            row.addView(ui.tileIcon(ui.tinted(R.drawable.ic_cw_close, ui.danger), 32, 10, 18))
            row.addView(ui.text(ui.str(R.string.emulation_close_game), 15, ui.danger, 500), ui.weight(12))
            ui.tappable(row, 12) {
                asking = true
                onAskStop()
                showFoot()
            }
            ui.role(row, "android.widget.Button")
            foot.addView(row)
            return
        }
        val col = ui.column()
        col.setPadding(ui.dp(6), ui.dp(4), ui.dp(6), ui.dp(4))
        col.addView(ui.text(ui.str(R.string.cashew_stop_ask), 15, ui.text, 700))
        ui.add(col, ui.text(ui.str(R.string.cashew_stop_text), 13, ui.text2), 3)
        val keep = ui.button(ui.str(R.string.cashew_keep_playing), Ui.Kind.TONAL) { keepPlaying() }
        val stop = ui.button(ui.str(R.string.cashew_stop), Ui.Kind.DANGER) { onStop() }
        ui.add(col, ui.pair(keep, stop), 10)
        foot.addView(col)
        if (!isInTouchMode) keep.requestFocus()
    }

    private fun keepPlaying() {
        asking = false
        onKeepPlaying()
        showFoot()
    }
}
