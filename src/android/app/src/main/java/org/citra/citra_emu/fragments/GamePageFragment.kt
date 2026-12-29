// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.fragments

import android.os.Bundle
import android.view.Gravity
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.lifecycle.lifecycleScope
import androidx.navigation.fragment.findNavController
import androidx.navigation.fragment.navArgs
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.transition.MaterialSharedAxis
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.R
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.ui.cashew.NativeCompile
import org.citra.citra_emu.ui.cashew.CoverAdapter
import org.citra.citra_emu.ui.cashew.GameActions
import org.citra.citra_emu.ui.cashew.GameFacts
import org.citra.citra_emu.ui.cashew.HomeParts
import org.citra.citra_emu.ui.cashew.Ui
import org.citra.citra_emu.viewmodel.HomeViewModel

/** A página de um jogo: a capa, Jogar, com o que ele começa, os ajustes só dele por área, conteúdo e manutenção */
class GamePageFragment : Fragment() {
    private val args: GamePageFragmentArgs by navArgs()
    private val homeViewModel: HomeViewModel by activityViewModels()
    private val actions = GameActions(this)
    private val game: Game get() = args.game

    private lateinit var ui: Ui
    private lateinit var factsPlace: FrameLayout
    private var cartridge: Ui.Row? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enterTransition = MaterialSharedAxis(MaterialSharedAxis.X, true)
        returnTransition = MaterialSharedAxis(MaterialSharedAxis.X, false)
        reenterTransition = MaterialSharedAxis(MaterialSharedAxis.X, false)
    }

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, savedInstanceState: Bundle?): View {
        ui = Ui(requireContext())
        factsPlace = FrameLayout(requireContext())
        return if (resources.configuration.screenWidthDp >= 600) wide() else phone()
    }

    override fun onResume() {
        super.onResume()
        homeViewModel.setStatusBarShadeVisibility(visible = true)
        loadFacts()
    }

    private fun back() = findNavController().popBackStack()

    private fun phone(): View {
        val page = ui.Page("", { back() })
        val head = ui.row()
        head.addView(cover(), LinearLayout.LayoutParams(ui.dp(120), ui.dp(120)))
        head.addView(names(24), ui.weight(16))
        ui.add(page.body, head)
        ui.add(page.body, playRow(), 18)
        if (game.titleId != 0L) ui.add(page.body, NativeCompile.card(this, ui, game), 14)
        ui.add(page.body, factsPlace, 18)
        areas(page.body)
        return page.root
    }

    /** Em tela larga: o jogo numa coluna à esquerda, as áreas à direita */
    private fun wide(): View {
        val root = ui.row()
        root.setBackgroundColor(ui.bg)
        root.gravity = Gravity.TOP
        val left = ui.column()
        val bar = ui.header("", { back() })
        left.addView(bar)
        left.addView(cover(), LinearLayout.LayoutParams(ui.dp(150), ui.dp(150)))
        ui.add(left, names(20), 12)
        ui.add(left, playRow(), 14)
        if (game.titleId != 0L) ui.add(left, NativeCompile.card(this, ui, game), 12)
        val leftScroll = ScrollView(requireContext())
        leftScroll.isVerticalScrollBarEnabled = false
        leftScroll.clipToPadding = false
        leftScroll.addView(left)
        val right = ui.column()
        ui.add(right, factsPlace, 14)
        areas(right)
        val rightScroll = ScrollView(requireContext())
        rightScroll.isVerticalScrollBarEnabled = false
        rightScroll.clipToPadding = false
        rightScroll.addView(right)
        root.addView(leftScroll, LinearLayout.LayoutParams(ui.dp(230), Ui.MATCH))
        root.addView(rightScroll, LinearLayout.LayoutParams(0, Ui.MATCH, 1f).apply { marginStart = ui.dp(24) })
        ui.insets(root) { l, t, r, b ->
            root.setPadding(l + ui.dp(20), t, r + ui.dp(20), 0)
            leftScroll.setPadding(0, 0, 0, b + ui.dp(16))
            rightScroll.setPadding(0, 0, 0, b + ui.dp(16))
        }
        return root
    }

    private fun cover(): View = androidx.appcompat.widget.AppCompatImageView(requireContext()).apply {
        scaleType = android.widget.ImageView.ScaleType.CENTER_CROP
        CoverAdapter.clip(ui, this, 20)
        CoverAdapter.showCover(ui, this, game)
        importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
    }

    private fun names(size: Int): View {
        val col = ui.column()
        val name = ui.ellipsized(ui.text(game.title, size, ui.text, 800), 3)
        name.letterSpacing = -0.02f
        col.addView(name)
        if (game.company.isNotEmpty()) ui.add(col, ui.ellipsized(ui.text(game.company, 14, ui.text2, 500), 1), 4)
        val played = GameActions.playTime(game)?.let { ui.str(R.string.cashew_played_for, it) }
            ?: ui.str(R.string.cashew_home_first)
        ui.add(col, ui.text(played, 13, ui.accent, 600), 4)
        val chips = ui.row()
        chips.addView(ui.chip(if (game.isInstalled) ui.str(R.string.search_installed) else game.fileType))
        val region = GameActions.regions(requireContext(), game.regions)
        chips.addView(ui.chip(region), ui.wrap(6))
        ui.add(col, chips, 10)
        return col
    }

    /** Jogar, com o coração do favorito ao lado (do mesmo tamanho, sem competir com o Jogar) */
    private fun playRow(): View {
        val row = ui.row()
        row.addView(play(), ui.weight())
        val heart = android.widget.ImageView(requireContext())
        val pad = ui.dp(14)
        heart.setPadding(pad, pad, pad, pad)
        fun paint() {
            val liked = actions.isFavorite(game)
            heart.setImageDrawable(
                ui.tinted(if (liked) R.drawable.pi_heart_full else R.drawable.pi_heart, if (liked) ui.primary else ui.text)
            )
            heart.contentDescription = ui.str(if (liked) R.string.cw_unlike else R.string.cw_like)
        }
        paint()
        ui.tappable(heart, 15, ui.round(ui.tint, 15)) {
            actions.toggleFavorite(game)
            paint()
        }
        ui.role(heart, "android.widget.Button")
        row.addView(heart, LinearLayout.LayoutParams(ui.dp(56), ui.dp(56)).apply { marginStart = ui.dp(10) })
        return row
    }

    private fun play() = ui.button(ui.str(R.string.cashew_home_play), Ui.Kind.PRIMARY, R.drawable.ic_cw_play) {
        actions.play(game)
    }.apply {
        minHeight = ui.dp(56)
        isFocusedByDefault = true
    }

    private fun loadFacts() {
        val app = requireContext()
        viewLifecycleOwner.lifecycleScope.launch {
            val facts = withContext(Dispatchers.IO) { GameFacts.read(app, game) }
            val card = ui.card(16)
            card.addView(HomeParts(ui, actions).auto(facts) { resetToAuto() })
            factsPlace.removeAllViews()
            factsPlace.addView(card)
        }
    }

    private fun resetToAuto() {
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.cashew_auto_reset)
            .setMessage(getString(R.string.cashew_auto_reset_ask, game.title))
            .setNegativeButton(android.R.string.cancel, null)
            .setPositiveButton(R.string.cashew_auto_reset) { _, _ ->
                viewLifecycleOwner.lifecycleScope.launch {
                    withContext(Dispatchers.IO) { SettingsFile.deletePerAppFile(GameActions.gameId(game)) }
                    loadFacts()
                }
            }
            .show()
    }

    private fun row(icon: Int, name: Int, value: Int = 0, dangerous: Boolean = false, run: () -> Unit) =
        ui.Row(icon, ui.str(name), if (value == 0) null else ui.str(value), !dangerous, dangerous) { run() }

    private fun section(icon: Int, name: Int, value: Int, tag: String) =
        row(icon, name, value) { actions.settings(game, tag) }

    private fun areas(box: LinearLayout) {
        if (game.titleId != 0L) {
            ui.group(
                box,
                R.string.cashew_group_only_game,
                Ui.SECTION_GAP,
                section(R.drawable.pi_gpu, R.string.preferences_graphics, R.string.cashew_line_graphics, CitraSettings.SECTION_RENDERER),
                section(R.drawable.pi_display, R.string.preferences_layout, R.string.cashew_line_layout, CitraSettings.SECTION_LAYOUT),
                section(R.drawable.pi_controller, R.string.preferences_controls, R.string.cashew_line_controls, CitraSettings.SECTION_CONTROLS),
                section(R.drawable.pi_audio, R.string.preferences_audio, R.string.cashew_line_audio, CitraSettings.SECTION_AUDIO),
                section(R.drawable.pi_console, R.string.preferences_system, R.string.cashew_line_system, CitraSettings.SECTION_SYSTEM),
                row(R.drawable.pi_settings, R.string.cashew_all_settings, R.string.cashew_line_all) {
                    actions.settings(game)
                }
            )
        }

        val content = mutableListOf(
            row(R.drawable.pi_star, R.string.cheats, R.string.cashew_line_cheats) { actions.cheats(game) },
            row(R.drawable.pi_folder_saves, R.string.cashew_area_folders, R.string.cashew_line_folders) {
                actions.folders(game)
            },
            row(R.drawable.pi_shortcut, R.string.create_shortcut, R.string.cashew_line_shortcut) {
                actions.shortcut(game)
            }
        )
        if (game.isInsertable) {
            val r = ui.Row(R.drawable.pi_cartridge, ui.str(R.string.cashew_cartridge), chevron = false) {}
                .switch(actions.isInserted(game)) {
                    actions.toggleCartridge(game)
                    showCartridge()
                }
            cartridge = r
            showCartridge()
            content.add(r)
        }
        ui.group(box, R.string.cashew_group_content, Ui.SECTION_GAP, *content.toTypedArray())

        val pack = if (game.isCompressed) R.string.decompress else R.string.compress
        ui.group(
            box,
            R.string.cashew_group_care,
            Ui.SECTION_GAP,
            row(
                if (game.isCompressed) R.drawable.pi_pack_out else R.drawable.pi_pack_in,
                pack,
                if (game.isInstalled) R.string.compress_decompress_installed_app else R.string.cashew_line_compress
            ) { actions.compressOrDecompress(game) }.enabled(!game.isInstalled),
            row(R.drawable.pi_undo, R.string.delete_shader_cache, R.string.cashew_line_cache) {
                actions.deleteShaderCache(game)
            },
            row(R.drawable.pi_trash, R.string.cashew_uninstall, R.string.cashew_line_uninstall, dangerous = true) {
                actions.uninstall(game) {
                    activity?.runOnUiThread { if (isAdded) back() }
                }
            }
        )

        ui.add(box, ui.section(ui.str(R.string.cashew_group_file)), Ui.SECTION_GAP)
        val file = ui.card(16)
        listOf(
            R.string.game_context_id to GameActions.gameId(game),
            R.string.game_context_file to game.filename,
            R.string.game_context_type to game.fileType
        ).forEachIndexed { i, (label, value) ->
            val line = ui.row()
            line.addView(ui.text(ui.str(label), 13, ui.text2, 600), LinearLayout.LayoutParams(ui.dp(72), Ui.WRAP))
            line.addView(ui.text(value, 13).apply { setTextIsSelectable(true) }, ui.weight())
            ui.add(file, line, if (i == 0) 0 else 8)
        }
        ui.add(box, file, 8)
    }

    private fun showCartridge() {
        cartridge?.value(
            ui.str(if (actions.isInserted(game)) R.string.cashew_inserted else R.string.cashew_line_cartridge)
        )
    }
}
