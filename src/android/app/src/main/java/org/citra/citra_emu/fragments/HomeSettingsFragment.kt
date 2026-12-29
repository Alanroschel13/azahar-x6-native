// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.fragments

import android.annotation.SuppressLint
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.navigation.fragment.findNavController
import com.google.android.material.transition.MaterialSharedAxis
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch
import org.citra.citra_emu.BuildConfig
import org.citra.citra_emu.R
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.ui.SettingsActivity
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.ui.cashew.GameFacts
import org.citra.citra_emu.ui.cashew.HomeTools
import org.citra.citra_emu.ui.cashew.Ui
import org.citra.citra_emu.utils.GpuDriverHelper
import org.citra.citra_emu.utils.LogShare
import org.citra.citra_emu.viewmodel.DriverViewModel
import org.citra.citra_emu.viewmodel.HomeViewModel

/** Ajustes: o cartão do app, as seções em duas colunas dizendo o que está valendo, as pastas e a ajuda */
class HomeSettingsFragment : Fragment() {
    private val homeViewModel: HomeViewModel by activityViewModels()
    private val driverViewModel: DriverViewModel by activityViewModels()
    private val tools = HomeTools(this)

    private lateinit var ui: Ui
    private lateinit var cards: LinearLayout

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enterTransition = MaterialSharedAxis(MaterialSharedAxis.X, true)
        returnTransition = MaterialSharedAxis(MaterialSharedAxis.X, false)
        exitTransition = MaterialSharedAxis(MaterialSharedAxis.X, true)
        reenterTransition = MaterialSharedAxis(MaterialSharedAxis.X, false)
    }

    // This is using the correct scope, lint is just acting up
    @SuppressLint("UnsafeRepeatOnLifecycleDetector")
    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, savedInstanceState: Bundle?): View {
        ui = Ui(requireContext())
        val page = ui.Page(ui.str(R.string.cashew_settings), { findNavController().popBackStack() }, 860)
        ui.add(page.body, appCard())
        cards = ui.column()
        ui.add(page.body, cards, 2)

        val games = ui.Row(R.drawable.pi_folder_games, ui.str(R.string.cashew_games_folder)) { tools.pickGamesFolder() }
        val user = ui.Row(R.drawable.pi_folder_saves, ui.str(R.string.cashew_user_folder)) { tools.pickUserFolder() }
        ui.group(
            page.body,
            R.string.cashew_group_files,
            Ui.SECTION_GAP,
            games,
            user,
            ui.Row(
                R.drawable.pi_download,
                ui.str(R.string.install_game_content),
                ui.str(R.string.install_game_content_description)
            ) { tools.installCia() },
            ui.Row(
                R.drawable.pi_console,
                ui.str(R.string.setup_system_files),
                ui.str(R.string.cashew_line_system_files)
            ) { tools.systemFiles() }
        )

        val custom = GpuDriverHelper.supportsCustomDriverLoading()
        val driver = ui.Row(R.drawable.pi_driver, ui.str(R.string.gpu_driver_manager)) {
            if (custom) {
                findNavController().navigate(R.id.driverManagerFragment)
            } else {
                MessageDialogFragment.newInstance(
                    R.string.custom_driver_not_supported,
                    R.string.custom_driver_not_supported_description
                ).show(childFragmentManager, MessageDialogFragment.TAG)
            }
        }
        if (!custom) driver.value(ui.str(R.string.cashew_driver_system))
        ui.group(
            page.body,
            R.string.cashew_group_connect,
            Ui.SECTION_GAP,
            driver,
            ui.Row(R.drawable.pi_users, ui.str(R.string.multiplayer), ui.str(R.string.multiplayer_description)) {
                tools.multiplayer()
            },
            ui.Row(
                R.drawable.pi_globe,
                ui.str(R.string.artic_base_connect),
                ui.str(R.string.artic_base_connect_description)
            ) { tools.articBase() }
        )
        ui.group(
            page.body,
            R.string.cashew_group_help,
            Ui.SECTION_GAP,
            ui.Row(R.drawable.pi_log, ui.str(R.string.share_log), ui.str(R.string.cashew_line_log)) {
                LogShare.share(requireContext())
            },
            ui.Row(R.drawable.pi_undo, ui.str(R.string.reset_all_settings), ui.str(R.string.cashew_line_reset)) {
                open(SettingsFile.FILE_NAME_CONFIG)
            },
            ui.Row(R.drawable.pi_info, ui.str(R.string.about), ui.str(R.string.about_description)) { about() }
        )

        viewLifecycleOwner.lifecycleScope.launch {
            viewLifecycleOwner.repeatOnLifecycle(Lifecycle.State.STARTED) {
                combine(
                    homeViewModel.gamesDir,
                    homeViewModel.userDir,
                    driverViewModel.selectedDriverMetadata
                ) { g, u, d -> Triple(g, u, d) }.collect { (g, u, d) ->
                    games.value(folderName(g))
                    user.value(folderName(u))
                    if (custom) driver.value(d)
                }
            }
        }
        return page.root
    }

    override fun onResume() {
        super.onResume()
        homeViewModel.setStatusBarShadeVisibility(visible = true)
        fillCards()
    }

    private fun folderName(path: String): String =
        if (path.isEmpty()) ui.str(R.string.cashew_not_chosen) else path.substringAfterLast(':').ifEmpty { path }

    private fun open(section: String) = SettingsActivity.launch(requireContext(), section, "", "")

    private fun about() = findNavController().navigate(R.id.aboutFragment)

    private fun appCard(): View {
        val row = ui.row()
        row.setPadding(ui.dp(14), ui.dp(14), ui.dp(14), ui.dp(14))
        row.addView(
            ui.image(androidx.core.content.ContextCompat.getDrawable(requireContext(), R.drawable.cashew_badge), 56)
        )
        val col = ui.column()
        col.addView(ui.text(ui.str(R.string.app_name), 20, ui.text, 800))
        col.addView(ui.ellipsized(ui.small(BuildConfig.VERSION_NAME), 1), ui.fill(3))
        col.addView(ui.text(ui.str(R.string.cashew_home_tuned), 13, ui.leaf, 600), ui.fill(3))
        row.addView(col, ui.weight(14))
        row.addView(ui.image(ui.tinted(R.drawable.ic_cw_chevron, ui.text2), 20))
        return ui.tappable(row, 22, ui.round(ui.tint, 22)) { about() }
    }

    private class Section(val icon: Int, val name: Int, val tag: String, val glance: List<String>)

    private fun fillCards() {
        val facts = GameFacts.of(requireContext(), CitraSettings.activeSettings).lines
        fun fact(i: Int) = "${facts[i].name}: ${facts[i].value}"
        fun words(id: Int) = ui.str(id).split("\n")
        val sections = listOf(
            Section(R.drawable.pi_gpu, R.string.preferences_graphics, CitraSettings.SECTION_RENDERER, listOf(fact(0), fact(1), fact(2))),
            Section(R.drawable.pi_display, R.string.preferences_layout, CitraSettings.SECTION_LAYOUT, listOf(fact(4)) + words(R.string.cashew_glance_layout)),
            Section(R.drawable.pi_controller, R.string.preferences_controls, CitraSettings.SECTION_CONTROLS, words(R.string.cashew_glance_controls)),
            Section(R.drawable.pi_audio, R.string.preferences_audio, CitraSettings.SECTION_AUDIO, words(R.string.cashew_glance_audio)),
            Section(R.drawable.pi_gauge, R.string.preferences_general, CitraSettings.SECTION_CORE, listOf(fact(5)) + words(R.string.cashew_glance_general)),
            Section(R.drawable.pi_console, R.string.preferences_system, CitraSettings.SECTION_SYSTEM, words(R.string.cashew_glance_system)),
            Section(R.drawable.pi_picture, R.string.preferences_camera, CitraSettings.SECTION_CAMERA, words(R.string.cashew_glance_camera)),
            Section(R.drawable.pi_globe, R.string.preferences_network, CitraSettings.SECTION_NETWORK, words(R.string.cashew_glance_network)),
            Section(R.drawable.pi_eye, R.string.preferences_theme, CitraSettings.SECTION_THEME, words(R.string.cashew_glance_theme)),
            Section(R.drawable.pi_developer, R.string.preferences_debug, CitraSettings.SECTION_DEBUG, words(R.string.cashew_glance_debug))
        )
        cards.removeAllViews()
        val across = if (resources.configuration.screenWidthDp >= 600) 4 else 2
        sections.chunked(across).forEach { line ->
            val row = LinearLayout(requireContext())
            line.forEachIndexed { i, s ->
                row.addView(
                    card(s),
                    LinearLayout.LayoutParams(0, Ui.MATCH, 1f).apply { marginStart = ui.dp(if (i == 0) 0 else 10) }
                )
            }
            repeat(across - line.size) { row.addView(View(requireContext()), ui.weight(10)) }
            ui.add(cards, row, 10)
        }
    }

    private fun card(s: Section): View {
        val c = ui.column()
        c.minimumHeight = ui.dp(108)
        c.setPadding(ui.dp(14), ui.dp(14), ui.dp(14), ui.dp(14))
        c.addView(ui.tileIcon(ui.icon(s.icon), 34, 11, 20))
        ui.add(c, ui.ellipsized(ui.text(ui.str(s.name), 16, ui.text, 700), 1), 10)
        ui.add(c, ui.ellipsized(ui.small(s.glance.joinToString("\n")), 3), 4)
        return ui.tappable(c, 20, ui.round(ui.card, 20, ui.stroke, 1)) { open(s.tag) }
    }
}
