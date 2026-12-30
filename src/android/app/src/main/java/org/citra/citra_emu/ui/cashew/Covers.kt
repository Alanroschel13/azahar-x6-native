// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.util.LruCache
import java.io.File
import java.nio.IntBuffer
import org.citra.citra_emu.model.Game

/**
 * As capas (ícones de 48x48 do SMDH) e as cenas dos jogos.
 *
 * O ícone é pixel art: ampliado com filtro ele borrava. Agora passa três vezes pelo Scale2x (EPX), que dobra os
 * pixels mantendo as bordas e suavizando as diagonais sem borrão (48 -> 384), e só então a tela reduz.
 */
object Covers {
    private const val ICON = 48
    private val cache = object : LruCache<String, Bitmap>(32 * 1024) {
        override fun sizeOf(key: String, value: Bitmap): Int = value.byteCount / 1024
    }

    fun of(game: Game): Bitmap? {
        val icon = game.icon ?: return null
        val key = "${game.path}#${icon.contentHashCode()}"
        cache.get(key)?.let { return it }
        return try {
            val raw = Bitmap.createBitmap(ICON, ICON, Bitmap.Config.RGB_565)
            raw.copyPixelsFromBuffer(IntBuffer.wrap(icon))
            var px = IntArray(ICON * ICON)
            raw.getPixels(px, 0, ICON, 0, 0, ICON, ICON)
            var size = ICON
            repeat(3) {
                px = scale2x(px, size)
                size *= 2
            }
            Bitmap.createBitmap(px, size, size, Bitmap.Config.ARGB_8888).also { cache.put(key, it) }
        } catch (_: RuntimeException) {
            null
        }
    }

    /** Scale2x / EPX: cada pixel vira 2x2, copiando o vizinho onde há uma borda diagonal */
    private fun scale2x(src: IntArray, n: Int): IntArray {
        val m = n * 2
        val out = IntArray(m * m)
        for (y in 0 until n) {
            for (x in 0 until n) {
                val p = src[y * n + x]
                val a = if (y > 0) src[(y - 1) * n + x] else p
                val b = if (x < n - 1) src[y * n + x + 1] else p
                val c = if (x > 0) src[y * n + x - 1] else p
                val d = if (y < n - 1) src[(y + 1) * n + x] else p
                var e0 = p
                var e1 = p
                var e2 = p
                var e3 = p
                if (c == a && c != d && a != b) e0 = a
                if (a == b && a != c && b != d) e1 = b
                if (d == c && d != b && c != a) e2 = c
                if (b == d && b != a && d != c) e3 = d
                val o = (y * 2) * m + x * 2
                out[o] = e0
                out[o + 1] = e1
                out[o + m] = e2
                out[o + m + 1] = e3
            }
        }
        return out
    }

    /**
     * A cena do jogo: a última captura da tela de cima feita durante o jogo (cashew_scenes/<title id>.png na pasta
     * privada do app). Nula se o jogo ainda não foi jogado neste aparelho.
     */
    fun scene(context: Context, game: Game): Bitmap? {
        if (game.titleId == 0L) return null
        val file = File(context.filesDir, "cashew_scenes/%016X.png".format(game.titleId))
        if (!file.isFile) return null
        val key = "scene#${file.path}#${file.lastModified()}"
        cache.get(key)?.let { return it }
        return try {
            BitmapFactory.decodeFile(file.path)?.also { cache.put(key, it) }
        } catch (_: RuntimeException) {
            null
        } catch (_: OutOfMemoryError) {
            null
        }
    }
}
