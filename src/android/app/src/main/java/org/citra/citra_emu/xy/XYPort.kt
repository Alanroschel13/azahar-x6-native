// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.xy

/**
 * Port de Pokémon X/Y: a ponte com a biblioteca nativa `cashew_xy_port`, que não liga nada do emulador
 * (nem a CPU do 3DS, nem o núcleo, nem a GPU). Carregada só aqui, sem a libcitra-android.
 */
object XYPort {
    val loaded: Boolean = try {
        System.loadLibrary("cashew_xy_port")
        true
    } catch (_: Throwable) {
        false
    }

    /** "ok\t<arquivos>\t<bytes>\n<índice>\t<variantes>\t<tamanho>..." ou "erro\t<motivo>" */
    @JvmStatic
    external fun inspect(data: ByteArray): String
}
