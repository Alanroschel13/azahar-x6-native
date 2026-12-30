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
import org.citra.citra_emu.fragments.MessageDialogFragment
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.ui.main.MainActivity
import org.citra.citra_emu.utils.GameHelper
import org.citra.citra_emu.utils.GpuDriverHelper
import org.citra.citra_emu.utils.LogShare
import org.citra.citra_emu.utils.PermissionsHandler
import org.citra.citra_emu.viewmodel.DriverViewModel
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

    fun hub(ui: Ui, box: LinearLayout) {
        val home = ViewModelProvider(activity)[HomeViewModel::class.java]
        val drivers = ViewModelProvider(activity)[DriverViewModel::class.java]
        fun folderName(path: String) = if (path.isEmpty()) {
            ui.str(R.string.cashew_not_chosen)
        } else {
            path.substringAfterLast(':').ifEmpty { path }
        }

        val games = ui.Row(R.drawable.pi_folder_games, ui.str(R.string.cashew_games_folder)) { pickGamesFolder() }
        val user = ui.Row(R.drawable.pi_folder_saves, ui.str(R.string.cashew_user_folder)) { pickUserFolder() }
        ui.group(
            box,
            R.string.cashew_group_files,
            Ui.SECTION_GAP,
            games,
            user,
            ui.Row(
                R.drawable.pi_download,
                ui.str(R.string.install_game_content),
                ui.str(R.string.install_game_content_description)
            ) { installCia() },
            ui.Row(
                R.drawable.pi_console,
                ui.str(R.string.setup_system_files),
                ui.str(R.string.cashew_line_system_files)
            ) { systemFiles() }
        )

        val custom = GpuDriverHelper.supportsCustomDriverLoading()
        val driver = ui.Row(R.drawable.pi_driver, ui.str(R.string.gpu_driver_manager)) {
            if (custom) {
                fragment.findNavController().navigate(R.id.driverManagerFragment)
            } else {
                MessageDialogFragment.newInstance(
                    R.string.custom_driver_not_supported,
                    R.string.custom_driver_not_supported_description
                ).show(fragment.childFragmentManager, MessageDialogFragment.TAG)
            }
        }
        if (!custom) driver.value(ui.str(R.string.cashew_driver_system))
        ui.group(
            box,
            R.string.cashew_group_connect,
            Ui.SECTION_GAP,
            driver,
            ui.Row(R.drawable.pi_users, ui.str(R.string.multiplayer), ui.str(R.string.multiplayer_description)) {
                multiplayer()
            },
            ui.Row(
                R.drawable.pi_globe,
                ui.str(R.string.artic_base_connect),
                ui.str(R.string.artic_base_connect_description)
            ) { articBase() }
        )
        ui.group(
            box,
            0,
            Ui.SECTION_GAP,
            ui.Row(R.drawable.pi_log, ui.str(R.string.share_log), ui.str(R.string.cashew_line_log)) {
                LogShare.share(ui.ctx)
            },
            ui.Row(R.drawable.pi_copies, ui.str(R.string.cashew_xy_port_title), ui.str(R.string.cashew_xy_port_line)) {
                ui.ctx.startActivity(Intent(ui.ctx, org.citra.citra_emu.xy.XYPortActivity::class.java))
            }
        )
        games.value(folderName(home.gamesDir.value))
        user.value(folderName(home.userDir.value))
        if (custom) driver.value(drivers.selectedDriverMetadata.value)
    }
}
