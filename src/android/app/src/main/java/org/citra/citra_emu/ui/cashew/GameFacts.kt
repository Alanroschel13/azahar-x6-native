// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.content.Context
import org.citra.citra_emu.R
import org.citra.citra_emu.features.settings.model.AbstractSetting
import org.citra.citra_emu.features.settings.model.BooleanSetting
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.IntSetting
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.utils.Log

/** Com o que um jogo começa: os valores que valem para ele e quais foram escolhidos só para ele */
class GameFacts(val lines: List<Line>, val own: Int) {
    class Line(val name: String, val value: String, val own: Boolean)

    companion object {
        /** Lê o arquivo de ajustes do jogo: chame fora da thread principal */
        fun read(context: Context, game: Game): GameFacts {
            val settings = CitraSettings()
            settings.mergeSettings(CitraSettings.activeSettings)
            settings.clearAllOverrides()
            if (game.titleId != 0L) {
                try {
                    SettingsFile.loadCustomSettings(settings, GameActions.gameId(game))
                } catch (e: RuntimeException) {
                    Log.warning("[GameFacts] No per-game settings: ${e.message}")
                }
            }
            return of(context, settings)
        }

        fun of(context: Context, s: CitraSettings): GameFacts {
            fun line(name: Int, setting: AbstractSetting<*>, value: String) =
                Line(context.getString(name), value, s.hasOverride(setting))

            fun choice(setting: IntSetting, names: Int, values: Int): String {
                val i = context.resources.getIntArray(values).indexOf(s.get(setting))
                return context.resources.getStringArray(names).getOrElse(i) { "–" }
            }

            fun onOff(on: Boolean) =
                context.getString(if (on) R.string.cashew_on else R.string.cashew_off)

            val resolution = s.get(IntSetting.RESOLUTION_FACTOR)
            val limited = s.get(BooleanSetting.USE_FRAME_LIMIT)
            return GameFacts(
                listOf(
                    line(
                        R.string.cashew_fact_video,
                        IntSetting.GRAPHICS_API,
                        choice(IntSetting.GRAPHICS_API, R.array.graphicsApiNames, R.array.graphicsApiValues)
                    ),
                    line(
                        R.string.cashew_fact_resolution,
                        IntSetting.RESOLUTION_FACTOR,
                        if (resolution == 0) context.getString(R.string.cashew_auto) else "${resolution}x"
                    ),
                    line(
                        R.string.cashew_fact_filter,
                        IntSetting.TEXTURE_FILTER,
                        choice(IntSetting.TEXTURE_FILTER, R.array.textureFilterNames, R.array.textureFilterValues)
                    ),
                    line(
                        R.string.cashew_fact_shaders,
                        BooleanSetting.ASYNC_SHADERS,
                        onOff(s.get(BooleanSetting.ASYNC_SHADERS))
                    ),
                    line(
                        R.string.cashew_fact_layout,
                        IntSetting.SCREEN_LAYOUT,
                        choice(IntSetting.SCREEN_LAYOUT, R.array.landscapeLayouts, R.array.landscapeLayoutValues)
                    ),
                    line(
                        R.string.cashew_fact_speed,
                        IntSetting.FRAME_LIMIT,
                        if (limited) "${s.get(IntSetting.FRAME_LIMIT)}%" else context.getString(R.string.cashew_unlimited)
                    )
                ),
                s.getAllOverrides().size
            )
        }

        /** Os fatos em três colunas, valor manga quando foi escolha para este jogo */
        fun table(ui: Ui, facts: GameFacts): android.view.View {
            val col = ui.column()
            facts.lines.chunked(3).forEachIndexed { i, lines ->
                val row = ui.row()
                lines.forEach { l ->
                    val cell = ui.column()
                    cell.setPadding(0, 0, ui.dp(8), 0)
                    cell.addView(ui.ellipsized(ui.text(l.name, 12, ui.text2, 500), 1))
                    cell.addView(
                        ui.ellipsized(ui.text(l.value, 14, if (l.own) ui.accent else ui.text, 600), 1),
                        ui.fill(2)
                    )
                    row.addView(cell, ui.weight())
                }
                ui.add(col, row, if (i == 0) 0 else 10)
            }
            return col
        }
    }
}
