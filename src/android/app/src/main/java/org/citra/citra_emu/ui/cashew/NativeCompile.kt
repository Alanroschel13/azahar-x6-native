// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.app.Dialog
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.TextView
import androidx.fragment.app.Fragment
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.model.Game
import java.text.DateFormat
import java.util.Date
import java.util.Locale

/**
 * Cashew 3DS, recompilador etapa 4: compilar o jogo para ARM64 (como o "Preparar" do Cashew Native).
 * O código do jogo sai da própria ROM do jogador, é traduzido no celular e fica em cashew/recomp; nada sai do aparelho.
 */
object NativeCompile {
    data class Info(
        val translated: Long,
        val total: Long,
        val entries: Int,
        val learned: Int,
        val bytes: Long,
        val created: Long,
        val current: Boolean
    ) {
        val percent: Double get() = if (total > 0) 100.0 * translated / total else 0.0
    }

    fun info(game: Game): Info? {
        if (game.titleId == 0L) return null
        val s = NativeLibrary.cashewCompileInfo(game.titleId)
        if (s.isEmpty()) return null
        val p = s.split('\t')
        if (p.size < 7) return null
        return Info(p[0].toLong(), p[1].toLong(), p[2].toInt(), p[3].toInt(), p[4].toLong(), p[5].toLong(), p[6] == "1")
    }

    fun mb(bytes: Long): String = String.format(Locale.getDefault(), "%.1f MB", bytes / 1048576.0)

    /** Linha de estado da página do jogo */
    fun status(ui: Ui, info: Info?): String = when {
        info == null -> ui.str(R.string.cashew_native_none)
        !info.current -> ui.str(R.string.cashew_native_old)
        else -> ui.str(
            R.string.cashew_native_done,
            String.format(Locale.getDefault(), "%.1f", info.percent),
            mb(info.bytes),
            DateFormat.getDateInstance(DateFormat.SHORT).format(Date(info.created * 1000))
        )
    }

    /** Abre a tela de compilação. `done` roda quando ela fecha. */
    fun compile(fragment: Fragment, game: Game, done: () -> Unit) {
        val ctx = fragment.requireContext()
        val ui = Ui(ctx)
        val dialog = Dialog(ctx, android.R.style.Theme_DeviceDefault_NoActionBar_Fullscreen)
        dialog.setCancelable(false)

        val root = FrameLayout(ctx)
        root.setBackgroundColor(ui.bg)
        val col = ui.column()
        col.gravity = Gravity.CENTER_HORIZONTAL
        col.setPadding(ui.dp(28), 0, ui.dp(28), 0)
        val frame = CashewFrameView(ctx)
        frame.art = Covers.of(game)
        frame.progress = 0f
        col.addView(frame, LinearLayout.LayoutParams(ui.dp(200), ui.dp(200)))
        val title = ui.title(ui.str(R.string.cashew_native_compiling))
        title.gravity = Gravity.CENTER
        ui.add(col, title, 24)
        val name = ui.ellipsized(ui.text(game.title, 15, ui.text2, 600), 2)
        name.gravity = Gravity.CENTER
        ui.add(col, name, 6)
        val percent = ui.text("0 %", 34, ui.accent, 800)
        percent.gravity = Gravity.CENTER
        ui.add(col, percent, 18)
        val step = ui.small(ui.str(R.string.cashew_native_step_reading))
        step.gravity = Gravity.CENTER
        ui.add(col, step, 6)
        val result = ui.small("")
        result.gravity = Gravity.CENTER
        result.visibility = View.GONE
        ui.add(col, result, 18)
        val close = ui.button(ui.str(R.string.cashew_native_close), Ui.Kind.PRIMARY) { dialog.dismiss() }
        close.visibility = View.GONE
        ui.add(col, close, 22)
        root.addView(col, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER))
        dialog.setContentView(root)
        dialog.setOnDismissListener { done() }
        dialog.show()

        // A janela segue a tela do jogo: se ela for destruída (rotação, voltar), a janela fecha junto.
        // A compilação no nativo termina sozinha e grava a imagem; um novo toque espera por ela.
        val owner = fragment.viewLifecycleOwner
        owner.lifecycle.addObserver(object : LifecycleEventObserver {
            override fun onStateChanged(source: LifecycleOwner, event: Lifecycle.Event) {
                if (event == Lifecycle.Event.ON_DESTROY) {
                    source.lifecycle.removeObserver(this)
                    dialog.setOnDismissListener(null)
                    dialog.dismiss()
                }
            }
        })

        val scope = owner.lifecycleScope
        val poll = scope.launch {
            while (isActive) {
                val f = NativeLibrary.cashewCompileProgress()
                frame.progress = f
                percent.text = String.format(Locale.getDefault(), "%d %%", (f * 100).toInt())
                val s = NativeLibrary.cashewCompileStep()
                if (s.isNotEmpty()) step.text = stepText(ui, s)
                delay(120)
            }
        }
        scope.launch {
            val out = withContext(Dispatchers.IO) { NativeLibrary.cashewCompile(game.path) }
            poll.cancel()
            val p = out.split('\t')
            if (p.firstOrNull() == "ok" && p.size >= 8) {
                frame.progress = 1f
                percent.text = "100 %"
                title.text = ui.str(R.string.cashew_native_ready)
                val pct = if (p[2].toLong() > 0) 100.0 * p[1].toLong() / p[2].toLong() else 0.0
                step.text = ui.str(
                    R.string.cashew_native_result,
                    String.format(Locale.getDefault(), "%.1f", pct),
                    p[3],
                    mb(p[5].toLong()),
                    String.format(Locale.getDefault(), "%.1f", p[6].toDouble() / 1000.0)
                )
                result.text = ui.str(R.string.cashew_native_result_jit, p[7])
                result.visibility = View.VISIBLE
            } else {
                title.text = ui.str(R.string.cashew_native_failed)
                step.text = p.getOrNull(1) ?: out
                percent.visibility = View.GONE
            }
            close.visibility = View.VISIBLE
            dialog.setCancelable(true)
        }
    }

    private fun stepText(ui: Ui, step: String): String = when (step) {
        "lendo o jogo" -> ui.str(R.string.cashew_native_step_reading)
        "analisando o código do jogo" -> ui.str(R.string.cashew_native_step_analyzing)
        "traduzindo para ARM64" -> ui.str(R.string.cashew_native_step_translating)
        "gravando" -> ui.str(R.string.cashew_native_step_saving)
        else -> step
    }

    /** O cartão da página do jogo: estado, Compilar e Apagar */
    fun card(fragment: Fragment, ui: Ui, game: Game): View {
        val card = ui.card(16)
        val head = ui.row()
        head.gravity = Gravity.CENTER_VERTICAL
        head.addView(ui.tileIcon(ui.icon(R.drawable.pi_gauge), 40, 12, 22))
        val names = ui.column()
        names.setPadding(ui.dp(14), 0, 0, 0)
        names.addView(ui.text(ui.str(R.string.cashew_native_title), 16, ui.text, 700))
        val status = ui.small("")
        names.addView(status, ui.fill(3))
        head.addView(names, ui.weight())
        card.addView(head)
        val buttons = ui.row()
        lateinit var compileButton: TextView
        lateinit var deleteButton: TextView
        fun refresh() {
            fragment.viewLifecycleOwner.lifecycleScope.launch {
                val info = withContext(Dispatchers.IO) { info(game) }
                status.text = status(ui, info)
                compileButton.text = ui.str(if (info == null) R.string.cashew_native_compile else R.string.cashew_native_recompile)
                deleteButton.visibility = if (info == null) View.GONE else View.VISIBLE
            }
        }
        compileButton = ui.button(ui.str(R.string.cashew_native_compile), Ui.Kind.TONAL, R.drawable.pi_gauge) {
            compile(fragment, game) { refresh() }
        }
        deleteButton = ui.button(ui.str(R.string.cashew_native_delete), Ui.Kind.QUIET, R.drawable.pi_trash) {
            fragment.viewLifecycleOwner.lifecycleScope.launch {
                withContext(Dispatchers.IO) { NativeLibrary.cashewCompileDelete(game.titleId) }
                refresh()
            }
        }
        buttons.addView(compileButton, ui.weight())
        buttons.addView(deleteButton, ui.wrap(10))
        ui.add(card, buttons, 14)
        val note = ui.small(ui.str(R.string.cashew_native_note))
        ui.add(card, note, 10)
        refresh()
        return card
    }
}
