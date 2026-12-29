// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.utils

import android.content.Context
import android.content.Intent
import android.widget.Toast
import androidx.documentfile.provider.DocumentFile
import org.citra.citra_emu.R

/**
 * Cashew 3DS: compartilhar o log de qualquer lugar (tela inicial, Ajustes, menu do jogo).
 * Fora de um jogo, o log da última sessão é o .old (o atual acabou de começar); dentro dele, o atual.
 */
object LogShare {
    /** [current]: o log desta sessão (de dentro do jogo); senão, o da última sessão jogada */
    fun share(context: Context, current: Boolean = false) {
        val logDirectory = DocumentFile.fromTreeUri(
            context,
            PermissionsHandler.citraDirectory
        )?.findFile("log")
        val currentLog = logDirectory?.findFile("azahar_log.txt")
        val oldLog = logDirectory?.findFile("azahar_log.old.txt")

        val log = if (!current && !Log.gameLaunched && oldLog?.exists() == true) oldLog else currentLog
        if (log?.exists() != true) {
            Toast.makeText(context, context.getText(R.string.share_log_not_found), Toast.LENGTH_SHORT)
                .show()
            return
        }
        val intent = Intent().apply {
            action = Intent.ACTION_SEND
            type = "text/plain"
            putExtra(Intent.EXTRA_STREAM, log.uri)
            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
        val chooser = Intent.createChooser(intent, context.getText(R.string.share_log))
        if (context !is android.app.Activity) chooser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        context.startActivity(chooser)
    }
}
