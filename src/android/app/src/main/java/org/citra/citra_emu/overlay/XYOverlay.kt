// Copyright Cashew 3DS Project. GPL-2.0-or-later.
package org.citra.citra_emu.overlay

import android.content.Context
import android.graphics.Canvas
import android.graphics.LinearGradient
import android.graphics.Paint
import android.graphics.RectF
import android.graphics.Shader
import android.graphics.Typeface
import android.view.MotionEvent
import android.view.View
import org.citra.citra_emu.NativeLibrary
import kotlin.math.min

/**
 * Interface de tela única do X/Y, redesenhada em código (nada é recortado da tela de baixo).
 * Um só espaço de 400 x 240 para desenhar e tocar. Os IDs de ação seguem xy/xy.h.
 */
internal class XYOverlay(private val host: View) {
    private val state = IntArray(69)
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val hits = ArrayList<Pair<RectF, Int>>()
    private var finger = -1
    private var down: Pair<RectF, Int>? = null
    private var stamp = 0
    private var scale = 1f
    private var dx = 0f
    private var dy = 0f
    private var selected = -1
    private var polling = false
    private val next = IntArray(69)
    private var party: List<Mon> = emptyList()
    private var partyRaw = ""
    private var partyTick = 0
    private var saveRaw = ""
    private var save = SaveData()

    /** Tela própria aberta por cima do menu: 0 nenhuma, 1 Bolsa, 2 Pokédex, 3 cartão, 4 resumo. */
    private var page = 0
    private var pocket = 0
    private var listTop = 0
    private var row = -1
    private var summaryTab = 0

    /** Bolsa, Pokédex e nome lidos do save que o jogo mantém na memória. */
    private class SaveData(
        val name: String = "", val seen: Int = 0, val caught: Int = 0, val dex: String = "",
        val bag: List<List<Pair<Int, Int>>> = List(5) { emptyList() }, val known: Boolean = false,
        val config: Int = -1
    )

    /** Opções escolhidas na tela própria: velocidade do texto (0..2), efeitos (0 ligados, 1 desligados), estilo (0 trocar, 1 fixo). */
    private val wanted = IntArray(3)
    private var scriptKind = 0
    private var battleCat = 1
    private var useIndex = 0
    private var busyLabel = "Aguarde…"

    /** Um Pokémon do time, como o motor nativo o leu da memória e conferiu pela soma de verificação. */
    private class Mon(
        val species: Int, val level: Int, val hp: Int, val maxHp: Int, val status: Int,
        val moves: IntArray, val pp: IntArray, val nickname: String, val trainer: String,
        val item: Int = 0, val ability: Int = 0, val nature: Int = -1, val exp: Int = 0,
        val stats: IntArray = IntArray(5)
    )

    private class MoveInfo(val name: String, val type: Int, val pp: Int)

    private val poll = object : Runnable {
        override fun run() {
            if (!host.isAttachedToWindow) {
                polling = false
                return
            }
            val active = NativeLibrary.cashewXYState(next)
            if (!active) next.fill(0)
            var changed = false
            if (active && next[0] in 2..5 && partyTick++ % 8 == 0) {
                val raw = NativeLibrary.cashewXYParty()
                if (raw != partyRaw) {
                    partyRaw = raw
                    party = parse(raw)
                    changed = true
                }
                val saved = NativeLibrary.cashewXYSave()
                if (saved != saveRaw) {
                    saveRaw = saved
                    save = parseSave(saved)
                    changed = true
                }
            }
            if (!state.contentEquals(next)) {
                val old = state[1]
                next.copyInto(state)
                if (state[1] != old) {
                    selected = -1
                    page = 0
                    row = -1
                    down = null
                    hits.clear()
                    partyTick = 0
                }
                changed = true
            }
            if (changed) host.invalidate()
            host.postDelayed(this, if (active) 32L else 120L)
        }
    }

    fun stop() {
        host.removeCallbacks(poll)
        polling = false
        hits.clear()
        finger = -1
        down = null
        state.fill(0)
    }

    fun draw(c: Canvas) {
        if (!polling) {
            polling = true
            host.post(poll)
        }
        hits.clear()
        if (state[0] == 0 || host.width == 0 || host.height == 0) return
        scale = min(host.width / 400f, host.height / 240f)
        dx = (host.width - 400 * scale) / 2
        dy = if (host.width < host.height) 0f else (host.height - 240 * scale) / 2
        c.save()
        c.translate(dx, dy)
        c.scale(scale, scale)
        when (state[0]) {
            1 -> chip(c, RectF(173f, 215f, 227f, 237f), 0, "X  Menu")
            2 -> if (state[2] and 4 != 0) busyScreen(c) else when (page) {
                1 -> bagScreen(c)
                8 -> targetPicker(c, false)
                2 -> dexScreen(c)
                3 -> cardScreen(c)
                5 -> { menu(c); saveDialog(c) }
                6 -> optionsScreen(c)
                else -> menu(c)
            }
            3 -> when {
                state[2] and 4 != 0 -> busyChip(c, busyLabel)
                page == 7 -> battleParty(c)
                page == 9 -> battleBag(c)
                page == 10 -> targetPicker(c, true)
                else -> commands(c)
            }
            4 -> moves(c)
            5 -> if (nativeParty()) { if (page == 4) summaryScreen(c) else partyScreen(c) }
        }
        c.restore()
    }

    /** Cena "Detalhe" fora da batalha e sem a Bolsa do jogo: é a Equipe nativa. */
    private fun nativeParty() = state[0] == 5 && state[2] == 0

    // ---------- dados ----------

    private fun parse(raw: String): List<Mon> = raw.lineSequence().mapNotNull { line ->
        val f = line.split('\t')
        if (f.size < 14) return@mapNotNull null
        val n = f.take(13).map { it.toIntOrNull() ?: return@mapNotNull null }
        val extra = f.drop(15).map { it.toIntOrNull() ?: 0 }
        Mon(n[0], n[1], n[2], n[3], n[4], IntArray(4) { n[5 + it] }, IntArray(4) { n[9 + it] }, f[13], f.getOrElse(14) { "" },
            extra.getOrElse(0) { 0 }, extra.getOrElse(1) { 0 }, if (extra.size > 2) extra[2] else -1, extra.getOrElse(3) { 0 },
            IntArray(5) { extra.getOrElse(4 + it) { 0 } })
    }.toList()

    private fun speciesName(id: Int): String = tables(host.context).species.getOrNull(id) ?: "#$id"
    private fun move(id: Int): MoveInfo? = tables(host.context).moves.getOrNull(id)

    /** Pokémon ativo na batalha: o único do time com o mesmo nível e HP máximo da amostra da batalha. */
    private fun activeMon(): Mon? {
        val level = state[3]
        val max = state[5]
        if (level == 0) return null
        return party.filter { it.level == level && it.maxHp == max }.singleOrNull()
    }

    // ---------- desenho básico ----------

    private fun text(
        c: Canvas, value: String, x: Float, y: Float, size: Float,
        color: Int = INK, align: Paint.Align = Paint.Align.CENTER
    ) {
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.textSize = size
        paint.color = color
        paint.typeface = Typeface.DEFAULT_BOLD
        paint.textAlign = align
        c.drawText(value, x, y - (paint.ascent() + paint.descent()) / 2f, paint)
    }

    private fun plate(c: Canvas, r: RectF, radius: Float, start: Int, end: Int, border: Int = 0xff569345.toInt()) {
        paint.style = Paint.Style.FILL
        paint.color = -1
        paint.shader = LinearGradient(0f, r.top, 0f, r.bottom, start, end, Shader.TileMode.CLAMP)
        c.drawRoundRect(r, radius, radius, paint)
        paint.shader = null
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 1.1f
        paint.color = border
        c.drawRoundRect(r, radius, radius, paint)
    }

    private fun pressed(action: Int) = down?.second == action || action == selected

    private fun chip(c: Canvas, r: RectF, action: Int, title: String) {
        hits.add(r to action)
        plate(c, r, 5f, -1, if (pressed(action)) 0xff91de59.toInt() else 0xffd8eace.toInt())
        text(c, title, r.centerX(), r.centerY(), 9f)
    }

    private fun hpBar(c: Canvas, x: Float, y: Float, w: Float, hp: Int, max: Int) {
        paint.shader = null
        paint.style = Paint.Style.STROKE
        paint.strokeCap = Paint.Cap.ROUND
        paint.strokeWidth = 4.5f
        paint.color = 0xff243728.toInt()
        c.drawLine(x, y, x + w, y, paint)
        if (hp > 0 && max > 0) {
            paint.strokeWidth = 3f
            paint.color = when {
                hp * 5 <= max -> 0xfff0503c.toInt()
                hp * 2 <= max -> 0xfff5c33b.toInt()
                else -> 0xff5fd848.toInt()
            }
            c.drawLine(x, y, x + w * hp / max, y, paint)
        }
    }

    /** Barra retangular no estilo de Omega Ruby / Sun & Moon: moldura escura, degradê da cor e texto branco contornado. */
    private fun bar(c: Canvas, r: RectF, color: Int, label: String, size: Float, action: Int) {
        if (action >= 0) hits.add(r to action)
        val on = action >= 0 && pressed(action)
        val dark = blend(color, 0xff000000.toInt(), .55f)
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = dark
        c.drawRoundRect(r, 3.5f, 3.5f, paint)
        val inner = RectF(r.left + 1.6f, r.top + 1.6f, r.right - 1.6f, r.bottom - 1.6f)
        paint.shader = LinearGradient(0f, inner.top, 0f, inner.bottom,
            intArrayOf(blend(color, -1, if (on) .65f else .38f), color, blend(color, 0xff000000.toInt(), .18f)),
            floatArrayOf(0f, .5f, 1f), Shader.TileMode.CLAMP)
        c.drawRoundRect(inner, 2.5f, 2.5f, paint)
        paint.shader = null
        paint.color = 0x55ffffff
        c.drawRect(inner.left + 2f, inner.top + 1.2f, inner.right - 2f, inner.top + 2.2f, paint)
        if (on) {
            paint.style = Paint.Style.STROKE
            paint.strokeWidth = 1.4f
            paint.color = 0xffffe066.toInt()
            c.drawRoundRect(r, 3.5f, 3.5f, paint)
        }
        if (label.isNotEmpty()) outlined(c, label, r.centerX(), r.centerY(), size)
    }

    /** Texto branco com contorno escuro, como os rótulos dos botões do jogo. */
    private fun outlined(c: Canvas, value: String, x: Float, y: Float, size: Float, align: Paint.Align = Paint.Align.CENTER) {
        paint.shader = null
        paint.textSize = size
        paint.typeface = Typeface.DEFAULT_BOLD
        paint.textAlign = align
        val base = y - (paint.ascent() + paint.descent()) / 2f
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = size / 4.5f
        paint.strokeJoin = Paint.Join.ROUND
        paint.color = 0xcc1a1a1a.toInt()
        c.drawText(value, x, base, paint)
        paint.style = Paint.Style.FILL
        paint.color = -1
        c.drawText(value, x, base, paint)
    }

    /** Golpe: barra na cor do tipo, nome em cima, tipo e PP embaixo. */
    private fun moveButton(c: Canvas, r: RectF, action: Int, id: Int, pp: Int, maxPp: Int, index: Int) {
        val info = if (id > 0) move(id) else null
        val color = if (info != null) TYPE_COLORS.getOrElse(info.type - 1) { NEUTRAL } else NEUTRAL
        bar(c, r, color, "", 0f, action)
        val name = when {
            info != null -> info.name
            id == 0 && maxPp == 0 -> "—"
            else -> "Golpe ${index + 1}"
        }
        val k = r.height() / 34f
        outlined(c, name, r.centerX(), r.top + r.height() * .36f, 9.5f * k)
        if (info != null) {
            val tag = RectF(r.left + 4f * k, r.bottom - 12f * k, r.left + 40f * k, r.bottom - 4f * k)
            paint.shader = null
            paint.style = Paint.Style.FILL
            paint.color = 0x66000000
            c.drawRoundRect(tag, 4f, 4f, paint)
            outlined(c, TYPE_NAMES.getOrElse(info.type - 1) { "" }, tag.centerX(), tag.centerY(), 5.6f * k)
        }
        if (maxPp > 0) {
            text(c, "PP $pp/$maxPp", r.right - 5f * k, r.bottom - 8f * k, 7f * k,
                if (pp == 0) 0xffffb3a8.toInt() else if (pp * 4 <= maxPp) 0xffffe082.toInt() else -1, Paint.Align.RIGHT)
        }
    }


    // ---------- telas ----------

    /** Item do menu escolhido por último (o cursor vermelho fica nele, como no menu do jogo). */
    private var menuCursor = 1

    /**
     * Menu do X na tela única, como a referência do usuário: painel azul translúcido no canto direito,
     * botões em pílula um embaixo do outro, ícone redondo colorido, seta vermelha e cantos vermelhos no escolhido.
     */
    private fun menu(c: Canvas) {
        val panel = RectF(283f, 16f, 392f, 180f)
        // Painel: vidro azul-claro, faixas azuis em cima e embaixo, linha vermelha fina por dentro.
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = 0x2a000000
        c.drawRoundRect(RectF(panel.left + 1.5f, panel.top + 2f, panel.right + 1.5f, panel.bottom + 2f), 5f, 5f, paint)
        paint.shader = LinearGradient(0f, panel.top, 0f, panel.bottom, 0xd8e4eef7.toInt(), 0xd8c9d9ea.toInt(), Shader.TileMode.CLAMP)
        c.drawRoundRect(panel, 5f, 5f, paint)
        paint.shader = null
        for (top in booleanArrayOf(true, false)) {
            val band = if (top) RectF(panel.left, panel.top, panel.right, panel.top + 11f)
                       else RectF(panel.left, panel.bottom - 11f, panel.right, panel.bottom)
            c.save()
            c.clipRect(band)
            paint.shader = LinearGradient(0f, band.top, 0f, band.bottom, 0xff3f63b8.toInt(), 0xff1d3a86.toInt(), Shader.TileMode.CLAMP)
            c.drawRoundRect(panel, 5f, 5f, paint)
            paint.shader = null
            c.restore()
            paint.color = 0xffd85a5a.toInt()
            val y = if (top) band.bottom + 1.2f else band.top - 1.2f
            c.drawRect(panel.left + 3f, y - .4f, panel.right - 3f, y + .4f, paint)
        }
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 1.2f
        paint.color = 0xff8aa0b8.toInt()
        c.drawRoundRect(panel, 5f, 5f, paint)

        val trainer = party.groupingBy { it.trainer }.eachCount().maxByOrNull { it.value }?.key
            ?.takeIf { it.isNotBlank() } ?: "Treinador"
        // Ação de cada linha. Pokémon já é desenhado aqui; os outros ainda passam pelo jogo até ganharem versão nativa.
        val items = arrayOf(
            Triple("Pokédex", if (save.dex.isNotEmpty()) PAGE_DEX else 4, 0), Triple("Pokémon", 2, 1),
            Triple("Bolsa", if (save.known) PAGE_BAG else 3, 2), Triple(save.name.ifBlank { trainer }, PAGE_CARD, 3),
            Triple("Salvar", PAGE_SAVE, 4), Triple("Opções", if (save.config >= 0) PAGE_OPTIONS else 4, 5),
            Triple("Sair", 1, 6)
        )
        for ((i, item) in items.withIndex()) {
            val (label, action, icon) = item
            val r = RectF(295f, 30f + 18.6f * i, 386f, 43.5f + 18.6f * i)
            val chosen = menuCursor == i || down?.first?.let { it == r } == true
            hits.add(r to (100 + i))
            // Pílula: borda azul escura, miolo branco-azulado com brilho em cima.
            paint.style = Paint.Style.FILL
            paint.color = 0xff2c4f9e.toInt()
            c.drawRoundRect(r, r.height() / 2, r.height() / 2, paint)
            val inner = RectF(r.left + 1.3f, r.top + 1.3f, r.right - 1.3f, r.bottom - 1.3f)
            paint.shader = LinearGradient(0f, inner.top, 0f, inner.bottom,
                intArrayOf(0xffffffff.toInt(), 0xffeef3fa.toInt(), 0xffc8d6ea.toInt()), floatArrayOf(0f, .55f, 1f), Shader.TileMode.CLAMP)
            c.drawRoundRect(inner, inner.height() / 2, inner.height() / 2, paint)
            paint.shader = null
            menuIcon(c, icon, r.left + 7.5f, r.centerY(), 5.6f)
            text(c, label, r.left + 17f, r.centerY(), 7.6f, 0xff1c2433.toInt(), Paint.Align.LEFT)
            if (chosen) {
                // Cantos vermelhos e seta vermelha à esquerda.
                paint.style = Paint.Style.STROKE
                paint.strokeWidth = 1.5f
                paint.strokeCap = Paint.Cap.ROUND
                paint.color = 0xffe0302a.toInt()
                val o = RectF(r.left - 1.8f, r.top - 1.8f, r.right + 1.8f, r.bottom + 1.8f)
                c.drawArc(RectF(o.left, o.top, o.left + o.height(), o.bottom), 120f, 120f, false, paint)
                c.drawArc(RectF(o.right - o.height(), o.top, o.right, o.bottom), -60f, 120f, false, paint)
                paint.style = Paint.Style.FILL
                val path = android.graphics.Path()
                path.moveTo(r.left - 4f, r.centerY())
                path.lineTo(r.left - 11f, r.centerY() - 3.6f)
                path.lineTo(r.left - 9.4f, r.centerY())
                path.lineTo(r.left - 11f, r.centerY() + 3.6f)
                path.close()
                c.drawPath(path, paint)
            }
        }
        hits.add(panel to -1)
        menuActions = items.map { it.second }
    }

    private var menuActions: List<Int> = emptyList()

    /** Ícones redondos do menu, desenhados em código (nada é copiado do jogo). */
    private fun menuIcon(c: Canvas, kind: Int, cx: Float, cy: Float, r: Float) {
        val colors = intArrayOf(0xffd83a3a.toInt(), 0xffd8dde6.toInt(), 0xffc8742e.toInt(), 0xff4f9a3c.toInt(),
            0xff5a4fc8.toInt(), 0xff9a4fc8.toInt(), 0xffd8862e.toInt())
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = 0xff2c4f9e.toInt()
        c.drawCircle(cx, cy, r + .9f, paint)
        paint.shader = LinearGradient(0f, cy - r, 0f, cy + r, blend(colors[kind], -1, .35f), colors[kind], Shader.TileMode.CLAMP)
        c.drawCircle(cx, cy, r, paint)
        paint.shader = null
        paint.color = -1
        val s = r * .55f
        when (kind) {
            0 -> { // Pokédex: aparelho com tela
                c.drawRoundRect(RectF(cx - s * .8f, cy - s, cx + s * .8f, cy + s), 1f, 1f, paint)
                paint.color = 0xffd83a3a.toInt()
                c.drawRect(cx - s * .5f, cy - s * .6f, cx + s * .5f, cy, paint)
            }
            1 -> { // Poké Bola
                paint.color = 0xffe03a3a.toInt()
                c.drawArc(RectF(cx - s, cy - s, cx + s, cy + s), 180f, 180f, true, paint)
                paint.color = -1
                c.drawArc(RectF(cx - s, cy - s, cx + s, cy + s), 0f, 180f, true, paint)
                paint.color = 0xff222222.toInt()
                c.drawRect(cx - s, cy - .35f, cx + s, cy + .35f, paint)
                c.drawCircle(cx, cy, s * .38f, paint)
                paint.color = -1
                c.drawCircle(cx, cy, s * .2f, paint)
            }
            2 -> { // Bolsa
                c.drawRoundRect(RectF(cx - s, cy - s * .35f, cx + s, cy + s), 1.5f, 1.5f, paint)
                paint.style = Paint.Style.STROKE
                paint.strokeWidth = .9f
                c.drawArc(RectF(cx - s * .55f, cy - s, cx + s * .55f, cy + s * .1f), 180f, 180f, false, paint)
            }
            3 -> { // Cartão do treinador
                c.drawRoundRect(RectF(cx - s, cy - s * .65f, cx + s, cy + s * .65f), 1f, 1f, paint)
                paint.color = 0xff4f9a3c.toInt()
                c.drawCircle(cx - s * .45f, cy, s * .3f, paint)
                c.drawRect(cx, cy - s * .25f, cx + s * .7f, cy - s * .05f, paint)
                c.drawRect(cx, cy + s * .1f, cx + s * .7f, cy + s * .3f, paint)
            }
            4 -> { // Salvar: caderno
                c.drawRoundRect(RectF(cx - s * .8f, cy - s, cx + s * .8f, cy + s), 1f, 1f, paint)
                paint.color = 0xff5a4fc8.toInt()
                c.drawRect(cx - s * .45f, cy - s * .5f, cx + s * .45f, cy - s * .3f, paint)
                c.drawRect(cx - s * .45f, cy - s * .05f, cx + s * .45f, cy + s * .15f, paint)
            }
            5 -> { // Opções: ferramentas cruzadas
                paint.style = Paint.Style.STROKE
                paint.strokeWidth = 1.3f
                paint.strokeCap = Paint.Cap.ROUND
                c.drawLine(cx - s, cy + s, cx + s, cy - s, paint)
                c.drawLine(cx - s, cy - s, cx + s, cy + s, paint)
            }
            else -> { // Sair: porta
                c.drawRect(cx - s * .6f, cy - s, cx + s * .6f, cy + s, paint)
                paint.color = 0xffd8862e.toInt()
                c.drawCircle(cx + s * .3f, cy, s * .15f, paint)
            }
        }
        paint.style = Paint.Style.FILL
    }


    /** Equipe nativa, janela verde-clara como no vídeo: cartões com nome, nível e HP. Lida da memória do jogo. */
    private fun partyScreen(c: Canvas) {
        c.drawColor(0x55000000)
        val win = RectF(56f, 14f, 344f, 226f)
        plate(c, win, 9f, 0xffe9f7d8.toInt(), 0xffc5e6ae.toInt(), 0xff6aa356.toInt())
        chip(c, RectF(318f, 18f, 340f, 38f), 13, "✕")
        if (party.isEmpty()) {
            text(c, "Lendo a equipe…", 200f, 110f, 11f)
            return
        }
        for ((i, m) in party.withIndex()) {
            val x = 64f + 140f * (i % 2)
            val y = 22f + 40f * (i / 2) + if (i % 2 == 1) 8f else 0f
            val r = RectF(x, y, x + 132f, y + 32f)
            hits.add(r to (20 + i))
            val chosen = selected == 20 + i
            plate(c, r, 16f, -1,
                if (m.hp == 0) 0xffd9c4c4.toInt() else if (chosen) 0xffc6f692.toInt() else 0xffeef6e8.toInt(),
                if (chosen) 0xff3f8a2e.toInt() else 0xff8fbf7c.toInt())
            val species = speciesName(m.species)
            text(c, m.nickname.ifBlank { species }, x + 12f, y + 10f, 8.5f, INK, Paint.Align.LEFT)
            val lv = RectF(x + 96f, y - 4f, x + 126f, y + 5f)
            plate(c, lv, 4.5f, 0xff7fd65e.toInt(), 0xff3f9a2c.toInt(), 0xff2c6b20.toInt())
            outlined(c, "Lv.${m.level}", lv.centerX(), lv.centerY(), 6.5f)
            hpBar(c, x + 12f, y + 20f, 70f, m.hp, m.maxHp)
            text(c, "${m.hp}/${m.maxHp}", x + 124f, y + 21f, 7f, INK, Paint.Align.RIGHT)
            status(m.status)?.let { (label, color) ->
                plate(c, RectF(x + 86f, y + 16f, x + 104f, y + 25f), 3f, color, color, color)
                text(c, label, x + 95f, y + 20.5f, 5.5f, -1)
            }
        }
        val pick = party.getOrNull(selected - 20)
        if (pick == null) {
            text(c, "Toque em um Pokémon para ver os golpes", 200f, 160f, 8.5f, 0xff47604c.toInt())
        } else {
            bar(c, RectF(270f, 130f, 336f, 143f), 0xff3c78c8.toInt(), "RESUMO", 7f, OPEN_SUMMARY)
            for (j in 0..3) {
                val x = 64f + 70f * j
                val id = pick.moves[j]
                val max = if (id == 0) 0 else move(id)?.pp ?: pick.pp[j]
                moveButton(c, RectF(x, 146f, x + 66f, 180f), -1, id, pick.pp[j], max, j)
            }
        }
        val tab = RectF(64f, 194f, 336f, 216f)
        bar(c, tab, 0xff5aa845.toInt(), "EQUIPE", 9f, -2)
    }


    // ---------- telas próprias (Bolsa, Pokédex, cartão, resumo) ----------

    private fun parseSave(raw: String): SaveData {
        if (raw.isBlank()) return SaveData()
        var name = ""
        var seen = 0
        var caught = 0
        var dex = ""
        var config = -1
        val bag = List(5) { ArrayList<Pair<Int, Int>>() }
        for (line in raw.lineSequence()) {
            val f = line.split('\t')
            when (f.firstOrNull()) {
                "name" -> name = f.getOrElse(1) { "" }
                "cfg" -> config = f.getOrNull(1)?.toLongOrNull()?.toInt() ?: -1
                "dex" -> { seen = f.getOrNull(1)?.toIntOrNull() ?: 0; caught = f.getOrNull(2)?.toIntOrNull() ?: 0; dex = f.getOrElse(3) { "" } }
                "bag" -> {
                    val p = f.getOrNull(1)?.toIntOrNull() ?: continue
                    val id = f.getOrNull(2)?.toIntOrNull() ?: continue
                    val n = f.getOrNull(3)?.toIntOrNull() ?: continue
                    if (p in 0..4) bag[p].add(id to n)
                }
            }
        }
        return SaveData(name, seen, caught, dex, bag, true, config)
    }

    /** Ações das telas próprias: nada vai para o jogo. */
    private fun local(code: Int) {
        when (code) {
            CLOSE_PAGE -> { page = 0; row = -1 }
            PREV_POCKET -> { pocket = (pocket + 4) % 5; listTop = 0; row = -1 }
            NEXT_POCKET -> { pocket = (pocket + 1) % 5; listTop = 0; row = -1 }
            LIST_UP -> { listTop = maxOf(0, listTop - ROWS); row = -1 }
            LIST_DOWN -> { listTop += ROWS; row = -1 }
            OPEN_SUMMARY -> { page = 4; summaryTab = 0 }
            CLOSE_SUMMARY -> page = 0
            in TAB_BASE until TAB_BASE + 3 -> summaryTab = code - TAB_BASE
            in ROW_BASE until ROW_BASE + ROWS -> row = code - ROW_BASE
            SAVE_YES -> if (NativeLibrary.cashewXYScript(1, IntArray(0))) { scriptKind = 1; page = 0 }
            OPT_CONFIRM -> if (save.config < 0) page = 0 else {
                val now = currentOptions()
                val delta = IntArray(3) { wanted[it] - now[it] }
                if (delta.all { it == 0 }) page = 0
                else if (NativeLibrary.cashewXYScript(2, delta)) { scriptKind = 2; page = 0 }
            }
            OPEN_SWITCH -> { page = 7 }
            OPEN_BBAG -> { page = 9; battleCat = 1; listTop = 0 }
            in BCAT_BASE until BCAT_BASE + 4 -> { battleCat = code - BCAT_BASE; listTop = 0 }
            BPAGE_PREV -> listTop = maxOf(0, listTop - 6)
            BPAGE_NEXT -> listTop += 6
            in BITEM_BASE until BITEM_BASE + 6 -> {
                useIndex = listTop + code - BITEM_BASE
                if (battleCat == 0 || battleCat == 2) page = 10
                else if (NativeLibrary.cashewXYScript(5, intArrayOf(battleCat, useIndex, -1))) { busyLabel = "Usando o item…"; page = 0 }
            }
            FIELD_USE -> if (pocket == 3 && row >= 0 && listTop + row < 6) { useIndex = listTop + row; page = 8 }
            in TARGET_BASE until TARGET_BASE + 6 -> {
                val slot = code - TARGET_BASE
                val ok = if (state[0] == 3) NativeLibrary.cashewXYScript(5, intArrayOf(battleCat, useIndex, slot))
                         else NativeLibrary.cashewXYScript(4, intArrayOf(1, useIndex, slot))
                if (ok) { scriptKind = 4; busyLabel = "Usando o item…"; page = 0 } else page = if (state[0] == 3) 9 else 1
            }
            in SWITCH_BASE + 1 until SWITCH_BASE + 6 ->
                if (NativeLibrary.cashewXYScript(3, intArrayOf(code - SWITCH_BASE))) { busyLabel = "Trocando de Pokémon…"; page = 0 }
            in OPT_DEC until OPT_DEC + 3 -> { val r = code - OPT_DEC; wanted[r] = maxOf(0, wanted[r] - 1) }
            in OPT_INC until OPT_INC + 3 -> { val r = code - OPT_INC; wanted[r] = minOf(OPTION_VALUES[r].size - 1, wanted[r] + 1) }
        }
    }

    /** Janela de página no estilo do menu: vidro azul com faixa no alto e título. */
    private fun window(c: Canvas, title: String): RectF {
        val win = RectF(20f, 10f, 380f, 230f)
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = 0x66000000
        c.drawRect(0f, 0f, 400f, 240f, paint)
        paint.shader = LinearGradient(0f, win.top, 0f, win.bottom, 0xf2eef4fb.toInt(), 0xf2d3e0ef.toInt(), Shader.TileMode.CLAMP)
        c.drawRoundRect(win, 6f, 6f, paint)
        val band = RectF(win.left, win.top, win.right, win.top + 18f)
        c.save()
        c.clipRect(band)
        paint.shader = LinearGradient(0f, band.top, 0f, band.bottom, 0xff3f63b8.toInt(), 0xff1d3a86.toInt(), Shader.TileMode.CLAMP)
        c.drawRoundRect(win, 6f, 6f, paint)
        c.restore()
        paint.shader = null
        paint.color = 0xffd85a5a.toInt()
        c.drawRect(win.left + 4f, band.bottom + .8f, win.right - 4f, band.bottom + 1.6f, paint)
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 1.2f
        paint.color = 0xff8aa0b8.toInt()
        c.drawRoundRect(win, 6f, 6f, paint)
        outlined(c, title, win.left + 10f, band.centerY(), 9f, Paint.Align.LEFT)
        bar(c, RectF(win.right - 50f, win.top + 3f, win.right - 5f, win.top + 15f), 0xffc8463c.toInt(), "FECHAR", 6.5f, CLOSE_PAGE)
        return win
    }

    /** Linha em pílula de lista (Bolsa, Pokédex). */
    private fun listRow(c: Canvas, r: RectF, code: Int, left: String, right: String, chosen: Boolean) {
        hits.add(r to code)
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = 0xff2c4f9e.toInt()
        c.drawRoundRect(r, r.height() / 2, r.height() / 2, paint)
        val inner = RectF(r.left + 1.2f, r.top + 1.2f, r.right - 1.2f, r.bottom - 1.2f)
        paint.shader = LinearGradient(0f, inner.top, 0f, inner.bottom,
            if (chosen) 0xfffff4d6.toInt() else -1, if (chosen) 0xffffd98a.toInt() else 0xffd2deee.toInt(), Shader.TileMode.CLAMP)
        c.drawRoundRect(inner, inner.height() / 2, inner.height() / 2, paint)
        paint.shader = null
        text(c, left, r.left + 10f, r.centerY(), 8f, 0xff1c2433.toInt(), Paint.Align.LEFT)
        text(c, right, r.right - 10f, r.centerY(), 8f, 0xff1c2433.toInt(), Paint.Align.RIGHT)
    }

    private fun pager(c: Canvas, x: Float, top: Float, bottom: Float, more: Boolean) {
        if (listTop > 0) bar(c, RectF(x, top, x + 18f, top + 14f), 0xff3c78c8.toInt(), "▲", 7f, LIST_UP)
        if (more) bar(c, RectF(x, bottom - 14f, x + 18f, bottom), 0xff3c78c8.toInt(), "▼", 7f, LIST_DOWN)
    }

    private fun bagScreen(c: Canvas) {
        val win = window(c, "BOLSA")
        val names = arrayOf("ITENS", "CHAVE", "TM / HM", "REMÉDIOS", "BAGAS")
        bar(c, RectF(30f, 34f, 46f, 48f), 0xff3c78c8.toInt(), "◀", 7f, PREV_POCKET)
        bar(c, RectF(130f, 34f, 146f, 48f), 0xff3c78c8.toInt(), "▶", 7f, NEXT_POCKET)
        text(c, names[pocket], 88f, 41f, 8.5f)
        for (i in 0..4) {
            paint.shader = null
            paint.style = Paint.Style.FILL
            paint.color = if (i == pocket) 0xff1d3a86.toInt() else 0xffb8c6da.toInt()
            c.drawCircle(68f + i * 10f, 56f, 2.6f, paint)
        }
        drawBagArt(c, 88f, 104f)
        val list = save.bag.getOrElse(pocket) { emptyList() }
        if (listTop >= list.size) listTop = maxOf(0, (list.size - 1) / ROWS * ROWS)
        val box = RectF(154f, 32f, win.right - 30f, 176f)
        if (list.isEmpty()) text(c, "Bolso vazio", box.centerX(), box.centerY(), 9f, 0xff6a7890.toInt())
        for (k in 0 until ROWS) {
            val (id, count) = list.getOrNull(listTop + k) ?: break
            val r = RectF(box.left, box.top + k * 24f, box.right, box.top + k * 24f + 20f)
            listRow(c, r, ROW_BASE + k, itemName(id), if (pocket == 1 || pocket == 2) "" else "×$count", row == k)
        }
        pager(c, win.right - 26f, box.top, box.bottom - 4f, listTop + ROWS < list.size)
        val desc = RectF(30f, 182f, win.right - 10f, 224f)
        plate(c, desc, 5f, -1, 0xffe8eef7.toInt(), 0xff8aa0b8.toInt())
        val pick = list.getOrNull(listTop + row)
        val about = if (pick != null) itemInfo(pick.first) else "Toque em um item para ver o que ele faz."
        val usable = pick != null && pocket == 3 && listTop + row < 6
        wrap(c, about, desc.left + 8f, desc.top + 9f, desc.width() - (if (usable) 70f else 16f), 7.4f, 3)
        if (usable) bar(c, RectF(desc.right - 58f, desc.top + 12f, desc.right - 8f, desc.top + 30f), 0xff3c9a46.toInt(), "USAR", 8f, FIELD_USE)
    }

    private fun drawBagArt(c: Canvas, cx: Float, cy: Float) {
        paint.shader = LinearGradient(0f, cy - 34f, 0f, cy + 34f, 0xffe08a48.toInt(), 0xffa8501e.toInt(), Shader.TileMode.CLAMP)
        paint.style = Paint.Style.FILL
        c.drawRoundRect(RectF(cx - 40f, cy - 24f, cx + 40f, cy + 40f), 12f, 12f, paint)
        paint.shader = null
        paint.color = 0xff7a3a14.toInt()
        c.drawRoundRect(RectF(cx - 40f, cy - 24f, cx + 40f, cy - 8f), 8f, 8f, paint)
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 3f
        c.drawArc(RectF(cx - 22f, cy - 44f, cx + 22f, cy - 8f), 180f, 180f, false, paint)
        paint.style = Paint.Style.FILL
        paint.color = 0xfff4d36a.toInt()
        c.drawRoundRect(RectF(cx - 9f, cy - 12f, cx + 9f, cy - 2f), 2f, 2f, paint)
    }

    private fun dexScreen(c: Canvas) {
        val win = window(c, "POKÉDEX")
        text(c, "Vistos  ${save.seen}", 40f, 40f, 9f, INK, Paint.Align.LEFT)
        text(c, "Capturados  ${save.caught}", 130f, 40f, 9f, INK, Paint.Align.LEFT)
        val entries = save.dex.withIndex().filter { it.value != '0' }.map { (i, v) -> (i + 1) to (v == '2') }
        if (listTop >= entries.size) listTop = maxOf(0, (entries.size - 1) / ROWS * ROWS)
        val box = RectF(36f, 52f, win.right - 34f, 210f)
        for (k in 0 until ROWS) {
            val (num, got) = entries.getOrNull(listTop + k) ?: break
            val r = RectF(box.left, box.top + k * 26f, box.right, box.top + k * 26f + 22f)
            listRow(c, r, ROW_BASE + k, "No. %03d   %s".format(num, speciesName(num)), if (got) "CAPTURADO" else "VISTO", row == k)
            if (got) menuIcon(c, 1, r.right - 70f, r.centerY(), 5f)
        }
        pager(c, win.right - 28f, box.top, box.bottom, listTop + ROWS < entries.size)
    }

    private fun cardScreen(c: Canvas) {
        val win = window(c, "CARTÃO DO TREINADOR")
        val card = RectF(50f, 44f, 350f, 200f)
        plate(c, card, 10f, 0xfff7f0d8.toInt(), 0xffe2d3a4.toInt(), 0xffb09650.toInt())
        val name = save.name.ifBlank { party.firstOrNull()?.trainer ?: "" }
        text(c, name.ifBlank { "Treinador" }, 70f, 64f, 13f, INK, Paint.Align.LEFT)
        val lines = listOf(
            "Pokédex" to "${save.seen} vistos / ${save.caught} capturados",
            "Equipe" to "${party.size} Pokémon",
            "Bolsa" to "${save.bag.sumOf { it.size }} itens diferentes"
        )
        for ((i, l) in lines.withIndex()) {
            val y = 96f + i * 30f
            text(c, l.first, 70f, y, 9f, 0xff6b5a2c.toInt(), Paint.Align.LEFT)
            text(c, l.second, 330f, y, 9f, INK, Paint.Align.RIGHT)
        }
    }

    /** Resumo: INFO (natureza, habilidade, item, EXP), STATUS (atributos) e GOLPES. */
    private fun summaryScreen(c: Canvas) {
        val pick = party.getOrNull(selected - 20) ?: run { page = 0; return }
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = 0x66000000
        c.drawRect(0f, 0f, 400f, 240f, paint)
        val win = RectF(20f, 10f, 380f, 230f)
        plate(c, win, 6f, 0xfff7f0d8.toInt(), 0xffeadcb4.toInt(), 0xffb09650.toInt())
        val tabs = arrayOf("INFO", "STATUS", "GOLPES")
        for (i in 0..2) bar(c, RectF(26f + i * 62f, 14f, 84f + i * 62f, 28f),
            if (summaryTab == i) 0xff3c78c8.toInt() else 0xff8aa0b8.toInt(), tabs[i], 7f, TAB_BASE + i)
        bar(c, RectF(win.right - 50f, 14f, win.right - 6f, 28f), 0xffc8463c.toInt(), "VOLTAR", 6.5f, CLOSE_SUMMARY)
        val left = RectF(28f, 36f, 150f, 222f)
        plate(c, left, 6f, -1, 0xfff4ecd4.toInt(), 0xffc0b088.toInt())
        val species = speciesName(pick.species)
        text(c, pick.nickname.ifBlank { species }, 36f, 48f, 10f, INK, Paint.Align.LEFT)
        text(c, "Nv. ${pick.level}", 36f, 62f, 8.5f, INK, Paint.Align.LEFT)
        text(c, "No. %03d  %s".format(pick.species, species), 36f, 76f, 7f, 0xff6b5a2c.toInt(), Paint.Align.LEFT)
        menuIcon(c, 1, 89f, 130f, 26f)
        hpBar(c, 40f, 184f, 100f, pick.hp, pick.maxHp)
        text(c, "HP ${pick.hp}/${pick.maxHp}", 89f, 198f, 7.5f, INK)
        val box = RectF(158f, 36f, 372f, 222f)
        fun line(i: Int, k: String, v: String, color: Int = INK) {
            val y = box.top + i * 20f
            paint.shader = null
            paint.style = Paint.Style.FILL
            paint.color = if (i % 2 == 0) 0xfff8f0d8.toInt() else 0xffe0d4a8.toInt()
            c.drawRoundRect(RectF(box.left, y, box.right, y + 17f), 3f, 3f, paint)
            text(c, k, box.left + 7f, y + 8.5f, 8f, 0xff605030.toInt(), Paint.Align.LEFT)
            text(c, v, box.right - 7f, y + 8.5f, 8f, color, Paint.Align.RIGHT)
        }
        when (summaryTab) {
            0 -> {
                line(0, "Natureza", NATURES.getOrElse(pick.nature) { "—" })
                line(1, "Habilidade", abilityName(pick.ability))
                line(2, "Item", if (pick.item == 0) "nenhum" else itemName(pick.item))
                line(3, "Treinador original", pick.trainer.ifBlank { "—" })
                line(4, "EXP", "${pick.exp}")
                line(5, "Status", status(pick.status)?.first ?: "normal")
            }
            1 -> {
                // Ordem do PK6: Ataque, Defesa, Velocidade, At. Esp., Def. Esp. A natureza sobe um e desce outro.
                val up = if (pick.nature in 0..24) pick.nature / 5 else -1
                val dn = if (pick.nature in 0..24) pick.nature % 5 else -1
                line(0, "HP", "${pick.hp}/${pick.maxHp}")
                val order = intArrayOf(0, 1, 3, 4, 2)
                val labels = arrayOf("Ataque", "Defesa", "Velocidade", "At. Esp.", "Def. Esp.")
                for ((row, idx) in order.withIndex()) {
                    val mark = if (up != dn && idx == up) " ▲" else if (up != dn && idx == dn) " ▼" else ""
                    val color = if (mark == " ▲") 0xffd04030.toInt() else if (mark == " ▼") 0xff3060c8.toInt() else INK
                    line(row + 1, labels[idx], "${pick.stats[idx]}$mark", color)
                }
                line(6, "Natureza", NATURES.getOrElse(pick.nature) { "—" })
            }
            else -> for (j in 0..3) {
                val id = pick.moves[j]
                val max = if (id == 0) 0 else move(id)?.pp ?: pick.pp[j]
                moveButton(c, RectF(box.left, box.top + j * 44f, box.right, box.top + j * 44f + 38f), -1, id, pick.pp[j], max, j)
            }
        }
    }

    private fun currentOptions(): IntArray {
        val v = save.config
        if (v < 0) return IntArray(3)
        return intArrayOf(minOf(v and 3, 2), (v shr 2) and 1, (v shr 3) and 1)
    }

    /** Pergunta de salvar, como a caixinha do jogo, sobre o menu. */
    private fun saveDialog(c: Canvas) {
        val box = RectF(30f, 170f, 370f, 230f)
        plate(c, box, 6f, 0xf2f8fbff.toInt(), 0xf2dce6f3.toInt(), 0xff2c4f9e.toInt())
        text(c, "Deseja salvar o jogo?", box.left + 12f, box.top + 18f, 10f, INK, Paint.Align.LEFT)
        text(c, "Não desligue o jogo enquanto salva.", box.left + 12f, box.top + 38f, 7.5f, 0xff52627a.toInt(), Paint.Align.LEFT)
        bar(c, RectF(box.right - 120f, box.top + 12f, box.right - 66f, box.top + 30f), 0xff3c9a46.toInt(), "SIM", 8f, SAVE_YES)
        bar(c, RectF(box.right - 60f, box.top + 12f, box.right - 8f, box.top + 30f), 0xffc8463c.toInt(), "NÃO", 8f, CLOSE_PAGE)
    }

    private fun optionsScreen(c: Canvas) {
        val win = window(c, "OPÇÕES")
        val labels = arrayOf("Velocidade do texto", "Efeitos de batalha", "Estilo de batalha")
        for (r in 0..2) {
            val y = 46f + r * 34f
            val line = RectF(36f, y, win.right - 16f, y + 26f)
            plate(c, line, 13f, -1, 0xffdbe5f2.toInt(), 0xff8aa0b8.toInt())
            text(c, labels[r], line.left + 12f, line.centerY(), 9f, INK, Paint.Align.LEFT)
            val vx = line.right - 110f
            if (wanted[r] > 0) bar(c, RectF(vx - 22f, y + 5f, vx - 6f, y + 21f), 0xff9a4fc8.toInt(), "◀", 7f, OPT_DEC + r)
            text(c, OPTION_VALUES[r][wanted[r]], vx + 40f, line.centerY(), 9f, 0xff6a2a9a.toInt())
            if (wanted[r] < OPTION_VALUES[r].size - 1)
                bar(c, RectF(vx + 86f, y + 5f, vx + 102f, y + 21f), 0xff9a4fc8.toInt(), "▶", 7f, OPT_INC + r)
        }
        text(c, "Fundo de batalha e modo dos botões continuam no jogo.", 200f, 160f, 7.5f, 0xff52627a.toInt())
        bar(c, RectF(140f, 184f, 260f, 206f), 0xff3c78c8.toInt(), "CONFIRMAR", 9f, OPT_CONFIRM)
    }

    /** Enquanto a ação acontece por baixo na tela do jogo, a tela 1 mostra só o aviso. */
    private fun busyScreen(c: Canvas) {
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = 0x88000000.toInt()
        c.drawRect(0f, 0f, 400f, 240f, paint)
        val box = RectF(110f, 96f, 290f, 144f)
        plate(c, box, 8f, 0xfff8fbff.toInt(), 0xffdce6f3.toInt(), 0xff2c4f9e.toInt())
        text(c, when (scriptKind) { 2 -> "Aplicando as opções…"; 4 -> "Usando o item…"; else -> "Salvando o jogo…" }, 200f, 113f, 10f)
        text(c, "Não desligue o jogo", 200f, 131f, 7.5f, 0xff52627a.toInt())
    }


    /** Troca na batalha: o time na tela 1; o escolhido entra pela tela escondida do jogo. */
    private fun battleParty(c: Canvas) {
        val shift = edgeShift()
        val right = 394f + shift
        val left = right - 196f
        val panel = RectF(left, 118f, right, 236f)
        plate(c, panel, 7f, 0xeef1f8ec.toInt(), 0xeed2ecc6.toInt(), 0xff3f8a2e.toInt())
        text(c, "Trocar por qual Pokémon?", left + 8f, 127f, 7.5f, INK, Paint.Align.LEFT)
        bar(c, RectF(right - 46f, 121f, right - 4f, 133f), 0xff6d7580.toInt(), "VOLTAR", 6f, CLOSE_PAGE)
        for (i in 0 until 6) {
            val m = party.getOrNull(i)
            val x = left + 4f + (i % 2) * 96f
            val y = 137f + (i / 2) * 32f
            val r = RectF(x, y, x + 92f, y + 29f)
            val usable = m != null && i > 0 && m.hp > 0
            if (usable) hits.add(r to (SWITCH_BASE + i))
            plate(c, r, 14f, if (usable) -1 else 0xffe8e8e8.toInt(),
                if (m == null) 0xffd0d0d0.toInt() else if (i == 0) 0xffbfe3ff.toInt() else if (m.hp == 0) 0xffd9c4c4.toInt() else 0xffd9ecd0.toInt(),
                if (pressed(SWITCH_BASE + i)) 0xffe0302a.toInt() else 0xff8fbf7c.toInt())
            if (m == null) continue
            text(c, m.nickname.ifBlank { speciesName(m.species) }, x + 9f, y + 8f, 7f, INK, Paint.Align.LEFT)
            text(c, if (i == 0) "EM CAMPO" else "Nv.${m.level}", x + 86f, y + 8f, 6f, 0xff47604c.toInt(), Paint.Align.RIGHT)
            hpBar(c, x + 9f, y + 19f, 50f, m.hp, m.maxHp)
            text(c, "${m.hp}/${m.maxHp}", x + 86f, y + 20f, 6f, INK, Paint.Align.RIGHT)
        }
    }

    private fun busyChip(c: Canvas, label: String) {
        val right = 394f + edgeShift()
        val r = RectF(right - 120f, 214f, right, 234f)
        plate(c, r, 8f, 0xfff8fbff.toInt(), 0xffdce6f3.toInt(), 0xff2c4f9e.toInt())
        text(c, label, r.centerX(), r.centerY(), 7.5f)
    }


    /** Listas da Bolsa da batalha, na ordem dos bolsos (como o jogo mostra em cada categoria). */
    private fun battleList(cat: Int): List<Pair<Int, Int>> = when (cat) {
        0 -> save.bag[3].filter { it.first in HP_ITEMS }
        1 -> save.bag[0].filter { it.first in 1..16 || it.first in 492..500 || it.first == 576 }
        2 -> save.bag[3].filter { it.first in STATUS_ITEMS }
        else -> save.bag[0].filter { it.first in 55..63 }
    }

    /** Bolsa da batalha na tela 1: quatro categorias e os itens; o uso acontece pela tela escondida do jogo. */
    private fun battleBag(c: Canvas) {
        val right = 394f + edgeShift()
        val left = right - 196f
        val panel = RectF(left, 92f, right, 236f)
        plate(c, panel, 7f, 0xeefff8e6.toInt(), 0xeef3e0b4.toInt(), 0xffb07a20.toInt())
        bar(c, RectF(right - 46f, 95f, right - 4f, 107f), 0xff6d7580.toInt(), "VOLTAR", 6f, CLOSE_PAGE)
        text(c, "Bolsa", left + 8f, 101f, 8f, INK, Paint.Align.LEFT)
        val cats = arrayOf("HP/PP", "BOLAS", "STATUS", "BATALHA")
        val colors = intArrayOf(0xff3c8fe0.toInt(), 0xffd83a3a.toInt(), 0xff3c9a46.toInt(), 0xff9a4fc8.toInt())
        for (i in 0..3) {
            val x = left + 4f + i * 47.5f
            bar(c, RectF(x, 111f, x + 45f, 125f), if (battleCat == i) colors[i] else blend(colors[i], -1, .55f), cats[i], 6f, BCAT_BASE + i)
        }
        val list = battleList(battleCat)
        if (listTop >= list.size) listTop = maxOf(0, (list.size - 1) / 6 * 6)
        if (list.isEmpty()) text(c, "Nada nesta categoria", panel.centerX(), 170f, 8f, 0xff7a6a40.toInt())
        for (k in 0 until 6) {
            val (id, n) = list.getOrNull(listTop + k) ?: break
            val x = left + 4f + (k % 2) * 96f
            val y = 129f + (k / 2) * 28f
            bar(c, RectF(x, y, x + 92f, y + 24f), 0xffe8b923.toInt(), "", 0f, BITEM_BASE + k)
            outlined(c, itemName(id), x + 46f, y + 9f, 6.8f)
            outlined(c, "×$n", x + 46f, y + 18.5f, 6f)
        }
        if (listTop > 0) bar(c, RectF(left + 4f, 215f, left + 24f, 232f), 0xff3c78c8.toInt(), "◀", 7f, BPAGE_PREV)
        if (listTop + 6 < list.size) bar(c, RectF(right - 24f, 215f, right - 4f, 232f), 0xff3c78c8.toInt(), "▶", 7f, BPAGE_NEXT)
    }

    /** Em qual Pokémon usar o item (mapa ou batalha). */
    private fun targetPicker(c: Canvas, inBattle: Boolean) {
        if (!inBattle) {
            paint.shader = null
            paint.style = Paint.Style.FILL
            paint.color = 0x66000000
            c.drawRect(0f, 0f, 400f, 240f, paint)
        }
        val right = if (inBattle) 394f + edgeShift() else 298f
        val left = right - 196f
        val panel = RectF(left, 118f, right, 236f)
        plate(c, panel, 7f, 0xeef1f8ec.toInt(), 0xeed2ecc6.toInt(), 0xff3f8a2e.toInt())
        text(c, "Usar em qual Pokémon?", left + 8f, 127f, 7.5f, INK, Paint.Align.LEFT)
        bar(c, RectF(right - 46f, 121f, right - 4f, 133f), 0xff6d7580.toInt(), "VOLTAR", 6f, CLOSE_PAGE)
        for (i in 0 until 6) {
            val m = party.getOrNull(i) ?: continue
            val x = left + 4f + (i % 2) * 96f
            val y = 137f + (i / 2) * 32f
            val r = RectF(x, y, x + 92f, y + 29f)
            hits.add(r to (TARGET_BASE + i))
            plate(c, r, 14f, -1, if (m.hp == 0) 0xffd9c4c4.toInt() else 0xffd9ecd0.toInt(),
                if (pressed(TARGET_BASE + i)) 0xffe0302a.toInt() else 0xff8fbf7c.toInt())
            text(c, m.nickname.ifBlank { speciesName(m.species) }, x + 9f, y + 8f, 7f, INK, Paint.Align.LEFT)
            text(c, "Nv.${m.level}", x + 86f, y + 8f, 6f, 0xff47604c.toInt(), Paint.Align.RIGHT)
            hpBar(c, x + 9f, y + 19f, 50f, m.hp, m.maxHp)
            text(c, "${m.hp}/${m.maxHp}", x + 86f, y + 20f, 6f, INK, Paint.Align.RIGHT)
        }
    }


    /** Texto quebrado em linhas dentro de uma largura. */
    private fun wrap(c: Canvas, value: String, x: Float, y: Float, width: Float, size: Float, maxLines: Int) {
        paint.textSize = size
        paint.typeface = Typeface.DEFAULT_BOLD
        var line = ""
        var n = 0
        for (word in value.split(' ')) {
            val trial = if (line.isEmpty()) word else "$line $word"
            if (paint.measureText(trial) > width && line.isNotEmpty()) {
                text(c, line, x, y + n * (size + 3f), size, 0xff1c2433.toInt(), Paint.Align.LEFT)
                if (++n >= maxLines) return
                line = word
            } else line = trial
        }
        if (line.isNotEmpty()) text(c, line, x, y + n * (size + 3f), size, 0xff1c2433.toInt(), Paint.Align.LEFT)
    }

    private fun itemName(id: Int) = tables(host.context).items.getOrNull(id)?.first ?: "Item $id"
    private fun itemInfo(id: Int) = tables(host.context).items.getOrNull(id)?.second?.ifBlank { null } ?: itemName(id)
    private fun abilityName(id: Int) = tables(host.context).abilities.getOrNull(id) ?: "—"


    private fun status(code: Int): Pair<String, Int>? = when {
        code and 7 != 0 -> "DOR" to 0xff8c8c9c.toInt()
        code and 0x88 != 0 -> "ENV" to 0xffa040a0.toInt()
        code and 0x10 != 0 -> "QUE" to 0xffe0603c.toInt()
        code and 0x20 != 0 -> "CON" to 0xff6cc4e8.toInt()
        code and 0x40 != 0 -> "PAR" to 0xffd8b830.toInt()
        else -> null
    }

    /** Comandos no estilo das fotos (Omega Ruby / Sun & Moon): FIGHT grande, BAG / RUN / POKÉMON embaixo. */
    private fun commands(c: Canvas) {
        val shift = edgeShift()
        // Tamanho e posição medidos nas fotos do FullDex (Omega Ruby / Sun & Moon): ~28% da largura, rente ao canto.
        val right = 394f + shift
        val left = right - 108f
        val mon = activeMon()
        prompt(c, left - 6f, mon?.let { "O que ${it.nickname.ifBlank { speciesName(it.species) }} vai fazer?" } ?: "O que você vai fazer?")
        val fight = RectF(left, 199f, right, 216f)
        bar(c, fight, 0xffd92f3a.toInt(), "FIGHT", 10f, 5)
        // Selo da Poké Bola à esquerda, como o ícone do Pokémon no Omega Ruby.
        val cx = fight.left + 9f
        val cy = fight.centerY()
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = 0xfff04848.toInt()
        c.drawArc(RectF(cx - 5f, cy - 5f, cx + 5f, cy + 5f), 180f, 180f, true, paint)
        paint.color = -1
        c.drawArc(RectF(cx - 5f, cy - 5f, cx + 5f, cy + 5f), 0f, 180f, true, paint)
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 1.2f
        paint.color = 0xff222222.toInt()
        c.drawCircle(cx, cy, 7f, paint)
        c.drawLine(cx - 7f, cy, cx + 7f, cy, paint)
        paint.style = Paint.Style.FILL
        paint.color = -1
        c.drawCircle(cx, cy, 2.2f, paint)
        val w = (right - left - 4f) / 3f
        val labels = arrayOf("BAG", "RUN", "POKÉMON")
        val colors = intArrayOf(0xffe8b923.toInt(), 0xff3c8fe0.toInt(), 0xff4fb548.toInt())
        val actions = intArrayOf(if (save.known) OPEN_BBAG else 6, 7, OPEN_SWITCH)
        for (i in 0..2) {
            val x = left + i * (w + 2f)
            bar(c, RectF(x, 219f, x + w, 234f), colors[i], labels[i], if (i == 2) 5.6f else 7f, actions[i])
        }
    }

    /** Faixa de mensagem à esquerda dos botões ("O que Chespin vai fazer?"). */
    private fun prompt(c: Canvas, right: Float, value: String) {
        // No alto, para não cobrir a barra de HP do seu Pokémon, que o jogo desenha embaixo à esquerda.
        val r = RectF(4f, 4f, min(right, 190f), 20f)
        paint.shader = LinearGradient(0f, r.top, 0f, r.bottom, 0xe6213a4f.toInt(), 0xe60f1d2a.toInt(), Shader.TileMode.CLAMP)
        paint.style = Paint.Style.FILL
        c.drawRoundRect(r, 5f, 5f, paint)
        paint.shader = null
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 1f
        paint.color = 0xff7fb2d6.toInt()
        c.drawRoundRect(r, 5f, 5f, paint)
        text(c, value, r.left + 7f, r.centerY(), 7.6f, -1, Paint.Align.LEFT)
    }

    /** Golpes: quatro barras retangulares na cor do tipo, nome e PP da batalha em andamento. */
    private fun moves(c: Canvas) {
        val shift = edgeShift()
        val right = 394f + shift
        val left = right - 150f
        val mon = activeMon()
        val w = (right - left - 3f) / 2f
        for (i in 0..3) {
            val x = left + (i % 2) * (w + 3f)
            val y = 187f + 25f * (i / 2)
            val pp = state[6 + 2 * i]
            val max = state[7 + 2 * i]
            val id = mon?.moves?.getOrNull(i) ?: if (max == 0) 0 else -1
            val r = RectF(x, y, x + w, y + 23f)
            if (max == 0 && id <= 0) {
                bar(c, r, 0xff8a8f8c.toInt(), "—", 8f, -2)
                continue
            }
            moveButton(c, r, 9 + i, id, pp, max, i)
        }
        val back = RectF(right - 42f, 172f, right, 184f)
        bar(c, back, 0xff6d7580.toInt(), "VOLTAR", 6f, 13)
    }


    private fun edgeShift(): Float {
        val right = if (host.width < host.height) 400f else min(400f, (host.width * .81f - dx) / scale)
        return right - 400f
    }

    // ---------- toque ----------

    fun touch(e: MotionEvent): Boolean {
        val index = e.actionIndex
        val id = e.getPointerId(index)
        if (e.actionMasked == MotionEvent.ACTION_CANCEL) {
            finger = -1
            down = null
            host.invalidate()
            return false
        }
        if (e.actionMasked == MotionEvent.ACTION_MOVE) return finger != -1 && e.pointerCount == 1
        if (id == finger && (e.actionMasked == MotionEvent.ACTION_UP || e.actionMasked == MotionEvent.ACTION_POINTER_UP)) {
            val hit = down
            finger = -1
            down = null
            if (hit != null && stamp == state[1] && hit.first.contains((e.getX(index) - dx) / scale, (e.getY(index) - dy) / scale)) {
                if (hit.second >= 200) {
                    local(hit.second)
                } else if (hit.second >= 100) {
                    menuCursor = hit.second - 100
                    menuActions.getOrNull(menuCursor)?.let {
                        when (it) {
                            PAGE_BAG, PAGE_DEX, PAGE_CARD, PAGE_SAVE, PAGE_OPTIONS -> {
                                page = it - PAGE_BAG + 1; listTop = 0; row = -1; pocket = 0
                                if (it == PAGE_OPTIONS) currentOptions().copyInto(wanted)
                            }
                            else -> NativeLibrary.cashewXYAction(it, stamp)
                        }
                    }
                } else if (hit.second >= 20) selected = if (selected == hit.second) -1 else hit.second
                else if (hit.second >= 0) NativeLibrary.cashewXYAction(hit.second, stamp)
            }
            host.invalidate()
            return true
        }
        if (finger != -1 || (e.actionMasked != MotionEvent.ACTION_DOWN && e.actionMasked != MotionEvent.ACTION_POINTER_DOWN)) return false
        val x = (e.getX(index) - dx) / scale
        val y = (e.getY(index) - dy) / scale
        // Prefere o botão por cima do painel; a Equipe nativa cobre a tela toda e não deixa toque vazar para o jogo.
        val hit = hits.lastOrNull { it.first.contains(x, y) && it.second >= 0 }
            ?: hits.firstOrNull { it.first.contains(x, y) }
            ?: if (nativeParty() || (state[0] == 2 && (page != 0 || state[2] and 4 != 0)) || (state[0] == 3 && page in 7..10))
                RectF(0f, 0f, 400f, 240f) to -1 else return false
        down = hit
        stamp = state[1]
        finger = id
        host.invalidate()
        return true
    }

    fun owns(id: Int) = finger == id

    private class Tables(
        val moves: List<MoveInfo?>, val species: List<String?>,
        val items: List<Pair<String, String>?>, val abilities: List<String?>
    )

    companion object {
        private const val INK = 0xff183323.toInt()
        private const val PAGE_BAG = -11
        private const val PAGE_DEX = -10
        private const val PAGE_CARD = -9
        private const val PAGE_SAVE = -7
        private const val PAGE_OPTIONS = -6
        private const val SAVE_YES = 207
        private const val OPT_CONFIRM = 208
        private const val OPEN_SWITCH = 209
        private const val OPEN_BBAG = 213
        private const val BPAGE_PREV = 214
        private const val BPAGE_NEXT = 215
        private const val FIELD_USE = 216
        private const val BCAT_BASE = 260
        private const val BITEM_BASE = 270
        private const val TARGET_BASE = 280
        // Remédios por categoria da Bolsa da batalha (números de item da geração 6).
        private val STATUS_ITEMS = setOf(18, 19, 20, 21, 22, 27, 36, 42, 54)
        private val HP_ITEMS = setOf(17, 23, 24, 25, 26, 28, 29, 30, 31, 32, 33, 34, 35, 37, 38, 39, 40, 41, 43, 134, 504)
        private const val SWITCH_BASE = 250
        private const val OPT_DEC = 230
        private const val OPT_INC = 240
        private val OPTION_VALUES = arrayOf(
            arrayOf("Lenta", "Normal", "Rápida"), arrayOf("Ligados", "Desligados"), arrayOf("Trocar", "Fixo")
        )
        private const val ROWS = 6
        private const val CLOSE_PAGE = 200
        private const val PREV_POCKET = 201
        private const val NEXT_POCKET = 202
        private const val LIST_UP = 203
        private const val LIST_DOWN = 204
        private const val OPEN_SUMMARY = 205
        private const val CLOSE_SUMMARY = 206
        private const val TAB_BASE = 210
        private const val ROW_BASE = 220

        private val NATURES = arrayOf(
            "Hardy", "Lonely", "Brave", "Adamant", "Naughty", "Bold", "Docile", "Relaxed", "Impish", "Lax",
            "Timid", "Hasty", "Serious", "Jolly", "Naive", "Modest", "Mild", "Quiet", "Bashful", "Rash",
            "Calm", "Gentle", "Sassy", "Careful", "Quirky"
        )
        private const val NEUTRAL = 0xff7d8a80.toInt()

        /** Cores dos 18 tipos, na ordem dos IDs do banco público (Normal = 1 … Fada = 18). */
        private val TYPE_NAMES = arrayOf(
            "NORMAL", "LUTA", "VOADOR", "VENENO", "TERRA", "PEDRA", "INSETO", "FANTASMA", "AÇO",
            "FOGO", "ÁGUA", "PLANTA", "ELÉTRICO", "PSÍQUICO", "GELO", "DRAGÃO", "SOMBRIO", "FADA"
        )

        private val TYPE_COLORS = intArrayOf(
            0xffa8a77a.toInt(), 0xffc22e28.toInt(), 0xffa98ff3.toInt(), 0xffa33ea1.toInt(),
            0xffe2bf65.toInt(), 0xffb6a136.toInt(), 0xffa6b91a.toInt(), 0xff735797.toInt(),
            0xffb7b7ce.toInt(), 0xffee8130.toInt(), 0xff6390f0.toInt(), 0xff7ac74c.toInt(),
            0xfff7d02c.toInt(), 0xfff95587.toInt(), 0xff96d9d6.toInt(), 0xff6f35fc.toInt(),
            0xff705746.toInt(), 0xffd685ad.toInt()
        )

        @Volatile private var cached: Tables? = null

        private fun tables(context: Context): Tables {
            cached?.let { return it }
            val moves = ArrayList<MoveInfo?>()
            val species = ArrayList<String?>()
            fun read(path: String, each: (List<String>, Int) -> Unit) = runCatching {
                context.assets.open(path).bufferedReader().useLines { lines ->
                    for (line in lines) {
                        if (line.startsWith("#")) continue
                        val f = line.split('|')
                        val id = f.getOrNull(0)?.toIntOrNull() ?: continue
                        if (id in 0..1024) each(f, id)
                    }
                }
            }
            read("xy/moves.txt") { f, id ->
                while (moves.size <= id) moves.add(null)
                moves[id] = MoveInfo(f.getOrElse(1) { "" }, f.getOrNull(2)?.toIntOrNull() ?: 0, f.getOrNull(3)?.toIntOrNull() ?: 0)
            }
            read("xy/species.txt") { f, id ->
                while (species.size <= id) species.add(null)
                species[id] = f.getOrNull(1)
            }
            val items = ArrayList<Pair<String, String>?>()
            read("xy/items.txt") { f, id ->
                while (items.size <= id) items.add(null)
                items[id] = f.getOrElse(1) { "" } to f.getOrElse(2) { "" }
            }
            val abilities = ArrayList<String?>()
            read("xy/abilities.txt") { f, id ->
                while (abilities.size <= id) abilities.add(null)
                abilities[id] = f.getOrNull(1)
            }
            return Tables(moves, species, items, abilities).also { cached = it }
        }

        private fun blend(a: Int, b: Int, t: Float): Int {
            fun ch(s: Int) = ((((a shr s) and 255) * (1 - t)) + (((b shr s) and 255) * t)).toInt() and 255
            return (0xff shl 24) or (ch(16) shl 16) or (ch(8) shl 8) or ch(0)
        }
    }
}
