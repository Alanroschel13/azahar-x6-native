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
internal class XYOverlay(private val host: View, private val overControl: (Int, Int) -> Boolean = { _, _ -> false }) {
    init {
        active = this
    }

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
    private var detailMove = -1
    private var moveData = IntArray(0)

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

    private var font: XYFont? = null
    private var fontPending = false
    private var fontDone = false
    private var session = 0
    private val portraits = android.util.LruCache<Int, android.graphics.Bitmap>(6)
    private val unavailable = mutableSetOf<Int>()
    private var loading: Int? = null
    private val portraitPaint = Paint(Paint.FILTER_BITMAP_FLAG)
    private val pixelPaint = Paint().apply { isFilterBitmap = false } // ícones em pixel nítido, sem criar Paint por quadro

    private fun loadFont() {
        if (fontPending || fontDone) return
        fontPending = true
        val token = session
        worker.execute {
            val bytes = NativeLibrary.cashewXYFont()
            val face = bytes?.let { XYFont.load(it) }
            val stats = if (bytes != null) NativeLibrary.cashewXYMoves() else IntArray(0)
            host.post {
                if (session == token) {
                    fontPending = false
                    fontDone = bytes != null
                    font = face
                    moveData = stats
                    if (bytes != null) host.invalidate()
                }
            }
        }
    }

    private fun portrait(m: Mon): android.graphics.Bitmap? {
        val key = iconKey(m) or (if (m.shiny) 0x2000 else 0)
        portraits.get(key)?.let { return it }
        if (key in unavailable || loading != null) return null
        val token = session
        loading = key
        worker.execute {
            val raw = NativeLibrary.cashewXYModel(key)
            val bitmap = if (raw != null && raw.size == 384 * 384 + 2)
                android.graphics.Bitmap.createBitmap(raw, 2, 384, 384, 384, android.graphics.Bitmap.Config.ARGB_8888)
            else null
            host.postDelayed({
                if (session == token) {
                    loading = null
                    if (bitmap != null) portraits.put(key, bitmap)
                    else if (raw != null) unavailable.add(key)
                    host.invalidate()
                }
            }, if (raw == null) 300L else 0L)
        }
        return null
    }

    // ---------- Pokémon ao vivo no Resumo (o Resumo do jogo aberto por trás, na tela escondida) ----------
    private var liveOn = false // o núcleo aceitou o kind 10: o Resumo do jogo está aberto (ou abrindo) por trás
    private var liveSent = -1 // integrante em que o Resumo do jogo estará depois dos passos já aceitos (kind 11)
    private var liveTries = 0
    private var liveRetryAt = 0L
    private var liveCloseUntil = 0L // kind 12 recusado (sequência de abertura ainda rodando): tenta de novo até aqui
    private var liveBitmap: android.graphics.Bitmap? = null // reaproveitado enquanto o tamanho do recorte não muda
    private var liveFrameSlot = -1
    private var liveSerial = Int.MIN_VALUE
    private val liveFrame = IntArray(4 + 192 * 264) // buffer do JNI, reaproveitado em todo quadro
    private val liveBox = RectF()

    /** O Resumo 16:9 está na frente: pela Equipe nativa, ou pelo Resumo vivo enquanto o jogo troca de cena por trás. */
    private fun summaryOpen() = page == 4 && (nativeParty() ||
        (liveOn && (state[0] == 2 || state[0] == 5) && state[2] and 3 == 0))

    /** Chamado pelo poll (~30 vezes por segundo): abre, acompanha e fecha o Resumo do jogo por trás. */
    private fun syncLive() {
        val now = android.os.SystemClock.uptimeMillis()
        val target = selected - 20
        if (!summaryOpen() || party.getOrNull(target) == null) {
            liveTries = 0
            if (liveOn || liveCloseUntil > now) closeLive(now)
            return
        }
        if (!liveOn) {
            // Só da Equipe nativa parada (sem sequência, Bolsa ou batalha); se o núcleo recusar, tenta de novo.
            if (liveTries < 8 && now >= liveRetryAt && state[2] and 7 == 0) {
                liveTries++
                liveRetryAt = now + 700L
                if (NativeLibrary.cashewXYScript(10, intArrayOf(target))) {
                    liveOn = true
                    liveSent = target
                    liveFrameSlot = -1
                    liveSerial = Int.MIN_VALUE
                    liveCloseUntil = 0L
                }
            }
            return
        }
        // Um passo por quadro até o Resumo do jogo chegar ao integrante mostrado. O jogo dá a volta
        // (último <-> primeiro), então o caminho mais curto pode passar pela volta.
        val n = party.size
        if (liveSent != target && n > 1) {
            val ahead = (target - liveSent + n) % n
            val dir = if (ahead <= n / 2) 1 else -1
            if (NativeLibrary.cashewXYScript(11, intArrayOf(dir))) liveSent = (liveSent + dir + n) % n
        }
        readLive()
    }

    /** Copia o quadro novo no Bitmap já existente; só cria outro se o tamanho do recorte mudar. */
    private fun readLive() {
        val f = liveFrame
        if (!NativeLibrary.cashewXYLive(f)) return
        if (f[0] == liveSerial) return // só quadro novo
        val w = f[2]
        val h = f[3]
        if (w <= 0 || h <= 0 || 4 + w * h > f.size) return
        var bmp = liveBitmap
        if (bmp == null || bmp.width != w || bmp.height != h) {
            bmp = android.graphics.Bitmap.createBitmap(w, h, android.graphics.Bitmap.Config.ARGB_8888)
            liveBitmap = bmp
        }
        bmp.setPixels(f, 4, w, 0, 0, w, h)
        liveSerial = f[0]
        liveFrameSlot = f[1]
        host.invalidate()
    }

    /** Fecha o Resumo do jogo (kind 12). Em batalha ou fora do menu o núcleo já fechou sozinho. */
    private fun closeLive(now: Long) {
        val wasOn = liveOn
        liveOn = false
        liveFrameSlot = -1
        if (state[2] and 1 != 0 || state[0] !in 2..5) {
            liveCloseUntil = 0L
            return
        }
        if (NativeLibrary.cashewXYScript(12, IntArray(0))) {
            liveCloseUntil = 0L
            // A Equipe nativa continua aberta (o núcleo não muda detail): nada a reabrir nem a deixar pendurado.
        } else if (wasOn) {
            liveCloseUntil = now + 8000L
        } else if (now >= liveCloseUntil) {
            liveCloseUntil = 0L
        }
    }

    /** Desenha o quadro vivo na caixa do modelo, mantendo a proporção, com filtro (é 3D) e moldura fina. */
    private fun drawLive(c: Canvas, bmp: android.graphics.Bitmap) {
        val k = min(66f / bmp.width, 62f / bmp.height)
        val w = bmp.width * k
        val h = bmp.height * k
        liveBox.set(63f - w / 2, 203f - h, 63f + w / 2, 203f)
        c.save()
        c.clipRect(liveBox)
        c.drawBitmap(bmp, null, liveBox, portraitPaint)
        c.restore()
        paint.shader = null
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = .55f
        paint.color = 0xff70675b.toInt()
        c.drawRect(liveBox, paint)
        paint.style = Paint.Style.FILL
    }

    private var wasBusy = false
    private var afterScript: (() -> Unit)? = null
    private var restore: Pair<Int, Int>? = null // (selected, page) para voltar depois da sequência
    private var partyMode = 0 // 0 normal, 1 mover, 2 itens
    private var firstPick = -1

    /** Um Pokémon do time, como o motor nativo o leu da memória e conferiu pela soma de verificação. */
    private class Mon(
        val species: Int, val level: Int, val hp: Int, val maxHp: Int, val status: Int,
        val moves: IntArray, val pp: IntArray, val nickname: String, val trainer: String,
        val item: Int = 0, val ability: Int = 0, val nature: Int = -1, val exp: Int = 0,
        val stats: IntArray = IntArray(5), val tid: Int = 0, val gender: Int = 2,
        val metYear: Int = 0, val metMonth: Int = 0, val metDay: Int = 0, val metLocation: Int = 0,
        val metLevel: Int = 0, val ball: Int = 0, val form: Int = 0, val shiny: Boolean = false,
        val characteristic: Int = -1, val markings: Int = 0, val ups: IntArray = IntArray(4)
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
                loadFont()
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
            val busyNow = active && next[2] and 4 != 0
            if (wasBusy && !busyNow) {
                val after = afterScript
                afterScript = null
                after?.invoke()
            }
            wasBusy = busyNow
            if (!state.contentEquals(next)) {
                val old = state[1]
                next.copyInto(state)
                // Com o Resumo vivo, o jogo muda de cena por trás (Equipe -> Resumo): o Resumo próprio continua aberto.
                val keepSummary = liveOn && page == 4 && (state[0] == 2 || state[0] == 5) && state[2] and 3 == 0
                if (state[1] != old && keepSummary) {
                    hits.clear()
                    if (down != null) stamp = state[1] // o toque em andamento não se perde na troca de cena
                } else if (state[1] != old) {
                    val back = restore?.takeIf { state[0] == 5 }
                    restore = if (back != null) null else restore
                    selected = back?.first ?: -1
                    page = back?.second ?: 0
                    focus = -1
                    row = -1
                    down = null
                    hits.clear()
                    partyTick = 0
                }
                changed = true
            }
            // Os ícones chegam do motor nativo alguns instantes depois de abrir o jogo: redesenha até chegarem.
            if (active && next[0] == 5 && partyTick % 8 == 1 && party.any { iconCache[iconKey(it)] == null }) changed = true
            if (changed) host.invalidate()
            syncLive()
            host.postDelayed(this, if (active) 32L else 120L)
        }
    }

    fun stop() {
        // A tela única saiu (overlay destruído, toque desligado...): nunca deixar o jogo preso no Resumo.
        if (liveOn || liveCloseUntil > 0L) closeLive(android.os.SystemClock.uptimeMillis())
        liveCloseUntil = 0L
        liveTries = 0
        liveBitmap = null
        session++
        loading = null
        fontPending = false
        fontDone = false
        font = null
        moveData = IntArray(0)
        portraits.evictAll()
        unavailable.clear()
        iconCache.clear()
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
        val width = if (summaryOpen()) WIDE else 400f
        scale = min(host.width / width, host.height / 240f)
        dx = (host.width - width * scale) / 2
        dy = if (host.width < host.height) 0f else (host.height - 240 * scale) / 2
        c.save()
        c.translate(dx, dy)
        c.scale(scale, scale)
        if (summaryOpen()) summaryScreen(c) else when (state[0]) {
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
            5 -> if (nativeParty()) partyScreen(c)
        }
        drawFocus(c)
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
            IntArray(5) { extra.getOrElse(4 + it) { 0 } }, extra.getOrElse(9) { 0 }, extra.getOrElse(10) { 2 },
            extra.getOrElse(11) { 0 }, extra.getOrElse(12) { 0 }, extra.getOrElse(13) { 0 }, extra.getOrElse(14) { 0 },
            extra.getOrElse(15) { 0 }, extra.getOrElse(16) { 0 }, extra.getOrElse(17) { 0 }, extra.getOrNull(18) == 1,
            extra.getOrElse(19) { -1 }, extra.getOrElse(20) { 0 }, IntArray(4) { extra.getOrElse(21 + it) { 0 } })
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
        if (font?.draw(c, value, x, y, size, color, align) == true) return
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
        paint.style = Paint.Style.FILL
        paint.color = -1
        if (font?.draw(c, value, x, y, size, -1, align, true) == true) return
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
            Triple("Pokédex", if (save.dex.isNotEmpty()) PAGE_DEX else 4, 0), Triple("Pokémon", PAGE_PARTY, 1),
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
            OPEN_SUMMARY -> { page = 4; detailMove = -1 }
            CLOSE_SUMMARY -> page = 0
            PARTY_MOVE -> { partyMode = if (partyMode == 1) 0 else 1; firstPick = -1 }
            PARTY_ITEMS -> { partyMode = if (partyMode == 2) 0 else 2; firstPick = -1 }
            SUMMARY_PREV, SUMMARY_NEXT -> if (party.isNotEmpty()) {
                val n = party.size
                val cur = (selected - 20).coerceIn(0, n - 1)
                val nxt = (cur + if (code == SUMMARY_NEXT) 1 else n - 1) % n
                selected = 20 + nxt
                focus = selected
                detailMove = -1
            }
            in DETAIL_BASE until DETAIL_BASE + 4 -> detailMove = code - DETAIL_BASE
            in MEMBER_BASE until MEMBER_BASE + 6 -> {
                selected = 20 + code - MEMBER_BASE
                focus = selected
                detailMove = -1
            }
            PARTY_BACK -> NativeLibrary.cashewXYAction(13, state[1])
            DETAIL_BACK -> if (detailMove >= 0) detailMove = -1 else page = 0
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

    /** Equipe no estilo da tela do jogo (desenho do usuário): cartões verdes, ícone do próprio jogo, nível e HP. */
    private fun partyScreen(c: Canvas) {
        paint.shader = LinearGradient(0f, 0f, 0f, 240f, 0xff4b9480.toInt(), 0xff86c9ad.toInt(), Shader.TileMode.CLAMP)
        paint.style = Paint.Style.FILL
        c.drawRect(0f, 0f, 400f, 240f, paint)
        paint.shader = null
        paint.color = 0x14ffffff
        paint.strokeWidth = 1.2f
        paint.style = Paint.Style.STROKE
        var k = -240f
        while (k < 400f) { c.drawLine(k, 240f, k + 240f, 0f, paint); k += 5f }
        // Aba do título.
        val tab = android.graphics.Path()
        tab.moveTo(124f, 0f); tab.lineTo(276f, 0f); tab.lineTo(266f, 15f); tab.lineTo(134f, 15f); tab.close()
        paint.style = Paint.Style.FILL
        paint.color = 0xfff4f4f4.toInt()
        c.drawPath(tab, paint)
        text(c, if (partyMode == 0) "EQUIPE" else if (partyMode == 1) "MOVER: escolha dois Pokémon" else "ITENS: escolha dois Pokémon",
            200f, 7.5f, 7.5f, 0xff3a3a3a.toInt())
        if (party.isEmpty()) {
            text(c, "Lendo a equipe…", 200f, 110f, 11f, -1)
        }
        for ((i, m) in party.withIndex()) {
            val x = if (i % 2 == 0) 30f else 206f
            val y = 22f + 62f * (i / 2) + if (i % 2 == 1) 9f else 0f
            val r = RectF(x, y, x + 164f, y + 52f)
            hits.add(r to (20 + i))
            partyCard(c, r, i, m, partyMode != 0 && firstPick == i)
        }
        // Barra de baixo: MOVER, ITENS, fechar e voltar.
        paint.shader = LinearGradient(0f, 214f, 0f, 240f, 0xfffafafa.toInt(), 0xffdcdcdc.toInt(), Shader.TileMode.CLAMP)
        paint.style = Paint.Style.FILL
        c.drawRect(0f, 214f, 400f, 240f, paint)
        paint.shader = null
        darkPill(c, RectF(8f, 218f, 92f, 237f), "⇄  MOVER", PARTY_MOVE, partyMode == 1)
        darkPill(c, RectF(98f, 218f, 182f, 237f), "⇄  ITENS", PARTY_ITEMS, partyMode == 2)
        roundButton(c, 344f, 227.5f, 0xffd8302a.toInt(), "✕", 13)
        roundButton(c, 378f, 227.5f, 0xff2f74d0.toInt(), "↩", PARTY_BACK)
    }

    private fun partyCard(c: Canvas, r: RectF, slot: Int, m: Mon, marked: Boolean) {
        val h = r.height()
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = 0xff2f7d24.toInt()
        c.drawRoundRect(r, h / 2, h / 2, paint)
        val inner = RectF(r.left + 2.2f, r.top + 2.2f, r.right - 2.2f, r.bottom - 2.2f)
        paint.shader = LinearGradient(0f, inner.top, 0f, inner.bottom,
            intArrayOf(-1, 0xfff2f2f2.toInt(), 0xffd6d9d6.toInt()), floatArrayOf(0f, .55f, 1f), Shader.TileMode.CLAMP)
        c.drawRoundRect(inner, inner.height() / 2, inner.height() / 2, paint)
        paint.shader = null
        if (m.hp == 0) { paint.color = 0x55d06060; c.drawRoundRect(inner, inner.height() / 2, inner.height() / 2, paint) }
        // Aba verde do nível, em cima à direita.
        val lv = RectF(r.left + 76f, r.top - 1f, r.right - 26f, r.top + 11f)
        paint.color = 0xff2f7d24.toInt()
        c.drawRoundRect(lv, 6f, 6f, paint)
        outlined(c, "Lv. ${m.level}", lv.centerX(), lv.centerY(), 7.5f)
        // Proporções da referência: ícone pequeno no canto de cima à esquerda (como no jogo, ~1 pixel do ícone
        // por ponto), nome ao lado, e embaixo a etiqueta HP, a barra e os números, sem nada se sobrepor.
        iconFor(m)?.let { bmp -> drawFit(c, bmp, RectF(r.left + 9f, r.top + 4f, r.left + 35f, r.top + 27f), 0.75f) }
        text(c, m.nickname.ifBlank { speciesName(m.species) }, r.left + 40f, r.top + 17f, 10f, 0xff222222.toInt(), Paint.Align.LEFT)
        when (m.gender) {
            0 -> text(c, "♂", r.right - 15f, r.top + 17f, 10f, 0xff2f80e0.toInt())
            1 -> text(c, "♀", r.right - 15f, r.top + 17f, 10f, 0xffe03a3a.toInt())
        }
        val hpChip = RectF(r.left + 24f, r.top + 28f, r.left + 37f, r.top + 34.5f)
        paint.color = 0xff333333.toInt()
        c.drawRoundRect(hpChip, 2f, 2f, paint)
        text(c, "HP", hpChip.centerX(), hpChip.centerY(), 4.6f, -1)
        hpBar(c, r.left + 38f, r.top + 31.2f, 76f, m.hp, m.maxHp)
        outlined(c, "${m.hp} / ${m.maxHp}", r.left + 70f, r.top + 41.5f, 7f)
        status(m.status)?.let { (label, color) ->
            plate(c, RectF(r.right - 42f, r.top + 37f, r.right - 20f, r.top + 46f), 3f, color, color, color)
            text(c, label, r.right - 31f, r.top + 41.5f, 5.5f, -1)
        }
        if (marked || pressed(20 + slot)) brackets(c, r)
    }

    /** Cantos vermelhos de seleção, como no jogo. */
    private fun brackets(c: Canvas, r: RectF) {
        paint.shader = null
        paint.style = Paint.Style.STROKE
        paint.strokeWidth = 2f
        paint.strokeCap = Paint.Cap.ROUND
        paint.color = 0xffe0302a.toInt()
        val o = RectF(r.left - 3f, r.top - 3f, r.right + 3f, r.bottom + 3f)
        val d = 16f
        c.drawArc(RectF(o.left, o.top, o.left + d, o.top + d), 180f, 90f, false, paint)
        c.drawArc(RectF(o.right - d, o.top, o.right, o.top + d), 270f, 90f, false, paint)
        c.drawArc(RectF(o.left, o.bottom - d, o.left + d, o.bottom), 90f, 90f, false, paint)
        c.drawArc(RectF(o.right - d, o.bottom - d, o.right, o.bottom), 0f, 90f, false, paint)
        paint.style = Paint.Style.FILL
    }

    private fun darkPill(c: Canvas, r: RectF, label: String, code: Int, on: Boolean) {
        hits.add(r to code)
        paint.shader = LinearGradient(0f, r.top, 0f, r.bottom, 0xff4a4a4a.toInt(), 0xff1e1e1e.toInt(), Shader.TileMode.CLAMP)
        paint.style = Paint.Style.FILL
        c.drawRoundRect(r, r.height() / 2, r.height() / 2, paint)
        paint.shader = null
        if (on || pressed(code)) brackets(c, r)
        text(c, label, r.centerX(), r.centerY(), 8f, -1)
    }

    private fun roundButton(c: Canvas, cx: Float, cy: Float, color: Int, label: String, code: Int) {
        val r = RectF(cx - 10f, cy - 10f, cx + 10f, cy + 10f)
        hits.add(r to code)
        paint.style = Paint.Style.FILL
        paint.shader = null
        paint.color = 0xff202020.toInt()
        c.drawOval(r, paint)
        paint.shader = LinearGradient(0f, r.top, 0f, r.bottom, blend(color, -1, .3f), color, Shader.TileMode.CLAMP)
        c.drawOval(RectF(r.left + 2f, r.top + 2f, r.right - 2f, r.bottom - 2f), paint)
        paint.shader = null
        outlined(c, label, cx, cy, 9f)
    }

    /** O resumo usa uma única superfície de 16:9. Todos os alvos usam as mesmas coordenadas. */
    private fun summaryScreen(c: Canvas) {
        val slot = selected - 20
        val m = party.getOrNull(slot) ?: run { page = 0; return }
        val species = speciesName(m.species)
        val info = speciesInfo(m.species)
        val dark = 0xff211c19.toInt()
        val left = Paint.Align.LEFT
        val right = Paint.Align.RIGHT
        val tile = Shader.TileMode.CLAMP
        fun rect(x: Float, y: Float, end: Float, bottom: Float, tint: Int) {
            paint.shader = null
            paint.style = Paint.Style.FILL
            paint.color = tint
            c.drawRect(x, y, end, bottom, paint)
        }
        fun ribbon(x: Float, y: Float, width: Float, height: Float, tint: Int = 0xff524137.toInt()) {
            paint.style = Paint.Style.FILL
            paint.color = -1
            paint.shader = LinearGradient(x + width * .68f, y, x + width, y, tint, tint and 0xffffff, tile)
            c.drawRect(x, y, x + width, y + height, paint)
            paint.shader = null
        }
        fun label(s: String, x: Float, y: Float, width: Float, size: Float, color: Int, align: Paint.Align = left) {
            paint.textSize = size
            paint.typeface = Typeface.DEFAULT_BOLD
            val measured = font?.measure(s, size) ?: paint.measureText(s)
            text(c, s, x, y, if (measured > width) size * width / measured else size, color, align)
        }
        fun paper(r: RectF, accent: Int) {
            rect(r.left + 1, r.top + 1, r.right + 1, r.bottom + 1, 0x44503c31)
            rect(r.left, r.top, r.right, r.bottom, 0xff70675b.toInt())
            rect(r.left + .55f, r.top + .5f, r.right - .55f, r.bottom - .55f, 0xfff3f1ed.toInt())
            rect(r.left + .6f, r.top + .5f, r.right - .6f, r.top + 3.6f, accent)
        }
        fun line(y: Float, key: String, value: String, tint: Int = dark) {
            val keySize = 8f
            val pos = 251f
            label(key, pos, y, 81f, keySize, dark)
            paint.textSize = keySize
            val width = min(81f, font?.measure(key, keySize) ?: paint.measureText(key))
            label(value, pos + width + 3f, y, 156f - width, keySize, tint)
        }

        rect(0f, 0f, WIDE, 240f, 0xffeee6db.toInt())
        rect(0f, 0f, WIDE, 120f, 0xffe7d9c8.toInt())
        paint.strokeWidth = .55f
        paint.color = 0x11000000
        var x = -240f
        while (x < WIDE) {
            c.drawLine(x, 240f, x + 240f, 0f, paint)
            x += 2.6f
        }
        ribbon(0f, 2f, WIDE / 2, 3f, 0xffea8142.toInt())
        ribbon(WIDE / 2, 2f, WIDE / 2, 3f, 0xff609050.toInt())
        fun idRow(y: Float, key: String, value: String, h: Float = 10f) {
            ribbon(0f, y, 105f, h - .45f)
            text(c, key, 3f, y + 4.8f, 7.6f, -1, left)
            paint.textSize = 7.6f
            val width = if (h > 11f) 90f else 91f - (font?.measure(key, 7.6f) ?: paint.measureText(key))
            label(value, 94f, y + h - 5.3f, width, 8f, -1, right)
        }
        if (info.number > 0) {
            idRow(13f, "Nº Pokédex", "%03d".format(info.number))
            val regionColor = when (info.region) {
                13 -> 0xff89cff5.toInt()
                14 -> 0xffef9a72.toInt()
                else -> 0xffe8e9eb.toInt()
            }
            paint.color = dark
            c.drawCircle(67f, 17.6f, 4.5f, paint)
            text(c, "◆", 67f, 17.6f, 6f, regionColor)
        } else idRow(13f, "Nº nacional", "%03d".format(m.species))
        idRow(23f, "Nome", species)
        idRow(33f, "Tipo", "")
        val types = info.types.filter { it > 0 }
        types.forEachIndexed { i, type -> typeBadge(c, if (types.size == 1) 43f else 24f + 35f * i, 37.8f, type) }
        idRow(43f, "Treinador", m.trainer)
        idRow(53f, "ID", "%05d".format(m.tid))
        idRow(63f, "Experiência", m.exp.toString(), 20f)
        val next = expFor(info.growth, m.level + 1)
        val cur = expFor(info.growth, m.level)
        idRow(83f, "Próximo nível", if (m.level >= 100 || next == 0) "—" else maxOf(0, next - m.exp).toString(), 21f)
        val fraction = if (next > cur) ((m.exp - cur).toFloat() / (next - cur)).coerceIn(0f, 1f) else 1f
        rect(32f, 105f, 93f, 109f, dark)
        text(c, "EXP", 33f, 107f, 4.1f, -1, left)
        rect(43f, 106f, 92f, 108f, 0xffc6bfb8.toInt())
        rect(43f, 106f, 43f + fraction * 49, 108f, 0xff349aea.toInt())

        fun stat(y: Float, key: String, value: String, tint: Int, valueColor: Int = -1) {
            ribbon(111f, y, 111f, 9.7f)
            rect(111f, y, 113.6f, y + 9.7f, tint)
            text(c, key, 120f, y + 4.8f, 8f, -1, left)
            text(c, value, 198f, y + 4.8f, 8.6f, valueColor, right)
        }
        stat(12f, "HP", "${m.hp}  /  ${m.maxHp}", 0xff6bdf87.toInt())
        hpBar(c, 155f, 24.5f, 49f, m.hp, m.maxHp)
        val keys = arrayOf("Ataque", "Defesa", "Velocidade", "At. Esp.", "Def. Esp.")
        val colors = intArrayOf(0xfff6db70.toInt(), 0xffff9454.toInt(), 0xffed91bf.toInt(), 0xff78cbef.toInt(), 0xff91a6e2.toInt())
        val up = m.nature / 5
        val downStat = m.nature % 5
        intArrayOf(0, 1, 3, 4, 2).forEachIndexed { i, s ->
            val tint = when {
                m.nature !in 0..24 || up == downStat -> -1
                s == up -> 0xffffb3ae.toInt()
                s == downStat -> 0xffaccaff.toInt()
                else -> -1
            }
            stat(30f + 10f * i, keys[s], m.stats[s].toString(), colors[s], tint)
        }
        ribbon(101f, 84f, 129f, 10f)
        ribbon(101f, 94f, 129f, 23f, 0xff816e60.toInt())
        label(abilityName(m.ability), 104f, 89f, 109f, 8f, -1)
        wrap(c, abilityInfo(m.ability), 104f, 99.5f, 119f, 6.8f, 2, -1)

        paper(RectF(244f, 7f, 418f, 109f), 0xff608447.toInt())
        for (i in 0..8) rect(250f, 25f + i * 9.8f, 412f, 25.35f + i * 9.8f, 0x447e776b)
        val link = 0xff226caa.toInt()
        line(20f, "Natureza:", NATURES.getOrElse(m.nature) { "—" }, link)
        line(29.8f, "Encontrado em:", if (m.metYear > 0) "%02d/%02d/%d".format(m.metDay, m.metMonth, m.metYear) else "—")
        line(39.6f, "Local:", locationName(m.metLocation), link)
        line(49.4f, "Nível ao encontrar:", if (m.metLevel > 0) m.metLevel.toString() else "—")
        line(59.2f, "Característica:", TRAITS.getOrElse(m.characteristic) { "—" })

        ribbon(0f, 120f, 95f, 10f)
        ribbon(0f, 130f, 95f, 10f, 0xff877064.toInt())
        label(m.nickname.ifBlank { species }, 6f, 125f, 65f, 8.5f, -1)
        if (m.gender in 0..1) text(c, if (m.gender == 0) "♂" else "♀", 78f, 125f, 9f,
            if (m.gender == 0) 0xff71beff.toInt() else 0xffff99b2.toInt())
        text(c, "Nv.    ${m.level}", 12f, 135f, 8f, -1, left)
        if (m.shiny) text(c, "★", 76f, 135f, 7f, 0xffffd13a.toInt())
        // A coluna de Poké Bolas também seleciona diretamente o integrante.
        party.take(6).forEachIndexed { i, mon ->
            val step = 70f / party.size.coerceAtLeast(1)
            val cy = if (party.size < 5) 140f + step * (i + .5f) else 146f + i * 11.6f
            val cx = if (i == slot) 18f else 7f
            hits.add(RectF(0f, 140f + step * i, 30f, 140f + step * (i + 1)) to (MEMBER_BASE + i))
            paint.color = dark
            c.drawOval(RectF(cx - 5.7f, cy - 4.7f, cx + 5.7f, cy + 4.7f), paint)
            paint.color = if (mon.hp == 0) 0xff958a83.toInt() else 0xffed7047.toInt()
            c.drawArc(RectF(cx - 5f, cy - 4f, cx + 5f, cy + 4f), 180f, 180f, true, paint)
            paint.color = -1
            c.drawArc(RectF(cx - 5f, cy - 3.4f, cx + 5f, cy + 4.5f), 0f, 180f, true, paint)
            paint.color = dark
            c.drawCircle(cx, cy, 1.85f, paint)
            paint.color = -1
            c.drawCircle(cx, cy, 1.1f, paint)
        }
        paint.color = 0x16705a47
        c.drawCircle(56f, 177f, 28f, paint)
        paint.color = 0x38544230
        c.drawOval(RectF(29f, 194f, 77f, 200f), paint)
        val art = RectF(30f, 146f, 84f, 200f)
        // Ao vivo quando o jogo já mandou um quadro deste integrante; senão o retrato estático (reserva).
        val live = liveBitmap?.takeIf { liveOn && liveFrameSlot == slot }
        if (live != null) drawLive(c, live)
        else portrait(m)?.let { c.drawBitmap(it, null, art, portraitPaint) }
            ?: iconFor(m)?.let { drawFit(c, it, art, .85f) }
        "●▲■♥★◆".forEachIndexed { i, symbol ->
            text(c, symbol.toString(), 43f + 7f * i, 206f, 5.3f, if (m.markings and (1 shl i) == 0) 0xff96877c.toInt() else dark)
        }
        ribbon(0f, 211f, 98f, 10f)
        label(if (m.item == 0) "Nenhum" else itemName(m.item), 3f, 216f, 85f, 7.6f, -1)

        for (i in 0..3) {
            val id = m.moves[i]
            val y = 123f + i * 24.7f
            val r = RectF(99f, y, 224f, y + 22f)
            if (id != 0) hits.add(RectF(r.left, y - 1f, r.right, y + 23f) to (DETAIL_BASE + i))
            val base = basePP(id)
            movePill(c, r, id, m.pp[i], base + base * m.ups[i] / 5, i)
        }
        paper(RectF(252f, 121f, 410f, 224f), 0xffbf3450.toInt())
        val id = m.moves.getOrNull(detailMove) ?: 0
        if (id > 0) {
            val data = moveData
            val infoMove = move(id)
            label(infoMove?.name ?: "—", 260f, 135f, 95f, 9.5f, dark)
            if (infoMove != null) typeBadge(c, 368f, 135f, infoMove.type)
            val known = data.getOrNull(id * 4 + 3)?.let { it > 0 } == true
            fun detail(y: Float, key: String, value: String) {
                rect(259f, y + 6f, 403f, y + 6.5f, 0x337b6756)
                text(c, key, 260f, y, 8f, dark, left)
                text(c, value, 401f, y, 8f, dark, right)
            }
            if (known) {
                detail(154f, "Categoria", arrayOf("Status", "Físico", "Especial").getOrElse(data[id * 4]) { "—" })
                detail(171f, "Potência", data[id * 4 + 1].takeIf { it > 1 }?.toString() ?: "—")
                detail(188f, "Precisão", data[id * 4 + 2].takeIf { it > 0 }?.let { "$it%" } ?: "—")
            }
            val base = basePP(id)
            detail(205f, "PP", "${m.pp[detailMove]} / ${base + base * m.ups[detailMove] / 5}")
        }
        rect(0f, 224f, WIDE, 240f, 0xfff7f6f4.toInt())
        ribbon(0f, 237f, WIDE, 3f, 0x1f786a65)
        fun nav(cx: Float, color: Int, glyph: String, action: Int) {
            hits.add(RectF(cx - 13.5f, 221f, cx + 13.5f, 240f) to action)
            paint.color = dark
            c.drawOval(RectF(cx - 10f, 225f, cx + 10f, 239f), paint)
            paint.color = color
            c.drawOval(RectF(cx - 9f, 226f, cx + 9f, 238f), paint)
            paint.color = -1
            paint.strokeWidth = 1.4f
            paint.strokeCap = Paint.Cap.ROUND
            when (glyph) {
                "✕" -> {
                    c.drawLine(cx - 3f, 229f, cx + 3f, 235f, paint)
                    c.drawLine(cx - 3f, 235f, cx + 3f, 229f, paint)
                }
                "↩" -> {
                    c.drawLine(cx - 4f, 235f, cx - 4f, 231f, paint)
                    c.drawLine(cx - 4f, 231f, cx + 4f, 231f, paint)
                    c.drawLine(cx + 1f, 228.5f, cx + 4f, 231f, paint)
                    c.drawLine(cx + 1f, 233.5f, cx + 4f, 231f, paint)
                }
                else -> {
                    val sign = if (glyph == "◀") -1f else 1f
                    c.drawLine(cx - 2f * sign, 229f, cx + 2f * sign, 232f, paint)
                    c.drawLine(cx - 2f * sign, 235f, cx + 2f * sign, 232f, paint)
                }
            }
        }
        nav(14f, 0xffad4437.toInt(), "◀", SUMMARY_PREV)
        nav(41f, 0xff575454.toInt(), "▶", SUMMARY_NEXT)
        nav(385f, 0xffb73634.toInt(), "✕", CLOSE_SUMMARY)
        nav(412f, 0xff37689f.toInt(), "↩", DETAIL_BACK)
    }

    private fun basePP(id: Int) = moveData.getOrNull(id * 4 + 3)?.takeIf { it > 0 } ?: move(id)?.pp ?: 0

    private fun typeBadge(c: Canvas, x: Float, cy: Float, type: Int) {
        val color = TYPE_COLORS.getOrElse(type - 1) { NEUTRAL }
        val r = RectF(x, cy - 5f, x + 34f, cy + 5f)
        paint.style = Paint.Style.FILL
        paint.shader = null
        paint.color = blend(color, 0xff000000.toInt(), .35f)
        c.drawRoundRect(r, 5f, 5f, paint)
        paint.color = color
        c.drawRoundRect(RectF(r.left + 1f, r.top + 1f, r.right - 1f, r.bottom - 1f), 4f, 4f, paint)
        outlined(c, TYPE_NAMES.getOrElse(type - 1) { "" }, r.centerX(), cy, 5.2f)
    }

    /** Golpe em pílula laranja, como no desenho: nome, tipo e PP. */
    private fun movePill(c: Canvas, r: RectF, id: Int, pp: Int, max: Int, slot: Int) {
        val info = if (id > 0) move(id) else null
        paint.shader = null
        paint.style = Paint.Style.FILL
        paint.color = 0xff685748.toInt()
        c.drawRoundRect(r, r.height() / 2, r.height() / 2, paint)
        paint.color = if (slot == detailMove) 0xffd64347.toInt() else 0xffe3932b.toInt()
        c.drawRoundRect(RectF(r.left + .7f, r.top + .7f, r.right - .7f, r.bottom - .7f), r.height() / 2, r.height() / 2, paint)
        val inner = RectF(r.left + 2f, r.top + 2f, r.right - 2f, r.bottom - 2f)
        paint.shader = LinearGradient(0f, inner.top, 0f, inner.bottom, -1, 0xffe9e4dc.toInt(), Shader.TileMode.CLAMP)
        c.drawRoundRect(inner, inner.height() / 2, inner.height() / 2, paint)
        paint.shader = null
        if (info == null) {
            text(c, "—", r.centerX(), r.centerY(), 8f, 0xff888888.toInt())
            return
        }
        text(c, info.name, r.left + 13f, r.top + 6.3f, 8.3f, 0xff222222.toInt(), Paint.Align.LEFT)
        typeBadge(c, r.left + 9f, r.top + 15.5f, info.type)
        text(c, "PP", r.left + 49f, r.top + 15.5f, 7f, 0xff333333.toInt(), Paint.Align.LEFT)
        text(c, "$pp / $max", r.right - 21f, r.top + 15.5f, 7.5f,
            if (pp == 0) 0xffd04030.toInt() else 0xff222222.toInt(), Paint.Align.RIGHT)
        for (i in 0..3) {
            val x = r.right - 18f + i % 2 * 4.5f
            val y = r.top + 11f + i / 2 * 4.5f
            paint.color = 0xff574b43.toInt()
            c.drawRect(x, y, x + 3.9f, y + 3.9f, paint)
            paint.color = if (slot == i) 0xffffaf38.toInt() else 0xffe3dbd1.toInt()
            c.drawRect(x + .6f, y + .6f, x + 3.3f, y + 3.3f, paint)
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
        text(c, when (scriptKind) {
            2 -> "Aplicando as opções…"; 4 -> "Usando o item…"; 6 -> "Abrindo a equipe…"
            7 -> "Buscando o Pokémon…"; 8, 9 -> "Organizando a equipe…"; else -> "Salvando o jogo…"
        }, 200f, 113f, 10f)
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


    private val iconCache = HashMap<Int, android.graphics.Bitmap>()

    /** Ícone do próprio jogo para a espécie (lido dos arquivos do cartucho pelo motor nativo). */
    private fun iconKey(m: Mon) = m.species or ((if (m.gender == 1) 1 else 0) shl 12) or ((m.form and 31) shl 16)

    private fun iconFor(m: Mon): android.graphics.Bitmap? {
        // Chave: espécie | fêmea << 12 | forma << 16 (o jogo tem ícones próprios de fêmea e de cada forma).
        val key = iconKey(m)
        iconCache[key]?.let { return it }
        val data = NativeLibrary.cashewXYIcon(key) ?: return null
        val w = data[0]
        val h = data[1]
        if (w <= 0 || h <= 0 || data.size < 2 + w * h) return null
        val bmp = android.graphics.Bitmap.createBitmap(data.copyOfRange(2, 2 + w * h), w, h, android.graphics.Bitmap.Config.ARGB_8888)
        iconCache[key] = bmp
        return bmp
    }

    /** Desenha em escala inteira (pixel nítido), centralizado e apoiado na base do espaço. */
    private fun drawFit(c: Canvas, bmp: android.graphics.Bitmap, box: RectF, maxUnits: Float = Float.MAX_VALUE) {
        val unit = 1f / scale // um pixel da tela em unidades do desenho
        // maxUnits: tamanho máximo de um pixel do ícone, em unidades do desenho (400x240), para não inflar.
        var k = min(min(box.width() / bmp.width, box.height() / bmp.height), maxUnits)
        val px = k / unit
        if (px >= 1f) k = kotlin.math.floor(px) * unit
        val w = bmp.width * k
        val h = bmp.height * k
        c.drawBitmap(bmp, null, RectF(box.centerX() - w / 2, box.bottom - h, box.centerX() + w / 2, box.bottom),
            pixelPaint)
    }


    /** O que um botão faz, pelo toque ou pelo A do controle. */
    private fun perform(code: Int) {
        if (code >= 200) {
            local(code)
        } else if (code >= 100) {
            menuCursor = code - 100
            menuActions.getOrNull(menuCursor)?.let {
                when (it) {
                    PAGE_PARTY -> openParty()
                    PAGE_BAG, PAGE_DEX, PAGE_CARD, PAGE_SAVE, PAGE_OPTIONS -> {
                        page = it - PAGE_BAG + 1; listTop = 0; row = -1; pocket = 0
                        if (it == PAGE_OPTIONS) currentOptions().copyInto(wanted)
                    }
                    else -> NativeLibrary.cashewXYAction(it, state[1])
                }
            }
        } else if (code >= 20) partyTap(code - 20)
        else if (code >= 0) NativeLibrary.cashewXYAction(code, state[1])
    }

    // ---------- controle: cruz, A e B nas telas próprias ----------

    private var focus = -1
    private var focusVisible = false
    private val swallowed = HashSet<Int>()

    /** As telas próprias estão na frente (e o jogo não deve receber estes botões)? */
    private fun ownsPad(): Boolean = if (summaryOpen()) true else when (state[0]) {
        2 -> true
        3, 4 -> true
        5 -> nativeParty()
        else -> false
    }

    /**
     * Chamado para cada botão do controle (na tela ou físico). Devolve true se a tela própria usou o botão,
     * e então ele não vai para o jogo. A soltura de um botão usado também é engolida.
     */
    fun onButton(button: Int, pressed: Boolean): Boolean {
        if (!pressed) return swallowed.remove(button)
        if (state[0] == 0 || !ownsPad()) return false
        // O Resumo vivo convive com a sequência do núcleo por trás: aí a cruz, o A e o B continuam valendo.
        val busy = state[2] and 4 != 0 && !summaryOpen()
        val used = busy || when (button) {
            NativeLibrary.ButtonType.DPAD_UP, NativeLibrary.ButtonType.STICK_LEFT_UP -> move(0f, -1f)
            NativeLibrary.ButtonType.DPAD_DOWN, NativeLibrary.ButtonType.STICK_LEFT_DOWN -> move(0f, 1f)
            NativeLibrary.ButtonType.DPAD_LEFT, NativeLibrary.ButtonType.STICK_LEFT_LEFT -> move(-1f, 0f)
            NativeLibrary.ButtonType.DPAD_RIGHT, NativeLibrary.ButtonType.STICK_LEFT_RIGHT -> move(1f, 0f)
            NativeLibrary.ButtonType.BUTTON_A -> activate()
            NativeLibrary.ButtonType.BUTTON_B -> back()
            else -> false
        }
        if (used) {
            swallowed.add(button)
            host.invalidate()
        }
        return used
    }

    private fun targets() = hits.filter { it.second >= 0 }

    /** Onde o cursor começa: no item do menu já escolhido, ou no primeiro botão da tela (LUTAR, 1º golpe...). */
    private fun defaultFocus(all: List<Pair<RectF, Int>>): Int =
        if (state[0] == 2 && page == 0 && all.any { it.second == 100 + menuCursor }) 100 + menuCursor
        else all.first().second

    /** No resumo, cima e baixo trocam de Pokémon; nas outras telas a cruz anda até o botão mais próximo. */
    private fun move(dirX: Float, dirY: Float): Boolean {
        if (summaryOpen()) {
            if (dirX == 0f) local(if (dirY > 0) SUMMARY_NEXT else SUMMARY_PREV)
            else {
                val slots = party.getOrNull(selected - 20)?.moves ?: return true
                val start = if (detailMove < 0 && dirX < 0) 0 else detailMove
                for (n in 1..4) {
                    val slot = (start + n * dirX.toInt() + 4) % 4
                    if (slots[slot] > 0) { detailMove = slot; break }
                }
            }
            return true
        }
        val all = targets()
        if (all.isEmpty()) return state[0] in 2..5
        focusVisible = true
        if (all.none { it.second == focus }) focus = defaultFocus(all) // começa no item lembrado e já anda
        val cur = all.first { it.second == focus }
        val cx = cur.first.centerX()
        val cy = cur.first.centerY()
        var best: Pair<RectF, Int>? = null
        var bestScore = Float.MAX_VALUE
        for (t in all) {
            if (t.second == focus) continue
            val vx = t.first.centerX() - cx
            val vy = t.first.centerY() - cy
            val along = vx * dirX + vy * dirY
            if (along <= 1f) continue
            val across = kotlin.math.abs(vx * dirY - vy * dirX)
            val score = along + across * 2.5f
            if (score < bestScore) { bestScore = score; best = t }
        }
        best?.let { focus = it.second }
        if (state[0] == 2 && page == 0 && focus in 100..106) menuCursor = focus - 100 // a seta acompanha a cruz
        return true
    }

    private fun activate(): Boolean {
        if (summaryOpen()) {
            if (detailMove < 0) return move(1f, 0f)
            detailMove = -1
            return true
        }
        val all = targets()
        val cur = all.firstOrNull { it.second == focus } ?: run {
            if (all.isEmpty()) return state[0] in 2..5
            focus = defaultFocus(all)
            focusVisible = true
            return true
        }
        perform(cur.second)
        return true
    }

    /** B: volta uma tela. No menu do X sem nada aberto, deixa o B ir para o jogo (que fecha o menu). */
    private fun back(): Boolean = when {
        summaryOpen() -> { local(DETAIL_BACK); true }
        state[0] == 2 && page == 0 -> false
        state[0] == 2 -> { local(CLOSE_PAGE); true }
        state[0] == 5 -> { NativeLibrary.cashewXYAction(13, state[1]); true }
        state[0] == 4 -> { NativeLibrary.cashewXYAction(13, state[1]); true }
        state[0] == 3 && page != 0 -> { local(CLOSE_PAGE); true }
        else -> true
    }

    /** Cantos vermelhos no botão escolhido pela cruz. */
    private fun drawFocus(c: Canvas) {
        if (summaryOpen()) return
        if (!focusVisible) return
        val t = targets().firstOrNull { it.second == focus } ?: return
        if (t.first.width() > 300f || t.second in 100..106) return // no menu, a seta vermelha já mostra o item
        brackets(c, t.first)
    }


    private fun openParty() {
        partyMode = 0
        firstPick = -1
        // Abre na hora: os ícones vêm dos arquivos do jogo (lidos uma vez, numa thread própria).
        NativeLibrary.cashewXYAction(2, state[1])
    }

    private fun partyTap(slot: Int) {
        if (party.getOrNull(slot) == null) return
        if (partyMode != 0) {
            if (firstPick < 0) { firstPick = slot; return }
            if (firstPick == slot) { firstPick = -1; return }
            val a = firstPick
            val kind = if (partyMode == 1) 8 else 9
            if (NativeLibrary.cashewXYScript(kind, intArrayOf(a, slot))) {
                scriptKind = kind
                afterScript = {
                    restore = -1 to 0
                    NativeLibrary.cashewXYAction(2, state[1])
                }
            }
            partyMode = 0
            firstPick = -1
            return
        }
        selected = 20 + slot
        focus = selected
        detailMove = -1
        page = 4
    }

    private class SpeciesInfo(val types: IntArray, val growth: Int, var region: Int = 0, var number: Int = 0)
    private fun speciesInfo(id: Int) = tables(host.context).speciesInfo.getOrNull(id) ?: SpeciesInfo(IntArray(2), 0)
    private fun expFor(growth: Int, level: Int): Int =
        tables(host.context).experience.getOrNull(growth)?.getOrNull(level - 1) ?: 0
    private fun abilityInfo(id: Int) = tables(host.context).abilityText.getOrNull(id) ?: ""
    private fun locationName(id: Int) = tables(host.context).locations[id] ?: "—"


    /** Texto quebrado em linhas dentro de uma largura. */
    private fun wrap(c: Canvas, value: String, x: Float, y: Float, width: Float, size: Float, maxLines: Int, tint: Int = 0xff1c2433.toInt()) {
        paint.textSize = size
        paint.typeface = Typeface.DEFAULT_BOLD
        var line = ""
        var n = 0
        for (word in value.split(' ')) {
            val trial = if (line.isEmpty()) word else "$line $word"
            if ((font?.measure(trial, size) ?: paint.measureText(trial)) > width && line.isNotEmpty()) {
                text(c, line, x, y + n * (size + 3f), size, tint, Paint.Align.LEFT)
                if (++n >= maxLines) return
                line = word
            } else line = trial
        }
        if (line.isNotEmpty()) text(c, line, x, y + n * (size + 3f), size, tint, Paint.Align.LEFT)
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


    /** Os botões da batalha ficam rentes à borda direita da imagem do jogo, como no FullDex. */
    private fun edgeShift(): Float = 0f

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
                focusVisible = false
                perform(hit.second)
            }
            host.invalidate()
            return true
        }
        if (finger != -1 || (e.actionMasked != MotionEvent.ACTION_DOWN && e.actionMasked != MotionEvent.ACTION_POINTER_DOWN)) return false
        val x = (e.getX(index) - dx) / scale
        val y = (e.getY(index) - dy) / scale
        // Prefere o botão por cima do painel; a Equipe nativa cobre a tela toda e não deixa toque vazar para o jogo.
        // Um toque num botão do controle (cruz, A, B...) só fica com a tela própria se cair num botão dela.
        val action = hits.lastOrNull { it.first.contains(x, y) && it.second >= 0 }
        if (action == null && !(summaryOpen() && x in 0f..WIDE && y in 0f..240f) && overControl(e.getX(index).toInt(), e.getY(index).toInt())) return false
        val hit = action
            ?: hits.firstOrNull { it.first.contains(x, y) }
            ?: if (nativeParty() || summaryOpen() || (state[0] == 2 && (page != 0 || state[2] and 4 != 0)) || (state[0] == 3 && page in 7..10))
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
        val items: List<Pair<String, String>?>, val abilities: List<String?>,
        val speciesInfo: List<SpeciesInfo?>, val experience: List<IntArray?>, val abilityText: List<String?>,
        val locations: Map<Int, String>
    )

    companion object {
        private val worker = java.util.concurrent.Executors.newSingleThreadExecutor()
        /** A tela única que está aberta; o NativeLibrary pergunta a ela antes de mandar um botão ao jogo. */
        @Volatile var active: XYOverlay? = null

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
        private const val PAGE_PARTY = -5
        private const val PARTY_MOVE = 217
        private const val PARTY_ITEMS = 218
        private const val SUMMARY_PREV = 219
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
        private const val WIDE = 240f * 16f / 9f
        private const val DETAIL_BASE = 300
        private const val MEMBER_BASE = 310
        private const val DETAIL_BACK = 320
        private const val PARTY_BACK = 321
        private val TRAITS = arrayOf(
            "Adora comer", "Cochila muito", "Dorme bastante", "Espalha coisas", "Gosta de relaxar",
            "Orgulhoso da força", "Gosta de lutar", "Temperamental", "Gosta de competir", "Genioso",
            "Corpo resistente", "Resiste a golpes", "Persistente", "Boa resistência", "Perseverante",
            "Gosta de correr", "Ouve bem", "Impetuoso", "Um pouco brincalhão", "Foge rápido",
            "Muito curioso", "Travesso", "Muito astuto", "Distraído", "Muito exigente",
            "Determinado", "Um pouco vaidoso", "Muito teimoso", "Odeia perder", "Um pouco obstinado"
        )
        private const val ROW_BASE = 220
        private const val SUMMARY_NEXT = 290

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
            val speciesInfo = ArrayList<SpeciesInfo?>()
            read("xy/species.txt") { f, id ->
                while (species.size <= id) species.add(null)
                while (speciesInfo.size <= id) speciesInfo.add(null)
                species[id] = f.getOrNull(1)
                speciesInfo[id] = SpeciesInfo(intArrayOf(f.getOrNull(2)?.toIntOrNull() ?: 0, f.getOrNull(3)?.toIntOrNull() ?: 0),
                    f.getOrNull(4)?.toIntOrNull() ?: 0)
            }
            read("xy/kalos.txt") { f, id ->
                speciesInfo.getOrNull(id)?.let {
                    it.region = f.getOrNull(1)?.toIntOrNull() ?: 0
                    it.number = f.getOrNull(2)?.toIntOrNull() ?: 0
                }
            }
            val experience = ArrayList<IntArray?>()
            read("xy/experience.txt") { f, id ->
                while (experience.size <= id) experience.add(null)
                experience[id] = f.getOrElse(1) { "" }.split(',').mapNotNull { it.toIntOrNull() }.toIntArray()
            }
            val locations = HashMap<Int, String>()
            read("xy/locations.txt") { f, id -> f.getOrNull(1)?.let { locations[id] = it } }
            val items = ArrayList<Pair<String, String>?>()
            read("xy/items.txt") { f, id ->
                while (items.size <= id) items.add(null)
                items[id] = f.getOrElse(1) { "" } to f.getOrElse(2) { "" }
            }
            val abilities = ArrayList<String?>()
            val abilityText = ArrayList<String?>()
            read("xy/abilities.txt") { f, id ->
                while (abilities.size <= id) abilities.add(null)
                while (abilityText.size <= id) abilityText.add(null)
                abilities[id] = f.getOrNull(1)
                abilityText[id] = f.getOrNull(2)
            }
            return Tables(moves, species, items, abilities, speciesInfo, experience, abilityText, locations).also { cached = it }
        }

        private fun blend(a: Int, b: Int, t: Float): Int {
            fun ch(s: Int) = ((((a shr s) and 255) * (1 - t)) + (((b shr s) and 255) * t)).toInt() and 255
            return (0xff shl 24) or (ch(16) shl 16) or (ch(8) shl 8) or ch(0)
        }
    }
}
