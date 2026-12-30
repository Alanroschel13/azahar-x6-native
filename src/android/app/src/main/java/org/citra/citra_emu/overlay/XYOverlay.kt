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

    /** Um Pokémon do time, como o motor nativo o leu da memória e conferiu pela soma de verificação. */
    private class Mon(
        val species: Int, val level: Int, val hp: Int, val maxHp: Int, val status: Int,
        val moves: IntArray, val pp: IntArray, val nickname: String, val trainer: String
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
            }
            if (!state.contentEquals(next)) {
                val old = state[1]
                next.copyInto(state)
                if (state[1] != old) {
                    selected = -1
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
            2 -> menu(c)
            3 -> commands(c)
            4 -> moves(c)
            5 -> if (nativeParty()) partyScreen(c)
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
        Mon(n[0], n[1], n[2], n[3], n[4], IntArray(4) { n[5 + it] }, IntArray(4) { n[9 + it] }, f[13], f.getOrElse(14) { "" })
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
        outlined(c, name, r.centerX(), r.top + r.height() * .36f, 9.5f)
        if (info != null) {
            val tag = RectF(r.left + 4f, r.bottom - 12f, r.left + 40f, r.bottom - 4f)
            paint.shader = null
            paint.style = Paint.Style.FILL
            paint.color = 0x66000000
            c.drawRoundRect(tag, 4f, 4f, paint)
            outlined(c, TYPE_NAMES.getOrElse(info.type - 1) { "" }, tag.centerX(), tag.centerY(), 5.6f)
        }
        if (maxPp > 0) {
            text(c, "PP $pp/$maxPp", r.right - 5f, r.bottom - 8f, 7f,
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
            Triple("Pokédex", 4, 0), Triple("Pokémon", 2, 1), Triple("Bolsa", 3, 2), Triple(trainer, 4, 3),
            Triple("Salvar", 4, 4), Triple("Opções", 4, 5), Triple("Sair", 1, 6)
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
        val left = 270f + shift
        val right = 396f + shift
        val mon = activeMon()
        prompt(c, left - 6f, mon?.let { "O que ${it.nickname.ifBlank { speciesName(it.species) }} vai fazer?" } ?: "O que você vai fazer?")
        val fight = RectF(left, 182f, right, 207f)
        bar(c, fight, 0xffd92f3a.toInt(), "FIGHT", 13f, 5)
        // Selo da Poké Bola à esquerda, como o ícone do Pokémon no Omega Ruby.
        val cx = fight.left + 12f
        val cy = fight.centerY()
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = 0xfff04848.toInt()
        c.drawArc(RectF(cx - 7f, cy - 7f, cx + 7f, cy + 7f), 180f, 180f, true, paint)
        paint.color = -1
        c.drawArc(RectF(cx - 7f, cy - 7f, cx + 7f, cy + 7f), 0f, 180f, true, paint)
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 1.2f
        paint.color = 0xff222222.toInt()
        c.drawCircle(cx, cy, 7f, paint)
        c.drawLine(cx - 7f, cy, cx + 7f, cy, paint)
        paint.style = Paint.Style.FILL
        paint.color = -1
        c.drawCircle(cx, cy, 2.2f, paint)
        val w = (right - left - 6f) / 3f
        val labels = arrayOf("BAG", "RUN", "POKÉMON")
        val colors = intArrayOf(0xffe8b923.toInt(), 0xff3c8fe0.toInt(), 0xff4fb548.toInt())
        val actions = intArrayOf(6, 7, 8)
        for (i in 0..2) {
            val x = left + i * (w + 3f)
            bar(c, RectF(x, 211f, x + w, 232f), colors[i], labels[i], if (i == 2) 7.5f else 9f, actions[i])
        }
    }

    /** Faixa de mensagem à esquerda dos botões ("O que Chespin vai fazer?"). */
    private fun prompt(c: Canvas, right: Float, value: String) {
        // No alto, para não cobrir a barra de HP do seu Pokémon, que o jogo desenha embaixo à esquerda.
        val r = RectF(4f, 4f, min(right, 236f), 26f)
        paint.shader = LinearGradient(0f, r.top, 0f, r.bottom, 0xe6213a4f.toInt(), 0xe60f1d2a.toInt(), Shader.TileMode.CLAMP)
        paint.style = Paint.Style.FILL
        c.drawRoundRect(r, 5f, 5f, paint)
        paint.shader = null
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 1f
        paint.color = 0xff7fb2d6.toInt()
        c.drawRoundRect(r, 5f, 5f, paint)
        text(c, value, r.left + 9f, r.centerY(), 9.5f, -1, Paint.Align.LEFT)
    }

    /** Golpes: quatro barras retangulares na cor do tipo, nome e PP da batalha em andamento. */
    private fun moves(c: Canvas) {
        val shift = edgeShift()
        val left = 206f + shift
        val right = 396f + shift
        val mon = activeMon()
        val w = (right - left - 4f) / 2f
        for (i in 0..3) {
            val x = left + (i % 2) * (w + 4f)
            val y = 160f + 37f * (i / 2)
            val pp = state[6 + 2 * i]
            val max = state[7 + 2 * i]
            val id = mon?.moves?.getOrNull(i) ?: if (max == 0) 0 else -1
            val r = RectF(x, y, x + w, y + 34f)
            if (max == 0 && id <= 0) {
                bar(c, r, 0xff8a8f8c.toInt(), "—", 10f, -2)
                continue
            }
            moveButton(c, r, 9 + i, id, pp, max, i)
        }
        val back = RectF(right - 58f, 140f, right, 157f)
        bar(c, back, 0xff6d7580.toInt(), "VOLTAR", 8f, 13)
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
                if (hit.second >= 100) {
                    menuCursor = hit.second - 100
                    menuActions.getOrNull(menuCursor)?.let { NativeLibrary.cashewXYAction(it, stamp) }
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
            ?: if (nativeParty()) RectF(0f, 0f, 400f, 240f) to -1 else return false
        down = hit
        stamp = state[1]
        finger = id
        host.invalidate()
        return true
    }

    fun owns(id: Int) = finger == id

    private class Tables(val moves: List<MoveInfo?>, val species: List<String?>)

    companion object {
        private const val INK = 0xff183323.toInt()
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
            return Tables(moves, species).also { cached = it }
        }

        private fun blend(a: Int, b: Int, t: Float): Int {
            fun ch(s: Int) = ((((a shr s) and 255) * (1 - t)) + (((b shr s) and 255) * t)).toInt() and 255
            return (0xff shl 24) or (ch(16) shl 16) or (ch(8) shl 8) or ch(0)
        }
    }
}
