// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.content.Context
import android.content.Intent
import android.content.SharedPreferences
import android.content.pm.ShortcutInfo
import android.content.pm.ShortcutManager
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.drawable.BitmapDrawable
import android.graphics.drawable.Icon
import android.net.Uri
import android.os.SystemClock
import android.widget.Toast
import androidx.activity.result.contract.ActivityResultContracts
import androidx.core.content.edit
import androidx.core.graphics.drawable.toDrawable
import androidx.core.graphics.scale
import androidx.core.net.toUri
import androidx.documentfile.provider.DocumentFile
import androidx.fragment.app.Fragment
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.lifecycleScope
import androidx.navigation.fragment.findNavController
import androidx.preference.PreferenceManager
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.HomeNavigationDirections
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.databinding.DialogShortcutBinding
import org.citra.citra_emu.features.settings.ui.SettingsActivity
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.fragments.CompressProgressDialogFragment
import org.citra.citra_emu.fragments.IndeterminateProgressDialogFragment
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.utils.BuildUtil
import org.citra.citra_emu.utils.FileUtil
import org.citra.citra_emu.utils.Log
import org.citra.citra_emu.viewmodel.CompressProgressDialogViewModel
import org.citra.citra_emu.viewmodel.GamesViewModel

/**
 * Tudo o que se faz com um jogo fora dele: jogar, pastas, atalho, truques, ajustes, compactar, cache e desinstalar.
 * Precisa ser criado junto com o fragmento (registra os seletores de arquivo).
 */
class GameActions(private val fragment: Fragment) {
    private var lastClickTime = 0L
    private var shortcutImage: String? = null
    private var shortcutBinding: DialogShortcutBinding? = null
    private var pendingCompressPath: String? = null
    private var shouldCompress = true

    private val context: Context get() = fragment.requireContext()
    private val games: GamesViewModel
        get() = ViewModelProvider(fragment.requireActivity())[GamesViewModel::class.java]
    private val preferences: SharedPreferences
        get() = PreferenceManager.getDefaultSharedPreferences(CitraApplication.appContext)

    private val openImage = fragment.registerForActivityResult(
        ActivityResultContracts.GetContent()
    ) { uri: Uri? ->
        if (uri != null && shortcutBinding != null) {
            shortcutImage = uri.toString()
            shortcutBinding?.imageScaleSwitch?.isEnabled = true
            refreshShortcutIcon()
        }
    }

    private val createCompressed = fragment.registerForActivityResult(
        ActivityResultContracts.CreateDocument("application/octet-stream")
    ) { uri: Uri? ->
        compress(pendingCompressPath, uri, shouldCompress)
        pendingCompressPath = null
    }

    private fun favoriteKey(game: Game) = "cashew.favorite." +
        (if (game.titleId == 0L) game.path else gameId(game))

    fun isFavorite(game: Game) = preferences.getBoolean(favoriteKey(game), false)

    fun toggleFavorite(game: Game) {
        val selected = !isFavorite(game)
        preferences.edit { putBoolean(favoriteKey(game), selected) }
    }

    // ---- Jogar ----

    fun play(game: Game) {
        // Double-click prevention, using threshold of 1000 ms
        if (SystemClock.elapsedRealtime() - lastClickTime < 1000) return
        lastClickTime = SystemClock.elapsedRealtime()
        checkExists(game)
        preferences.edit { putLong(game.keyLastPlayedTime, System.currentTimeMillis()) }
        fragment.findNavController()
            .navigate(HomeNavigationDirections.actionGlobalEmulationActivity(game))
    }

    fun openPage(game: Game) {
        if (!game.valid) {
            MaterialAlertDialogBuilder(context)
                .setTitle(R.string.properties)
                .setMessage(R.string.properties_not_loaded)
                .setPositiveButton(android.R.string.ok, null)
                .show()
            return
        }
        if (fragment.findNavController().currentDestination?.id == R.id.gamePageFragment) return
        fragment.findNavController()
            .navigate(HomeNavigationDirections.actionGlobalGamePageFragment(game))
    }

    /** Triggers a library refresh if the user clicks on stale data */
    private fun checkExists(game: Game) {
        if (game.isInstalled) return
        val uri = game.path.toUri()
        val exists = if (BuildUtil.isGooglePlayBuild || FileUtil.isNativePath(game.path)) {
            DocumentFile.fromSingleUri(CitraApplication.appContext, uri)?.exists() == true
        } else {
            NativeLibrary.nativeFileExists(NativeLibrary.getNativePath(uri))
        }
        if (exists) return
        Log.error("[GameActions] ROM file does not exist: ${game.path}")
        toast(R.string.loader_error_file_not_found, Toast.LENGTH_LONG)
        games.reloadGames(true)
    }

    fun settings(game: Game, section: String = SettingsFile.FILE_NAME_CONFIG) =
        SettingsActivity.launch(context, section, gameId(game), game.title)

    fun cheats(game: Game) = fragment.findNavController()
        .navigate(HomeNavigationDirections.actionGlobalCheatsFragment(game.titleId))

    // ---- Cartucho ----

    fun isInserted(game: Game): Boolean =
        game.isInsertable && preferences.getString(INSERTED, "") == game.path

    fun toggleCartridge(game: Game) {
        val path = if (isInserted(game)) "" else game.path
        preferences.edit { putString(INSERTED, path) }
    }

    // ---- Pastas ----

    private class Directories(game: Game) {
        private val id = String.format("%016x", game.titleId)
        private val upperId = String.format("%016X", game.titleId)
        val game = game.path.substringBeforeLast("/")
        val app = this.game.split("/").filter { it.isNotEmpty() }.joinToString("/")
        val save = "$SDMC/title/${id.substring(0, 8)}/${id.substring(8)}/data/00000001"
        val mods = "load/mods/$upperId"
        val textures = "load/textures/$upperId"
        val dlc = "$SDMC/title/0004008c/${id.substring(8)}/content"
        val updates = "$SDMC/title/0004000e/${id.substring(8)}/content"
        val extra = "$SDMC/extdata/00000000/${upperId.substring(8, 14).padStart(8, '0')}"
    }

    private fun folder(dir: String, create: Boolean = false): Uri? =
        CitraApplication.documentsTree.folderUriHelper(dir, create)

    private fun exists(dir: String): Boolean =
        folder(dir)?.let { DocumentFile.fromTreeUri(context, it)?.exists() } ?: false

    private fun openFolder(dir: String, create: Boolean = false) {
        val uri = folder(dir, create) ?: return toast(R.string.cashew_folder_missing)
        val intent = Intent(Intent.ACTION_VIEW)
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            .setType("*/*")
        intent.data = uri
        try {
            context.startActivity(intent)
        } catch (_: android.content.ActivityNotFoundException) {
            toast(R.string.cashew_folder_no_app)
        }
    }

    fun saveFolder(game: Game) = openFolder(Directories(game).save)

    fun folders(game: Game) {
        val d = Directories(game)
        fun item(icon: Int, name: Int, dir: String) = exists(dir).let { there ->
            Sheets.Item(
                icon,
                context.getString(name),
                if (there) null else context.getString(R.string.cashew_folder_empty),
                enabled = there
            ) { openFolder(dir) }
        }
        fun made(icon: Int, name: Int, dir: String) =
            Sheets.Item(icon, context.getString(name)) { openFolder(dir, true) }
        Sheets.show(
            context,
            context.getString(R.string.cashew_area_folders),
            listOf(
                item(R.drawable.pi_folder_saves, R.string.game_context_open_save_dir, d.save),
                made(R.drawable.pi_mods, R.string.game_context_open_mods, d.mods),
                made(R.drawable.pi_picture, R.string.game_context_open_textures, d.textures),
                item(R.drawable.pi_folder_games, R.string.game_context_open_app, d.app),
                item(R.drawable.pi_update, R.string.game_context_open_updates, d.updates),
                item(R.drawable.pi_dlc, R.string.game_context_open_dlc, d.dlc),
                item(R.drawable.pi_folder, R.string.game_context_open_extra, d.extra)
            )
        )
    }

    fun uninstall(game: Game, after: () -> Unit) {
        val d = Directories(game)
        fun item(icon: Int, name: Int, dir: String, titleId: Long, media: Game.MediaType, gone: Boolean) =
            Sheets.Item(icon, context.getString(name), enabled = exists(dir), dangerous = true) {
                MaterialAlertDialogBuilder(context)
                    .setTitle(name)
                    .setMessage(context.getString(R.string.cashew_uninstall_ask, game.title))
                    .setNegativeButton(android.R.string.cancel, null)
                    .setPositiveButton(name) { _, _ ->
                        IndeterminateProgressDialogFragment.newInstance(
                            fragment.requireActivity(),
                            R.string.uninstalling,
                            false
                        ) {
                            NativeLibrary.uninstallTitle(titleId, media)
                            games.reloadGames(true)
                            if (gone) after()
                        }.show(
                            fragment.requireActivity().supportFragmentManager,
                            IndeterminateProgressDialogFragment.TAG
                        )
                    }
                    .show()
            }
        val sd = Game.MediaType.SDMC
        Sheets.show(
            context,
            context.getString(R.string.cashew_uninstall),
            listOf(
                item(R.drawable.pi_trash, R.string.uninstall_cia, d.game, game.titleId, game.mediaType, true),
                item(R.drawable.pi_dlc, R.string.game_context_uninstall_dlc, d.dlc, game.titleId or 0x8C00000000L, sd, false),
                item(R.drawable.pi_update, R.string.game_context_uninstall_updates, d.updates, game.titleId or 0xE00000000L, sd, false)
            )
        )
    }

    // ---- Atalho ----

    fun shortcut(game: Game) {
        // Default to false for zoomed in shortcut icons
        preferences.edit { putBoolean(STRETCH, false) }
        shortcutImage = null
        val binding = DialogShortcutBinding.inflate(fragment.layoutInflater)
        shortcutBinding = binding
        binding.shortcutNameInput.setText(game.title)
        binding.shortcutIcon.setImageDrawable(
            Covers.of(game)?.toDrawable(context.resources)
                ?: BitmapFactory.decodeResource(context.resources, R.drawable.no_icon)
                    ?.toDrawable(context.resources)
        )
        binding.shortcutIcon.setOnClickListener { openImage.launch("image/*") }
        binding.imageScaleSwitch.setOnCheckedChangeListener { _, isChecked ->
            preferences.edit { putBoolean(STRETCH, isChecked) }
            refreshShortcutIcon()
        }
        MaterialAlertDialogBuilder(context)
            .setTitle(R.string.create_shortcut)
            .setView(binding.root)
            .setNegativeButton(android.R.string.cancel, null)
            .setPositiveButton(android.R.string.ok) { _, _ ->
                val name = binding.shortcutNameInput.text.toString()
                val bitmap = (binding.shortcutIcon.drawable as? BitmapDrawable)?.bitmap
                if (name.isEmpty()) {
                    toast(R.string.shortcut_name_empty, Toast.LENGTH_LONG)
                } else {
                    pinShortcut(game, name, bitmap)
                }
            }
            .setOnDismissListener {
                shortcutBinding = null
                shortcutImage = null
            }
            .show()
    }

    private fun pinShortcut(game: Game, name: String, bitmap: Bitmap?) {
        val app = context.applicationContext
        fragment.requireActivity().lifecycleScope.launch(Dispatchers.IO) {
            val shortcut = ShortcutInfo.Builder(app, name)
                .setShortLabel(name)
                .setIcon(
                    if (bitmap != null) {
                        Icon.createWithBitmap(bitmap)
                    } else {
                        Icon.createWithResource(app, R.mipmap.ic_launcher)
                    }
                )
                .setIntent(game.launchIntent.apply { putExtra("launchedFromShortcut", true) })
                .build()
            app.getSystemService(ShortcutManager::class.java)?.requestPinShortcut(shortcut, null)
        }
    }

    private fun refreshShortcutIcon() {
        val image = shortcutImage ?: return
        val original = CitraApplication.appContext.contentResolver.openInputStream(image.toUri())
            .use { BitmapFactory.decodeStream(it) } ?: return
        val size = SHORTCUT_SIZE
        val scaled = if (preferences.getBoolean(STRETCH, true)) {
            original.scale(size, size)
        } else {
            // Zoom in to fit the bitmap while keeping the aspect ratio
            val factor = size.toFloat() / minOf(original.width, original.height)
            val w = (original.width * factor).toInt().coerceAtLeast(size)
            val h = (original.height * factor).toInt().coerceAtLeast(size)
            Bitmap.createBitmap(original.scale(w, h), (w - size) / 2, (h - size) / 2, size, size)
        }
        shortcutBinding?.shortcutIcon?.setImageBitmap(scaled)
    }

    // ---- Compactar ----

    fun compressOrDecompress(game: Game) {
        if (game.isInstalled) return toast(R.string.compress_decompress_installed_app, Toast.LENGTH_LONG)
        shouldCompress = !game.isCompressed
        pendingCompressPath = game.path
        val ext = NativeLibrary.getRecommendedExtension(game.path, shouldCompress)
        createCompressed.launch("${game.filename.substringBeforeLast('.')}.$ext")
    }

    private fun compress(inputPath: String?, outputUri: Uri?, compress: Boolean) {
        if (outputUri == null || inputPath == null) return
        val outputPath = if (!BuildUtil.isGooglePlayBuild) {
            "!" + NativeLibrary.getNativePath(outputUri)
        } else {
            outputUri.toString()
        }
        CompressProgressDialogViewModel.reset()
        val activity = fragment.requireActivity()
        val dialog = CompressProgressDialogFragment.newInstance(compress, outputPath)
        dialog.showNow(activity.supportFragmentManager, CompressProgressDialogFragment.TAG)
        activity.lifecycleScope.launch {
            val status = withContext(Dispatchers.IO) {
                if (compress) {
                    NativeLibrary.compressFile(inputPath, outputPath)
                } else {
                    NativeLibrary.decompressFile(inputPath, outputPath)
                }
            }
            dialog.dismissAllowingStateLoss()
            val message = when (status) {
                NativeLibrary.CompressStatus.SUCCESS ->
                    if (compress) R.string.compress_success else R.string.decompress_success

                NativeLibrary.CompressStatus.COMPRESS_UNSUPPORTED -> R.string.compress_unsupported

                NativeLibrary.CompressStatus.COMPRESS_ALREADY_COMPRESSED -> R.string.compress_already

                NativeLibrary.CompressStatus.COMPRESS_FAILED -> R.string.compress_failed

                NativeLibrary.CompressStatus.DECOMPRESS_UNSUPPORTED -> R.string.decompress_unsupported

                NativeLibrary.CompressStatus.DECOMPRESS_NOT_COMPRESSED ->
                    R.string.decompress_not_compressed

                NativeLibrary.CompressStatus.DECOMPRESS_FAILED -> R.string.decompress_failed

                NativeLibrary.CompressStatus.INSTALLED_APPLICATION ->
                    R.string.compress_decompress_installed_app
            }
            MaterialAlertDialogBuilder(activity)
                .setMessage(message)
                .setPositiveButton(android.R.string.ok, null)
                .show()
            ViewModelProvider(activity)[GamesViewModel::class.java].reloadGames(false)
        }
    }

    // ---- Cache de shaders ----

    fun deleteShaderCache(game: Game) {
        val scope = fragment.requireActivity().lifecycleScope
        fun delete(work: () -> Unit) {
            toast(R.string.deleting_shader_cache)
            scope.launch {
                withContext(Dispatchers.IO) { work() }
                toast(R.string.shader_cache_deleted)
            }
        }
        Sheets.show(
            context,
            context.getString(R.string.delete_shader_cache),
            listOf(
                Sheets.Item(R.drawable.pi_gpu, context.getString(R.string.vulkan)) {
                    delete { NativeLibrary.deleteVulkanShaderCache(game.titleId) }
                },
                Sheets.Item(R.drawable.pi_layers, context.getString(R.string.opengles)) {
                    delete { NativeLibrary.deleteOpenGLShaderCache(game.titleId) }
                }
            ),
            context.getString(R.string.delete_cache_select_backend)
        )
    }

    private fun toast(id: Int, length: Int = Toast.LENGTH_SHORT) =
        Toast.makeText(CitraApplication.appContext, id, length).show()

    companion object {
        private const val INSERTED = "insertedCartridge"
        private const val STRETCH = "shouldStretchIcon"
        private const val SHORTCUT_SIZE = 108
        private const val SDMC =
            "sdmc/Nintendo 3DS/00000000000000000000000000000000/00000000000000000000000000000000"

        fun gameId(game: Game): String = String.format("%016X", game.titleId)

        fun title(game: Game): String = if (game.fileType == "unknown") {
            CitraApplication.appContext.getString(R.string.invalid_rom)
        } else {
            game.title
        }

        /** "12h 34min", ou null quando ainda não foi jogado */
        fun playTime(game: Game): String? {
            val seconds = NativeLibrary.playTimeManagerGetPlayTime(game.titleId)
            if (seconds <= 0) return null
            val hours = seconds / 3600
            val minutes = (seconds % 3600) / 60
            return when {
                hours > 0 -> "${hours}h ${minutes}min"
                minutes > 0 -> "${minutes}min"
                else -> "${seconds}s"
            }
        }

        fun regions(context: Context, regions: String): String = regions.split("|").joinToString(", ") {
            context.getString(
                when (it) {
                    "Japan" -> R.string.japan
                    "North America" -> R.string.north_america
                    "Europe" -> R.string.europe
                    "Australia" -> R.string.australia
                    "China" -> R.string.china
                    "Korea" -> R.string.korea
                    "Taiwan" -> R.string.taiwan
                    "Region free" -> R.string.region_free
                    "Invalid region", "" -> R.string.invalid_region
                    else -> R.string.region_get_error
                }
            )
        }
    }
}
