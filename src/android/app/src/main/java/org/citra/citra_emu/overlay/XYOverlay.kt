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
        val moves: IntArray, val pp: IntArray, val nickname: String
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
        Mon(n[0], n[1], n[2], n[3], n[4], IntArray(4) { n[5 + it] }, IntArray(4) { n[9 + it] }, f[13])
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

    /** Botão de golpe no estilo do jogo: cor do tipo, nome e PP. */
    private fun moveButton(c: Canvas, r: RectF, action: Int, id: Int, pp: Int, maxPp: Int, index: Int) {
        val info = if (id > 0) move(id) else null
        val color = if (info != null) TYPE_COLORS.getOrElse(info.type - 1) { NEUTRAL } else NEUTRAL
        if (action >= 0) hits.add(r to action)
        val light = blend(color, -1, if (pressed(action)) .15f else .45f)
        plate(c, r, r.height() / 2, light, color, blend(color, 0xff000000.toInt(), .45f))
        val name = when {
            info != null -> info.name
            id == 0 && maxPp == 0 -> "—"
            else -> "Golpe ${index + 1}"
        }
        text(c, name, r.centerX(), r.top + r.height() * .38f, 9.5f, -1)
        if (maxPp > 0) {
            val low = pp * 4 <= maxPp
            text(
                c, "PP $pp/$maxPp", r.centerX(), r.top + r.height() * .76f, 7.5f,
                if (pp == 0) 0xffff8a80.toInt() else if (low) 0xffffe082.toInt() else 0xffeaf6ea.toInt()
            )
        }
    }

    // ---------- telas ----------

    private fun menu(c: Canvas) {
        c.drawColor(0x64061710)
        val panel = RectF(92f, 22f, 308f, 218f)
        plate(c, panel, 8f, 0xffdbf1bf.toInt(), 0xff9ecf8c.toInt())
        chip(c, RectF(278f, 28f, 302f, 50f), 1, "✕")
        text(c, "Menu", 200f, 40f, 12f)
        val items = arrayOf(2 to "Pokémon", 3 to "Bolsa", 4 to "Menu do jogo")
        items.forEachIndexed { i, (action, label) ->
            val r = RectF(112f, 62f + 46f * i, 288f, 100f + 46f * i)
            hits.add(r to action)
            plate(c, r, 10f, -1, if (pressed(action)) 0xff91de59.toInt() else 0xffe6f0df.toInt())
            text(c, label, r.centerX(), r.centerY(), 11f)
            if (action == 2) {
                for ((k, m) in party.withIndex()) {
                    paint.shader = null
                    paint.style = Paint.Style.FILL
                    paint.color = if (m.hp == 0) 0xffb0b0b0.toInt() else 0xff5fd848.toInt()
                    c.drawCircle(r.left + 14f + k * 7f, r.centerY(), 2.4f, paint)
                }
            }
        }
        hits.add(panel to -1)
    }

    /** Equipe nativa: lida da memória do jogo e desenhada aqui. Nada vem da segunda tela. */
    private fun partyScreen(c: Canvas) {
        paint.shader = LinearGradient(0f, 0f, 0f, 240f, 0xff1d4d33.toInt(), 0xff0d2a1c.toInt(), Shader.TileMode.CLAMP)
        paint.style = Paint.Style.FILL
        c.drawRect(0f, 0f, 400f, 240f, paint)
        paint.shader = null
        text(c, "Pokémon", 200f, 14f, 12f, -1)
        chip(c, RectF(346f, 4f, 394f, 24f), 13, "Voltar")
        if (party.isEmpty()) {
            text(c, "Lendo a equipe…", 200f, 110f, 11f, -1)
            return
        }
        for ((i, m) in party.withIndex()) {
            val x = 8f + 194f * (i % 2)
            val y = 28f + 44f * (i / 2)
            val r = RectF(x, y, x + 190f, y + 40f)
            hits.add(r to (20 + i))
            val chosen = selected == 20 + i
            plate(
                c, r, 12f, if (chosen) 0xfff4ffd8.toInt() else -1,
                if (m.hp == 0) 0xffc9b8b8.toInt() else if (chosen) 0xffbfee8a.toInt() else 0xffd9ecd0.toInt()
            )
            val species = speciesName(m.species)
            text(c, m.nickname.ifBlank { species }, x + 10f, y + 11f, 9.5f, INK, Paint.Align.LEFT)
            text(c, "Nv. ${m.level}", x + 182f, y + 11f, 8.5f, INK, Paint.Align.RIGHT)
            if (m.nickname.isNotBlank() && m.nickname != species) {
                text(c, species, x + 10f, y + 22f, 7f, 0xff47604c.toInt(), Paint.Align.LEFT)
            }
            hpBar(c, x + 70f, y + 24f, 80f, m.hp, m.maxHp)
            text(c, "${m.hp}/${m.maxHp}", x + 182f, y + 24f, 7.5f, INK, Paint.Align.RIGHT)
            status(m.status)?.let { (label, color) ->
                plate(c, RectF(x + 10f, y + 28f, x + 34f, y + 37f), 3f, color, color, color)
                text(c, label, x + 22f, y + 32.5f, 6f, -1)
            }
        }
        val pick = party.getOrNull(selected - 20)
        if (pick == null) {
            text(c, "Toque em um Pokémon para ver os golpes", 200f, 172f, 9f, 0xffcfe8d2.toInt())
        } else {
            text(c, pick.nickname.ifBlank { speciesName(pick.species) }, 200f, 166f, 9f, -1)
            for (j in 0..3) {
                val x = 8f + 97f * j
                val id = pick.moves[j]
                val max = if (id == 0) 0 else move(id)?.pp ?: pick.pp[j]
                moveButton(c, RectF(x, 178f, x + 92f, 214f), -1, id, pick.pp[j], max, j)
            }
        }
        text(c, "B volta ao jogo", 200f, 228f, 7.5f, 0xff9fc4a6.toInt())
    }

    private fun status(code: Int): Pair<String, Int>? = when {
        code and 7 != 0 -> "DOR" to 0xff8c8c9c.toInt()
        code and 0x88 != 0 -> "ENV" to 0xffa040a0.toInt()
        code and 0x10 != 0 -> "QUE" to 0xffe0603c.toInt()
        code and 0x20 != 0 -> "CON" to 0xff6cc4e8.toInt()
        code and 0x40 != 0 -> "PAR" to 0xffd8b830.toInt()
        else -> null
    }

    private fun commands(c: Canvas) {
        val shift = edgeShift()
        val labels = arrayOf("LUTAR", "Bolsa", "Fugir", "Pokémon")
        val colors = intArrayOf(0xffcf3945.toInt(), 0xffdb942b.toInt(), 0xff418cde.toInt(), 0xff58ad51.toInt())
        for (i in 0..3) {
            val x = (if (i == 0) 335.5f else 293.5f + (i - 1) * 42f) + shift
            val y = if (i == 0) 163f else 214.5f
            val w = if (i == 0) 50f else 19f
            val h = if (i == 0) 29f else 19f
            val r = RectF(x - w, y - h, x + w, y + h)
            hits.add(r to (5 + i))
            paint.style = Paint.Style.FILL
            paint.color = -1
            paint.shader = LinearGradient(0f, r.top, 0f, r.bottom, 0xffffffff.toInt(), colors[i], Shader.TileMode.CLAMP)
            c.drawOval(r, paint)
            paint.shader = null
            paint.style = Paint.Style.STROKE
            paint.strokeWidth = 1.4f
            paint.color = if (down?.second == 5 + i) 0xffffdd62.toInt() else 0xff34352c.toInt()
            c.drawOval(r, paint)
            text(c, labels[i], x, y, if (i == 0) 13f else 7f, 0xff171c1a.toInt())
        }
    }

    /** Golpes redesenhados: nome e cor do tipo das tabelas públicas, PP da batalha em andamento. */
    private fun moves(c: Canvas) {
        val shift = edgeShift()
        val mon = activeMon()
        for (i in 0..3) {
            val x = 196f + 100f * (i % 2) + shift
            val y = 116f + 40f * (i / 2)
            val pp = state[6 + 2 * i]
            val max = state[7 + 2 * i]
            val id = mon?.moves?.getOrNull(i) ?: if (max == 0) 0 else -1
            val r = RectF(x, y, x + 96f, y + 36f)
            if (max == 0 && id <= 0) {
                plate(c, r, 18f, 0x66ffffff, 0x66b0b0b0, 0x66404040)
                text(c, "—", r.centerX(), r.centerY(), 10f, 0xff404040.toInt())
                continue
            }
            moveButton(c, r, 9 + i, id, pp, max, i)
        }
        val back = RectF(354f + shift, 198f, 394f + shift, 232f)
        hits.add(back to 13)
        plate(c, back, 17f, -1, if (pressed(13)) 0xff91de59.toInt() else 0xffd8d8d8.toInt(), 0xff34352c.toInt())
        text(c, "↩", back.centerX(), back.centerY(), 13f)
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
                if (hit.second >= 20) selected = if (selected == hit.second) -1 else hit.second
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
