// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.content.Intent
import android.net.Uri
import android.widget.LinearLayout
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.edit
import androidx.fragment.app.Fragment
import androidx.lifecycle.ViewModelProvider
import androidx.navigation.fragment.findNavController
import androidx.preference.PreferenceManager
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.HomeNavigationDirections
import org.citra.citra_emu.R
import org.citra.citra_emu.databinding.DialogSoftwareKeyboardBinding
import org.citra.citra_emu.features.settings.SettingKeys
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.ui.main.MainActivity
import org.citra.citra_emu.utils.GameHelper
import org.citra.citra_emu.utils.PermissionsHandler
import org.citra.citra_emu.viewmodel.HomeViewModel

/** As ações do app que não são de um jogo: pastas, CIA, arquivos do sistema, Artic Base e multijogador */
class HomeTools(private val fragment: Fragment) {
    private val activity get() = fragment.requireActivity() as MainActivity
    private val preferences
        get() = PreferenceManager.getDefaultSharedPreferences(CitraApplication.appContext)

    private val gamesFolder = fragment.registerForActivityResult(
        ActivityResultContracts.OpenDocumentTree()
    ) { result: Uri? ->
        if (result == null) return@registerForActivityResult
        activity.contentResolver.takePersistableUriPermission(
            result,
            Intent.FLAG_GRANT_READ_URI_PERMISSION
        )
        // When a new directory is picked, we currently will reset the existing games
        // database. This effectively means that only one game directory is supported.
        preferences.edit { putString(GameHelper.KEY_GAME_PATH, result.toString()) }
        Toast.makeText(CitraApplication.appContext, R.string.games_dir_selected, Toast.LENGTH_LONG).show()
        ViewModelProvider(activity)[HomeViewModel::class.java].setGamesDir(activity, result.path!!)
    }

    fun pickGamesFolder() = gamesFolder.launch(null)

    fun pickUserFolder() = PermissionsHandler.compatibleSelectDirectory(activity.openCitraDirectory)

    fun installCia() = activity.ciaFileInstaller.launch(true)

    fun multiplayer() = activity.displayMultiplayerDialog()

    fun systemFiles() = fragment.findNavController().navigate(R.id.systemFilesFragment)

    fun articBase() {
        val binding = DialogSoftwareKeyboardBinding.inflate(fragment.layoutInflater)
        binding.editTextInput.setText(preferences.getString(SettingKeys.last_artic_base_addr(), ""))
        MaterialAlertDialogBuilder(fragment.requireContext())
            .setTitle(R.string.artic_base_enter_address)
            .setView(binding.root)
            .setNegativeButton(android.R.string.cancel, null)
            .setPositiveButton(R.string.cashew_connect) { _, _ ->
                val address = binding.editTextInput.text.toString()
                if (address.isEmpty()) return@setPositiveButton
                preferences.edit { putString(SettingKeys.last_artic_base_addr(), address) }
                fragment.findNavController().navigate(
                    HomeNavigationDirections.actionGlobalEmulationActivity(
                        Game(
                            title = fragment.getString(R.string.artic_base),
                            path = "articbase://$address",
                            filename = ""
                        )
                    )
                )
            }
            .show()
    }

    /** A página Instalar */
    fun install(ui: Ui, box: LinearLayout) {
        fun card(icon: Int, title: Int, text: Int, button: Int, primary: Boolean, run: () -> Unit) {
            val c = ui.card()
            val head = ui.row()
            head.addView(ui.tileIcon(ui.icon(icon), 44, 12, 24))
            head.addView(ui.heading(ui.str(title)), ui.weight(14))
            c.addView(head, ui.fill())
            ui.add(c, ui.small(ui.str(text)), 10)
            ui.add(
                c,
                ui.button(ui.str(button), if (primary) Ui.Kind.PRIMARY else Ui.Kind.TONAL) { run() },
                14
            )
            ui.add(box, c, Ui.GAP)
        }
        card(
            R.drawable.pi_download,
            R.string.install_game_content,
            R.string.install_game_content_description,
            R.string.cashew_pick_cia,
            true
        ) { installCia() }
        card(
            R.drawable.pi_folder_games,
            R.string.cashew_games_folder,
            R.string.cashew_games_folder_text,
            R.string.cashew_pick_folder,
            false
        ) { pickGamesFolder() }
        card(
            R.drawable.pi_console,
            R.string.setup_system_files,
            R.string.setup_system_files_description,
            R.string.cashew_open,
            false
        ) { systemFiles() }
        card(
            R.drawable.pi_globe,
            R.string.artic_base,
            R.string.artic_base_connect_description,
            R.string.cashew_connect,
            false
        ) { articBase() }
    }
}
