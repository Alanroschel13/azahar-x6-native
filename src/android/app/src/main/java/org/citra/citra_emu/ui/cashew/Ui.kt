// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.content.Context
import android.content.res.ColorStateList
import android.graphics.Paint
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.Drawable
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.RippleDrawable
import android.graphics.drawable.StateListDrawable
import android.os.Build
import android.text.SpannableStringBuilder
import android.text.Spanned
import android.text.TextUtils
import android.text.style.ReplacementSpan
import android.util.TypedValue
import android.view.ContextThemeWrapper
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.accessibility.AccessibilityNodeInfo
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import androidx.annotation.AttrRes
import androidx.annotation.DrawableRes
import androidx.annotation.StringRes
import androidx.annotation.StyleRes
import androidx.core.content.ContextCompat
import androidx.core.graphics.ColorUtils
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.updatePadding
import com.google.android.material.R as MaterialR
import com.google.android.material.color.MaterialColors
import com.google.android.material.materialswitch.MaterialSwitch
import org.citra.citra_emu.R

/**
 * As peças da interface do Cashew Native (dev.peanuts.ui.PUi), com as mesmas medidas: cartões com raio de 20dp,
 * linhas com ladrilho de ícone, botões de 48dp, rótulos em caixa alta. As cores são lidas do tema, então as outras
 * cores do menu "Tema e cor", o Material You e o fundo preto continuam valendo.
 */
class Ui(val ctx: Context) {
    enum class Kind { PRIMARY, TONAL, SOFT, DANGER, QUIET }

    private val density = ctx.resources.displayMetrics.density

    val bg = color(MaterialR.attr.colorSurface)
    val card = color(MaterialR.attr.colorSurfaceContainer)
    val tint = color(MaterialR.attr.colorSurfaceContainerHigh)
    val stroke = color(MaterialR.attr.colorSurfaceContainerHighest)
    val primary = color(MaterialR.attr.colorPrimary)
    val onPrimary = color(MaterialR.attr.colorOnPrimary)
    val text = color(MaterialR.attr.colorOnSurface)
    val text2 = color(MaterialR.attr.colorOnSurfaceVariant)
    val accent = color(MaterialR.attr.colorSecondary)
    val leaf = color(MaterialR.attr.colorTertiary)
    val onLeaf = color(MaterialR.attr.colorOnTertiary)
    val danger = ColorUtils.blendARGB(color(MaterialR.attr.colorError), 0xFFFF9DB0.toInt(), 0.5f)
    val dangerTint = ColorUtils.blendARGB(card, danger, 0.2f)

    fun color(@AttrRes attr: Int): Int = MaterialColors.getColor(ctx, attr, Color.MAGENTA)

    fun dp(v: Number): Int = Math.round(v.toFloat() * density)

    fun str(@StringRes id: Int, vararg args: Any): String = ctx.getString(id, *args)

    // ---- Desenhos ----

    fun round(fill: Int, radiusDp: Number, strokeColor: Int = 0, strokeDp: Number = 0): GradientDrawable =
        GradientDrawable().apply {
            setColor(fill)
            cornerRadius = radiusDp.toFloat() * density
            if (strokeDp.toFloat() > 0f) setStroke(dp(strokeDp).coerceAtLeast(1), strokeColor)
        }

    fun ripple(content: Drawable?, radiusDp: Number): Drawable = RippleDrawable(
        ColorStateList.valueOf(ColorUtils.setAlphaComponent(text, 36)),
        content,
        round(Color.WHITE, radiusDp)
    )

    /** Toque com onda e, com controle, um anel manga em volta do que tem o foco */
    fun <V : View> tappable(v: V, radiusDp: Number, fill: Drawable? = null, onClick: (View) -> Unit): V {
        v.background = ripple(fill ?: round(Color.TRANSPARENT, radiusDp), radiusDp)
        v.isFocusable = true
        v.isClickable = true
        v.foreground = StateListDrawable().apply {
            addState(
                intArrayOf(android.R.attr.state_focused),
                round(Color.TRANSPARENT, radiusDp, accent, 2.5f)
            )
        }
        v.setOnClickListener(onClick)
        return v
    }

    fun icon(@DrawableRes id: Int, @StyleRes style: Int = R.style.Cashew_Icon): Drawable? =
        ContextCompat.getDrawable(ContextThemeWrapper(ctx, style), id)?.mutate()

    fun tinted(@DrawableRes id: Int, color: Int): Drawable? =
        ContextCompat.getDrawable(ctx, id)?.mutate()?.apply { setTint(color) }

    fun image(d: Drawable?, sizeDp: Number): ImageView = ImageView(ctx).apply {
        setImageDrawable(d)
        scaleType = ImageView.ScaleType.FIT_CENTER
        layoutParams = LinearLayout.LayoutParams(dp(sizeDp), dp(sizeDp))
        importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
    }

    // ---- Texto ----

    fun text(s: CharSequence?, sp: Number, color: Int = text, weight: Int = 400): TextView =
        TextView(ctx).apply {
            text = s
            setTextSize(TypedValue.COMPLEX_UNIT_SP, sp.toFloat())
            setTextColor(color)
            typeface = face(weight)
            includeFontPadding = false
            setLineSpacing(dp(2).toFloat(), 1f)
        }

    fun face(weight: Int): Typeface = if (Build.VERSION.SDK_INT >= 28) {
        Typeface.create(Typeface.DEFAULT, weight, false)
    } else if (weight >= 600) {
        Typeface.DEFAULT_BOLD
    } else {
        Typeface.DEFAULT
    }

    fun title(s: CharSequence) = text(s, 24, text, 800).apply {
        letterSpacing = -0.01f
        heading(this)
    }

    fun heading(s: CharSequence) = text(s, 18, text, 700).apply { heading(this) }

    fun small(s: CharSequence?) = text(s, 13, text2)

    fun section(s: CharSequence) = text(s, 12, text2, 700).apply {
        isAllCaps = true
        letterSpacing = 0.08f
        setPadding(dp(4), 0, dp(4), 0)
        heading(this)
    }

    fun chip(s: CharSequence, fill: Int = tint, ink: Int = text) = text(s, 12, ink, 600).apply {
        background = round(fill, 999)
        setPadding(dp(10), dp(5), dp(10), dp(5))
        maxLines = 1
        ellipsize = TextUtils.TruncateAt.END
    }

    fun ellipsized(t: TextView, lines: Int) = t.apply {
        maxLines = lines
        ellipsize = TextUtils.TruncateAt.END
    }

    private fun heading(v: View) = ViewCompat.setAccessibilityHeading(v, true)

    // ---- Caixas ----

    fun column() = LinearLayout(ctx).apply { orientation = LinearLayout.VERTICAL }

    fun row() = LinearLayout(ctx).apply {
        orientation = LinearLayout.HORIZONTAL
        gravity = Gravity.CENTER_VERTICAL
    }

    fun fill(topDp: Number = 0) = LinearLayout.LayoutParams(MATCH, WRAP).apply { topMargin = dp(topDp) }

    fun wrap(startDp: Number = 0) = LinearLayout.LayoutParams(WRAP, WRAP).apply { marginStart = dp(startDp) }

    fun weight(startDp: Number = 0) = LinearLayout.LayoutParams(0, WRAP, 1f).apply { marginStart = dp(startDp) }

    fun <V : View> add(box: LinearLayout, v: V, topDp: Number = 0): V {
        box.addView(v, fill(topDp))
        return v
    }

    fun card(paddingDp: Number = 18) = column().apply {
        background = round(card, 20, stroke, 1)
        setPadding(dp(paddingDp), dp(paddingDp), dp(paddingDp), dp(paddingDp))
        clipToOutline = true
    }

    fun listCard() = card(6)

    // ---- Botões ----

    fun button(label: CharSequence, kind: Kind, @DrawableRes icon: Int = 0, onClick: (View) -> Unit): TextView {
        val ink = when (kind) {
            Kind.PRIMARY -> onPrimary
            Kind.TONAL, Kind.SOFT -> text
            Kind.DANGER -> danger
            Kind.QUIET -> accent
        }
        val fill = when (kind) {
            Kind.PRIMARY -> round(primary, 14)
            Kind.TONAL -> round(tint, 14)
            Kind.SOFT -> round(Color.TRANSPARENT, 14, stroke, 1.5f)
            Kind.DANGER -> round(dangerTint, 14)
            Kind.QUIET -> round(Color.TRANSPARENT, 14)
        }
        val b = text(label, 15, ink, if (kind == Kind.PRIMARY) 700 else 600)
        b.gravity = Gravity.CENTER
        b.minHeight = dp(48)
        b.minWidth = dp(48)
        b.maxLines = 1
        b.ellipsize = TextUtils.TruncateAt.END
        val side = dp(if (kind == Kind.QUIET) 12 else 18)
        b.setPadding(side, dp(8), side, dp(8))
        if (icon != 0) {
            val d = if (kind == Kind.PRIMARY || kind == Kind.DANGER) tinted(icon, ink) else icon(icon)
            d?.setBounds(0, 0, dp(20), dp(20))
            if (d != null) {
                // O ícone anda junto da palavra, no meio do botão
                b.text = SpannableStringBuilder("\uFFFC  ").append(label).apply {
                    setSpan(CenteredIcon(d), 0, 1, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
                }
                b.contentDescription = label
            }
        }
        tappable(b, 14, fill, onClick)
        role(b, "android.widget.Button")
        return b
    }

    fun iconButton(@DrawableRes icon: Int, @StringRes label: Int, onClick: (View) -> Unit): ImageView {
        val b = ImageView(ctx)
        b.setImageDrawable(tinted(icon, text))
        b.scaleType = ImageView.ScaleType.CENTER
        b.contentDescription = str(label)
        tappable(b, 14, null, onClick)
        role(b, "android.widget.Button")
        b.layoutParams = LinearLayout.LayoutParams(dp(44), dp(44))
        return b
    }

    fun role(v: View, name: String) {
        v.accessibilityDelegate = object : View.AccessibilityDelegate() {
            override fun onInitializeAccessibilityNodeInfo(host: View, info: AccessibilityNodeInfo) {
                super.onInitializeAccessibilityNodeInfo(host, info)
                info.className = name
            }
        }
    }

    fun pair(a: View, b: View) = row().apply {
        addView(a, weight())
        addView(b, weight(10))
    }

    fun setEnabled(v: View, on: Boolean) {
        v.isEnabled = on
        v.alpha = if (on) 1f else 0.42f
    }

    // ---- Linhas ----

    /** Uma linha de ajuste: ladrilho com ícone, nome, valor embaixo e seta (ou uma chave) */
    inner class Row(
        @DrawableRes icon: Int,
        name: CharSequence,
        value: CharSequence? = null,
        chevron: Boolean = true,
        dangerous: Boolean = false,
        onClick: (View) -> Unit
    ) {
        val valueView = ellipsized(small(value), 2)
        val view: LinearLayout = row()
        private var switch: MaterialSwitch? = null

        init {
            view.minimumHeight = dp(60)
            view.setPadding(dp(10), dp(8), dp(12), dp(8))
            view.addView(
                tileIcon(if (dangerous) tinted(icon, danger) else icon(icon), 40, 12, 22)
            )
            val col = column()
            col.setPadding(dp(14), 0, dp(8), 0)
            col.addView(ellipsized(text(name, 16, if (dangerous) danger else text, 600), 2))
            col.addView(valueView, fill(3))
            view.addView(col, weight())
            if (chevron) view.addView(image(tinted(R.drawable.ic_cw_chevron, text2), 20))
            tappable(view, 14, null, onClick)
            role(view, "android.widget.Button")
            value(value)
        }

        fun value(s: CharSequence?): Row {
            valueView.text = s
            valueView.visibility = if (s.isNullOrEmpty()) View.GONE else View.VISIBLE
            return this
        }

        fun switch(on: Boolean, changed: (Boolean) -> Unit): Row {
            val s = MaterialSwitch(ctx)
            s.isChecked = on
            s.isClickable = false
            s.isFocusable = false
            view.addView(s)
            view.setOnClickListener {
                s.isChecked = !s.isChecked
                changed(s.isChecked)
            }
            switch = s
            return this
        }

        fun enabled(on: Boolean): Row {
            setEnabled(view, on)
            return this
        }
    }

    fun tileIcon(d: Drawable?, sizeDp: Int, radiusDp: Int, iconDp: Int) = FrameLayout(ctx).apply {
        background = round(tint, radiusDp)
        addView(image(d, iconDp), FrameLayout.LayoutParams(dp(iconDp), dp(iconDp), Gravity.CENTER))
        layoutParams = LinearLayout.LayoutParams(dp(sizeDp), dp(sizeDp))
    }

    /** Um grupo de linhas: rótulo e cartão */
    fun group(box: LinearLayout, @StringRes label: Int, topDp: Number, vararg rows: Row): LinearLayout {
        if (label != 0) add(box, section(str(label)), topDp)
        val c = listCard()
        rows.forEach { c.addView(it.view, fill()) }
        return add(box, c, if (label != 0) 8 else topDp)
    }

    /** Escolha entre poucas opções, lado a lado */
    fun segmented(labels: List<String>, selected: Int, pick: (Int) -> Unit): View {
        val track = row()
        track.background = round(tint, 14, stroke, 1)
        track.setPadding(dp(3), dp(3), dp(3), dp(3))
        labels.forEachIndexed { i, s ->
            val on = i == selected
            val t = text(s, 14, if (on) onPrimary else text, 700)
            t.gravity = Gravity.CENTER
            t.minHeight = dp(40)
            t.setPadding(dp(14), 0, dp(14), 0)
            tappable(t, 11, round(if (on) primary else Color.TRANSPARENT, 11)) { pick(i) }
            t.isSelected = on
            role(t, "android.widget.RadioButton")
            track.addView(t, LinearLayout.LayoutParams(0, WRAP, 1f))
        }
        return track
    }

    /** Fila de chips de filtro que rola para o lado */
    fun filters(labels: List<String>, selected: Int, pick: (Int) -> Unit): View {
        val line = row()
        labels.forEachIndexed { i, s ->
            val on = i == selected
            val t = text(s, 14, if (on) onPrimary else text2, 700)
            t.gravity = Gravity.CENTER
            t.minHeight = dp(40)
            t.setPadding(dp(16), 0, dp(16), 0)
            tappable(t, 20, round(if (on) primary else tint, 20)) { pick(i) }
            t.isSelected = on
            line.addView(t, wrap(if (i == 0) 0 else 8))
        }
        return HorizontalScrollView(ctx).apply {
            isHorizontalScrollBarEnabled = false
            overScrollMode = View.OVER_SCROLL_NEVER
            clipToPadding = false
            addView(line)
        }
    }

    // ---- Páginas ----

    /** Cabeçalho de página: voltar, título e o que vier à direita */
    fun header(title: CharSequence, onBack: (() -> Unit)?, vararg trailing: View): LinearLayout {
        val h = row()
        h.minimumHeight = dp(56)
        if (onBack != null) h.addView(iconButton(R.drawable.ic_cw_back, R.string.back) { onBack() })
        val t = ellipsized(title(title), 1)
        t.setPadding(dp(if (onBack != null) 10 else 0), 0, dp(8), 0)
        h.addView(t, weight())
        trailing.forEach { h.addView(it) }
        return h
    }

    val gutter: Int get() = dp(if (ctx.resources.configuration.screenWidthDp < 360) 16 else 20)

    /** Uma página: cabeçalho fixo e conteúdo que rola, com as margens das barras do sistema e do recorte da câmera */
    inner class Page(title: CharSequence, onBack: (() -> Unit)?, maxWidthDp: Int = 640, vararg trailing: View) {
        val root = column()
        val header = header(title, onBack, *trailing)
        val body = column()
        val scroll = ScrollView(ctx)

        init {
            root.setBackgroundColor(bg)
            root.addView(header, LinearLayout.LayoutParams(MATCH, WRAP))
            val holder = CenteredColumn(ctx, dp(maxWidthDp))
            holder.addView(body, FrameLayout.LayoutParams(MATCH, WRAP, Gravity.CENTER_HORIZONTAL))
            scroll.addView(holder, ViewGroup.LayoutParams(MATCH, WRAP))
            scroll.clipToPadding = false
            scroll.isVerticalScrollBarEnabled = false
            root.addView(scroll, LinearLayout.LayoutParams(MATCH, 0, 1f))
            header.setPadding(gutter - dp(10), 0, gutter - dp(6), 0)
            insets(root) { l, t, r, b ->
                root.setPadding(l, t + dp(4), r, 0)
                body.updatePadding(left = gutter, top = dp(8), right = gutter)
                scroll.updatePadding(bottom = b + dp(24))
            }
        }
    }

    /** Barras do sistema e recorte da câmera, juntos */
    fun insets(v: View, apply: (Int, Int, Int, Int) -> Unit) {
        apply(0, 0, 0, 0)
        ViewCompat.setOnApplyWindowInsetsListener(v) { _, w ->
            val i = w.getInsets(
                WindowInsetsCompat.Type.systemBars() or WindowInsetsCompat.Type.displayCutout()
            )
            val ime = w.getInsets(WindowInsetsCompat.Type.ime()).bottom
            apply(i.left, i.top, i.right, maxOf(i.bottom, ime))
            w
        }
        if (v.isAttachedToWindow) ViewCompat.requestApplyInsets(v)
    }

    companion object {
        const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
        const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT
        const val GAP = 12
        const val SECTION_GAP = 24
    }
}

/** Segura o conteúdo numa largura confortável em telas largas */
class CenteredColumn(context: Context, private val maxWidthPx: Int) : FrameLayout(context) {
    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        val w = MeasureSpec.getSize(widthMeasureSpec)
        val side = ((w - maxWidthPx) / 2).coerceAtLeast(0)
        setPadding(side, paddingTop, side, paddingBottom)
        super.onMeasure(widthMeasureSpec, heightMeasureSpec)
    }
}

/** Uma capa quadrada: a altura segue a largura */
class SquareImageView(context: Context) : androidx.appcompat.widget.AppCompatImageView(context) {
    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) =
        super.onMeasure(widthMeasureSpec, widthMeasureSpec)
}

/** Ícone no meio da altura da letra, sem mudar a altura da linha (o ImageSpan empurra o texto para baixo) */
private class CenteredIcon(private val icon: Drawable) : ReplacementSpan() {
    override fun getSize(
        paint: Paint,
        text: CharSequence?,
        start: Int,
        end: Int,
        fm: Paint.FontMetricsInt?
    ): Int = icon.bounds.width()

    override fun draw(
        canvas: Canvas,
        text: CharSequence?,
        start: Int,
        end: Int,
        x: Float,
        top: Int,
        y: Int,
        bottom: Int,
        paint: Paint
    ) {
        val fm = paint.fontMetrics
        val middle = y + (fm.ascent + fm.descent) / 2
        canvas.save()
        canvas.translate(x, middle - icon.bounds.height() / 2f)
        icon.draw(canvas)
        canvas.restore()
    }
}
