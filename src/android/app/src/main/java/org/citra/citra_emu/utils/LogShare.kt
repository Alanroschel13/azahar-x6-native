// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.utils

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.widget.Toast
import androidx.documentfile.provider.DocumentFile
import org.citra.citra_emu.R
import java.io.BufferedReader
import java.io.InputStreamReader

/**
 * Cashew 3DS: compartilhar o log de qualquer lugar (tela inicial, Ajustes, menu do jogo).
 * Fora de um jogo, o log da última sessão é o .old (o atual acabou de começar); dentro dele, o atual.
 *
 * O log inteiro pode ter centenas de MB (uma mensagem repetida sem parar). O que vai é um resumo pequeno,
 * gravado ao lado dele (log/cashew_log_resumido.txt): o começo, as linhas do Cashew, os erros e avisos
 * (cada mensagem uma vez), as mensagens mais repetidas com a contagem e o fim do log.
 */
object LogShare {
    private const val HEAD_LINES = 120
    private const val TAIL_LINES = 300
    private const val MAX_KEPT = 1500
    private const val MAX_LINE = 400
    private const val MAX_DISTINCT = 20000
    private const val SUMMARY = "cashew_log_resumido.txt"

    /** [current]: o log desta sessão (de dentro do jogo); senão, o da última sessão jogada */
    fun share(context: Context, current: Boolean = false) {
        val logDirectory = DocumentFile.fromTreeUri(
            context,
            PermissionsHandler.citraDirectory
        )?.findFile("log")
        val currentLog = logDirectory?.findFile("azahar_log.txt")
        val oldLog = logDirectory?.findFile("azahar_log.old.txt")

        val log = if (!current && !Log.gameLaunched && oldLog?.exists() == true) oldLog else currentLog
        if (logDirectory == null || log?.exists() != true) {
            Toast.makeText(context, context.getText(R.string.share_log_not_found), Toast.LENGTH_SHORT)
                .show()
            return
        }
        val app = context.applicationContext
        val main = Handler(Looper.getMainLooper())
        Thread {
            val summary = try {
                summarize(app, log, logDirectory)
            } catch (e: Exception) {
                null
            }
            main.post {
                val intent = Intent().apply {
                    action = Intent.ACTION_SEND
                    type = "text/plain"
                    putExtra(Intent.EXTRA_STREAM, summary ?: log.uri)
                    addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                }
                val chooser = Intent.createChooser(intent, context.getText(R.string.share_log))
                if (context !is android.app.Activity) chooser.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                try {
                    context.startActivity(chooser)
                } catch (e: Exception) {
                    Toast.makeText(app, app.getText(R.string.share_log_not_found), Toast.LENGTH_SHORT).show()
                }
            }
        }.start()
    }

    /** Lê o log em fluxo (sem carregar tudo na memória) e grava o resumo; devolve o endereço dele */
    private fun summarize(context: Context, log: DocumentFile, dir: DocumentFile): Uri? {
        val head = ArrayList<String>()
        val kept = ArrayList<String>()
        val tail = ArrayDeque<String>()
        val repeats = HashMap<String, Int>()
        var total = 0L
        val input = context.contentResolver.openInputStream(log.uri) ?: return null
        BufferedReader(InputStreamReader(input), 1 shl 16).use { reader ->
            while (true) {
                val raw = reader.readLine() ?: break
                total++
                val line = if (raw.length > MAX_LINE) raw.substring(0, MAX_LINE) + "…" else raw
                if (head.size < HEAD_LINES) {
                    head.add(line)
                    continue
                }
                tail.addLast(line)
                if (tail.size > TAIL_LINES) tail.removeFirst()
                // A mensagem sem o tempo "[  12.345678]": as repetidas contam uma vez só
                val message = line.substringAfter("] ", line)
                val count = repeats[message]
                if (count != null) {
                    repeats[message] = count + 1
                    continue
                }
                if (repeats.size < MAX_DISTINCT) repeats[message] = 1
                val important = line.contains("[cashew]") || line.contains("<Critical>") ||
                    line.contains("<Error>") || line.contains("<Warning>") ||
                    line.contains("fatal", ignoreCase = true)
                if (important && kept.size < MAX_KEPT) kept.add(line)
            }
        }

        val out = StringBuilder()
        out.append("Cashew 3DS: log resumido (").append(total).append(" linhas no original)\n\n")
        out.append("== Começo ==\n")
        head.forEach { out.append(it).append('\n') }
        out.append("\n== Linhas do Cashew, erros e avisos (cada mensagem uma vez) ==\n")
        kept.forEach { out.append(it).append('\n') }
        out.append("\n== Mensagens mais repetidas ==\n")
        repeats.entries.filter { it.value > 1 }.sortedByDescending { it.value }.take(25).forEach {
            out.append(it.value).append("x  ").append(it.key).append('\n')
        }
        out.append("\n== Fim do log ==\n")
        tail.forEach { out.append(it).append('\n') }

        val file = dir.findFile(SUMMARY) ?: dir.createFile("text/plain", SUMMARY) ?: return null
        val output = context.contentResolver.openOutputStream(file.uri, "wt") ?: return null
        output.use { it.write(out.toString().toByteArray()) }
        return file.uri
    }
}
