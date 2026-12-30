// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.xy

import android.net.Uri
import android.os.Bundle
import android.provider.OpenableColumns
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import androidx.activity.result.contract.ActivityResultContracts
import androidx.appcompat.app.AppCompatActivity
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.R
import org.citra.citra_emu.ui.cashew.Ui
import java.util.Locale

/**
 * Port de Pokémon X/Y, primeiro marco: abre um arquivo GARC (pacote de dados do jogo) extraído pelo próprio
 * usuário, só com a biblioteca do port, e lista o que tem dentro. Arquivo truncado ou corrompido é recusado.
 * Nada é copiado nem enviado: o arquivo é lido do seletor do Android e descartado depois.
 */
class XYPortActivity : AppCompatActivity() {
    private lateinit var ui: Ui
    private lateinit var status: TextView
    private lateinit var list: LinearLayout

    private val pick = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) open(uri)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        ui = Ui(this)
        val col = ui.column()
        val pad = ui.dp(20)
        col.setPadding(pad, pad, pad, pad)
        col.addView(ui.title(getString(R.string.cashew_xy_port_title)))
        ui.add(col, ui.small(getString(R.string.cashew_xy_port_text)), 8)
        ui.add(col, ui.button(getString(R.string.cashew_xy_port_pick), Ui.Kind.PRIMARY) {
            pick.launch(arrayOf("*/*"))
        }, 16)
        status = ui.small(
            if (XYPort.loaded) getString(R.string.cashew_xy_port_ready) else getString(R.string.cashew_xy_port_nolib)
        )
        ui.add(col, status, 16)
        list = ui.column()
        ui.add(col, list, 10)
        val scroll = ScrollView(this)
        scroll.setBackgroundColor(ui.bg)
        scroll.addView(col, ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        setContentView(scroll)
    }

    private fun open(uri: Uri) {
        if (!XYPort.loaded) return
        status.text = getString(R.string.cashew_xy_port_reading)
        list.removeAllViews()
        lifecycleScope.launch {
            val name = withContext(Dispatchers.IO) { runCatching { displayName(uri) }.getOrDefault("") }
            val result = withContext(Dispatchers.IO) {
                try {
                    val size = contentResolver.openAssetFileDescriptor(uri, "r")?.use { it.length } ?: -1L
                    val limit = minOf(MAX_BYTES, Runtime.getRuntime().maxMemory() / 3)
                    if (size < 0 || size > limit) {
                        "erro\t" + getString(R.string.cashew_xy_port_too_big)
                    } else {
                        val bytes = contentResolver.openInputStream(uri)?.use { it.readBytes() }
                        if (bytes == null) "erro\t" + getString(R.string.cashew_xy_port_unreadable)
                        else XYPort.inspect(bytes)
                    }
                } catch (e: Exception) {
                    "erro\t" + getString(R.string.cashew_xy_port_unreadable)
                } catch (e: OutOfMemoryError) {
                    "erro\t" + getString(R.string.cashew_xy_port_too_big)
                }
            }
            show(name, result)
        }
    }

    private fun show(name: String, result: String) {
        val lines = result.trimEnd().split('\n')
        val head = lines.first().split('\t')
        if (head.firstOrNull() != "ok" || head.size < 3) {
            status.text = getString(R.string.cashew_xy_port_bad, name, head.getOrNull(1) ?: result)
            return
        }
        val files = head[1].toIntOrNull() ?: 0
        val bytes = head[2].toLongOrNull() ?: 0L
        status.text = getString(R.string.cashew_xy_port_ok, name, files, mb(bytes))
        for (line in lines.drop(1)) {
            val p = line.split('\t')
            if (p.size < 3) continue
            val text = getString(R.string.cashew_xy_port_entry, p[0].toIntOrNull() ?: 0, p[1].toIntOrNull() ?: 0, kb(p[2].toLongOrNull() ?: 0L))
            ui.add(list, ui.small(text), 4)
        }
        if (files > lines.size - 1) {
            ui.add(list, ui.small(getString(R.string.cashew_xy_port_more, files - (lines.size - 1))), 6)
        }
    }

    private fun displayName(uri: Uri): String =
        contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use {
            if (it.moveToFirst()) it.getString(0) else null
        } ?: uri.lastPathSegment ?: "?"

    private fun mb(b: Long) = String.format(Locale.getDefault(), "%.1f MB", b / 1048576.0)
    private fun kb(b: Long) = String.format(Locale.getDefault(), "%.1f KB", b / 1024.0)

    companion object {
        private const val MAX_BYTES = 512L * 1024 * 1024
    }
}
