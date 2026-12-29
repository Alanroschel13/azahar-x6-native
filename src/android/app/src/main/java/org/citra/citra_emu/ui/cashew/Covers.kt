// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.graphics.Bitmap
import android.util.LruCache
import java.nio.IntBuffer
import org.citra.citra_emu.model.Game

/** As capas (ícones de 48x48 do SMDH) já em bitmap, ampliadas uma vez para não serrilhar em tamanho grande */
object Covers {
    private const val ICON = 48
    private const val LARGE = 192
    private val cache = object : LruCache<String, Bitmap>(24 * 1024) {
        override fun sizeOf(key: String, value: Bitmap): Int = value.byteCount / 1024
    }

    fun of(game: Game): Bitmap? {
        val icon = game.icon ?: return null
        val key = "${game.path}#${icon.contentHashCode()}"
        cache.get(key)?.let { return it }
        return try {
            val raw = Bitmap.createBitmap(ICON, ICON, Bitmap.Config.RGB_565)
            raw.copyPixelsFromBuffer(IntBuffer.wrap(icon))
            Bitmap.createScaledBitmap(raw, LARGE, LARGE, true).also { cache.put(key, it) }
        } catch (_: RuntimeException) {
            null
        }
    }
}
