// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fragments

import android.annotation.SuppressLint
import android.app.ActivityManager
import android.content.Context
import android.content.DialogInterface
import android.content.Intent
import android.content.IntentFilter
import android.content.SharedPreferences
import android.content.res.Configuration
import android.os.BatteryManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.ParcelFileDescriptor
import android.os.SystemClock
import android.text.Editable
import android.text.TextWatcher
import android.view.Gravity
import android.view.LayoutInflater
import android.view.MotionEvent
import android.view.Surface
import android.view.SurfaceHolder
import android.view.View
import android.view.ViewGroup
import android.widget.Toast
import androidx.activity.OnBackPressedCallback
import androidx.coordinatorlayout.widget.CoordinatorLayout
import androidx.core.view.ViewCompat
import androidx.core.view.WindowInsetsCompat
import androidx.drawerlayout.widget.DrawerLayout
import androidx.drawerlayout.widget.DrawerLayout.DrawerListener
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.navigation.findNavController
import androidx.navigation.fragment.navArgs
import androidx.preference.PreferenceManager
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.slider.Slider
import java.io.File
import java.text.DateFormat
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.launch
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.EmulationNavigationDirections
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.activities.EmulationActivity
import org.citra.citra_emu.databinding.DialogCheckboxBinding
import org.citra.citra_emu.databinding.DialogSliderBinding
import org.citra.citra_emu.databinding.FragmentEmulationBinding
import org.citra.citra_emu.display.PortraitScreenLayout
import org.citra.citra_emu.display.ScreenAdjustmentUtil
import org.citra.citra_emu.display.ScreenLayout
import org.citra.citra_emu.display.SecondaryDisplayLayout
import org.citra.citra_emu.features.input.Hotkey
import org.citra.citra_emu.features.settings.model.BooleanSetting
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.IntSetting
import org.citra.citra_emu.features.settings.ui.SettingsActivity
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.ui.cashew.Covers
import org.citra.citra_emu.ui.cashew.GameMenu
import org.citra.citra_emu.utils.DirectoryInitialization
import org.citra.citra_emu.utils.DirectoryInitialization.DirectoryInitializationState
import org.citra.citra_emu.utils.EmulationLifecycleUtil
import org.citra.citra_emu.utils.EmulationMenuSettings
import org.citra.citra_emu.utils.GameHelper
import org.citra.citra_emu.utils.Log
import org.citra.citra_emu.utils.LogShare
import org.citra.citra_emu.utils.TurboHelper
import org.citra.citra_emu.utils.ViewUtils
import org.citra.citra_emu.viewmodel.EmulationViewModel

class EmulationFragment :
    Fragment(),
    SurfaceHolder.Callback {
    private val preferences: SharedPreferences
        get() = PreferenceManager.getDefaultSharedPreferences(CitraApplication.appContext)

    private lateinit var emulationState: EmulationState
    private var perfStatsUpdater: Runnable? = null

    private val emulationActivity: EmulationActivity
        get() = (requireActivity() as EmulationActivity)

    private var _binding: FragmentEmulationBinding? = null
    private val binding get() = _binding!!

    private val args by navArgs<EmulationFragmentArgs>()

    private lateinit var game: Game
    private lateinit var screenAdjustmentUtil: ScreenAdjustmentUtil

    private val emulationViewModel: EmulationViewModel by activityViewModels()
    private val activeSettings get() = CitraSettings.activeSettings

    private val onPause = Runnable { togglePause() }
    private val onShutdown = Runnable { emulationState.stop() }

    // Only used if a game is passed through intent on google play variant
    private var gameFd: Int? = null

    override fun onAttach(context: Context) {
        super.onAttach(context)
        if (context is EmulationActivity) {
            NativeLibrary.setEmulationActivity(context)
        } else {
            throw IllegalStateException("EmulationFragment must have EmulationActivity parent")
        }
    }

    /**
     * Initialize anything that doesn't depend on the layout / views in here.
     */
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        // The game should have already been resolved and parsed by the Game Activity and stored in
        // the companion object, but otherwise parse it again
        val resolvedGame =
            EmulationActivity.processGame
                ?: GameHelper.getGameFromIntent(requireActivity(), requireActivity().intent)
        if (resolvedGame == null) {
            abortLaunch()
            return
        }
        game = resolvedGame

        // A cached fd:// path points at a descriptor the activity already closed, so open a live one
        var launchPath = game.path
        if (launchPath.startsWith("fd://")) {
            val uri = GameHelper.getLaunchUri(requireActivity().intent)
            gameFd = uri?.let {
                requireContext().contentResolver.openFileDescriptor(it, "r")?.detachFd()
            }
            if (gameFd == null) {
                abortLaunch()
                return
            }
            launchPath = "fd://$gameFd"
        }

        val insertedCartridge = preferences.getString("insertedCartridge", "")
        NativeLibrary.setInsertedCartridge(insertedCartridge ?: "")

        Log.info("[EmulationFragment] Starting application " + launchPath)

        // So this fragment doesn't restart on configuration changes; i.e. rotation.
        retainInstance = true
        emulationState = EmulationState(launchPath)
        screenAdjustmentUtil =
            ScreenAdjustmentUtil(
                requireContext(),
                requireActivity().windowManager
            )
        EmulationLifecycleUtil.addPauseResumeHook(onPause)
        EmulationLifecycleUtil.addShutdownHook(onShutdown)
    }

    private fun abortLaunch() {
        Toast.makeText(requireContext(), R.string.no_game_present, Toast.LENGTH_SHORT).show()
        requireActivity().finish()
    }

    override fun onCreateView(
        inflater: LayoutInflater,
        container: ViewGroup?,
        savedInstanceState: Bundle?
    ): View {
        _binding = FragmentEmulationBinding.inflate(inflater)
        return binding.root
    }

    // This is using the correct scope, lint is just acting up
    @SuppressLint("UnsafeRepeatOnLifecycleDetector")
    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        if (requireActivity().isFinishing) {
            return
        }
        binding.surfaceEmulation.holder.addCallback(this)
        binding.doneControlConfig.setOnClickListener {
            binding.doneControlConfig.visibility = View.GONE
            binding.surfaceInputOverlay.setIsInEditMode(false)
        }

        // Show/hide the "Stats" overlay
        updateShowPerformanceOverlay()

        val position = activeSettings.get(IntSetting.PERFORMANCE_OVERLAY_POSITION)
        updateStatsPosition(position)

        binding.drawerLayout.setDrawerLockMode(DrawerLayout.LOCK_MODE_LOCKED_CLOSED)
        binding.drawerLayout.addDrawerListener(object : DrawerListener {
            override fun onDrawerSlide(drawerView: View, slideOffset: Float) {
                binding.surfaceInputOverlay.dispatchTouchEvent(
                    MotionEvent.obtain(
                        SystemClock.uptimeMillis(),
                        SystemClock.uptimeMillis() + 100,
                        MotionEvent.ACTION_UP,
                        0f,
                        0f,
                        0
                    )
                )
            }

            override fun onDrawerOpened(drawerView: View) {
                binding.drawerLayout.setDrawerLockMode(DrawerLayout.LOCK_MODE_UNLOCKED)
                binding.inGameMenu.reload()
                binding.inGameMenu.focusFirst()
                binding.surfaceInputOverlay.isClickable = false
                binding.surfaceInputOverlay.isFocusable = false
                binding.surfaceInputOverlay.isFocusableInTouchMode = false
            }

            override fun onDrawerClosed(drawerView: View) {
                binding.drawerLayout.setDrawerLockMode(EmulationMenuSettings.drawerLockMode)
                binding.surfaceInputOverlay.isClickable = true
                binding.surfaceInputOverlay.isFocusable = true
                binding.surfaceInputOverlay.isFocusableInTouchMode = true
                binding.surfaceInputOverlay.requestFocus()
                binding.inGameMenu.closed()
            }

            override fun onDrawerStateChanged(newState: Int) {
                // No op
            }
        })
        binding.drawerLayout.setScrimColor(0x66000000)
        val cover = Covers.of(game)
        binding.inGameMenu.apply {
            setup(game.title, cover, ::playingFor, ::menuHome)
            onAskStop = { emulationState.pause() }
            onKeepPlaying = { emulationState.unpause() }
            onStop = { EmulationLifecycleUtil.closeGame() }
        }

        requireActivity().onBackPressedDispatcher.addCallback(
            viewLifecycleOwner,
            object : OnBackPressedCallback(true) {
                override fun handleOnBackPressed() {
                    if (!emulationViewModel.emulationStarted.value) {
                        return
                    }

                    if (binding.drawerLayout.isOpen) {
                        if (!binding.inGameMenu.back()) binding.drawerLayout.close()
                    } else {
                        binding.drawerLayout.open()
                    }
                }
            }
        )

        binding.loadingImage.art = cover
        binding.loadingImage.progress = 0f
        binding.loadingTitle.text = game.title

        viewLifecycleOwner.lifecycleScope.apply {
            launch {
                repeatOnLifecycle(Lifecycle.State.CREATED) {
                    emulationViewModel.shaderProgress.collectLatest {
                        if (it > 0 && it != emulationViewModel.totalShaders.value) {
                            binding.loadingProgressIndicator.isIndeterminate = false
                            binding.loadingProgressText.visibility = View.VISIBLE
                            binding.loadingProgressText.text = String.format(
                                "%d/%d",
                                emulationViewModel.shaderProgress.value,
                                emulationViewModel.totalShaders.value
                            )

                            if (it < binding.loadingProgressIndicator.max) {
                                binding.loadingProgressIndicator.progress = it
                            }
                            binding.loadingImage.progress =
                                it.toFloat() / emulationViewModel.totalShaders.value.coerceAtLeast(1)
                        }

                        if (it == emulationViewModel.totalShaders.value) {
                            binding.loadingText.setText(R.string.loading)
                            binding.loadingProgressIndicator.isIndeterminate = true
                            binding.loadingProgressText.visibility = View.GONE
                            binding.loadingImage.progress = 1f
                        }
                    }
                }
            }
            launch {
                repeatOnLifecycle(Lifecycle.State.CREATED) {
                    emulationViewModel.totalShaders.collectLatest {
                        binding.loadingProgressIndicator.max = it
                    }
                }
            }
            launch {
                repeatOnLifecycle(Lifecycle.State.CREATED) {
                    emulationViewModel.shaderMessage.collectLatest {
                        if (it != "") {
                            binding.loadingText.text = it
                        }
                    }
                }
            }
            launch {
                repeatOnLifecycle(Lifecycle.State.CREATED) {
                    emulationViewModel.emulationStarted.collectLatest { started ->
                        if (started) {
                            ViewUtils.hideView(binding.loadingIndicator)
                            ViewUtils.showView(binding.surfaceInputOverlay)
                            binding.inGameMenu.reload()
                            binding.drawerLayout.setDrawerLockMode(
                                EmulationMenuSettings.drawerLockMode
                            )
                        }
                    }
                }
            }
        }

        setInsets()
    }

    fun isDrawerOpen(): Boolean = binding.drawerLayout.isOpen

    private fun togglePause() {
        if (emulationState.isPaused) {
            emulationState.unpause()
        } else {
            emulationState.pause()
        }
    }

    override fun onResume() {
        super.onResume()
        if (!::emulationState.isInitialized) return
        if (NativeLibrary.isRunning()) {
            emulationState.unpause()

            // If the overlay is enabled, we need to update the position if changed
            val position = activeSettings.get(IntSetting.PERFORMANCE_OVERLAY_POSITION)
            updateStatsPosition(position)

            binding.inGameMenu.reload()
            return
        }

        if (DirectoryInitialization.areCitraDirectoriesReady()) {
            emulationState.run(emulationActivity.isActivityRecreated)
        } else {
            setupCitraDirectoriesThenStartEmulation()
        }
    }

    override fun onPause() {
        if (NativeLibrary.isRunning()) {
            emulationState.pause()
        }
        super.onPause()
    }

    override fun onDestroyView() {
        perfStatsUpdater?.let { perfStatsUpdateHandler.removeCallbacks(it) }
        perfStatsUpdater = null
        super.onDestroyView()
    }

    override fun onDetach() {
        if (!isRemoving) {
            NativeLibrary.clearEmulationActivity()
        }
        super.onDetach()
    }

    override fun onDestroy() {
        if (::emulationState.isInitialized && requireActivity().isFinishing) {
            emulationState.stop()
        }
        EmulationLifecycleUtil.removeHook(onPause)
        EmulationLifecycleUtil.removeHook(onShutdown)
        if (gameFd != null) {
            ParcelFileDescriptor.adoptFd(gameFd!!).close()
            gameFd = null
        }
        super.onDestroy()
    }

    private fun setupCitraDirectoriesThenStartEmulation() {
        val directoryInitializationState = DirectoryInitialization.start()
        if (directoryInitializationState ===
            DirectoryInitializationState.CITRA_DIRECTORIES_INITIALIZED
        ) {
            emulationState.run(emulationActivity.isActivityRecreated)
        } else if (directoryInitializationState ===
            DirectoryInitializationState.EXTERNAL_STORAGE_PERMISSION_NEEDED
        ) {
            Toast.makeText(context, R.string.write_permission_needed, Toast.LENGTH_SHORT)
                .show()
        } else if (directoryInitializationState ===
            DirectoryInitializationState.CANT_FIND_EXTERNAL_STORAGE
        ) {
            Toast.makeText(
                context,
                R.string.external_storage_not_mounted,
                Toast.LENGTH_SHORT
            ).show()
        }
    }

    // ---- O menu dentro do jogo ----

    private fun item(
        icon: Int,
        name: Int,
        value: CharSequence? = null,
        checked: Boolean? = null,
        enabled: Boolean = true,
        run: () -> Unit
    ) = GameMenu.Entry(icon, getString(name), value, checked = checked, enabled = enabled, run = run)

    private fun page(icon: Int, name: Int, value: CharSequence? = null, build: () -> List<GameMenu.Entry?>) =
        GameMenu.Entry(icon, getString(name), value, page = true) {
            binding.inGameMenu.open(getString(name), build)
        }

    private fun choice(name: CharSequence, on: Boolean, enabled: Boolean = true, run: () -> Unit) =
        GameMenu.Entry(0, name, checked = on, radio = true, enabled = enabled, run = run)

    private fun playingFor(): String {
        val since = emulationViewModel.startedAt
        val minutes = if (since == 0L) 0 else ((SystemClock.elapsedRealtime() - since) / 60_000).toInt()
        return when {
            minutes < 1 -> getString(R.string.cashew_just_started)
            minutes < 60 -> getString(R.string.cashew_playing_min, minutes)
            else -> getString(R.string.cashew_playing_hours, minutes / 60, minutes % 60)
        }
    }

    private fun menuHome(): List<GameMenu.Entry?> {
        if (_binding == null || !isAdded) return emptyList()
        val started = emulationViewModel.emulationStarted.value
        val paused = emulationState.isPaused
        return buildList {
            add(
                item(
                    if (paused) R.drawable.pi_play else R.drawable.pi_pause,
                    if (paused) R.string.resume_emulation else R.string.pause_emulation
                ) { togglePause() }
            )
            if (started && NativeLibrary.getSavestateInfo() != null) {
                add(page(R.drawable.pi_save_down, R.string.savestates, build = ::menuStates))
            }
            add(page(R.drawable.pi_display, R.string.cashew_menu_screens, build = ::menuScreens))
            add(page(R.drawable.pi_touch_controls, R.string.cashew_menu_controls, build = ::menuControls))
            add(page(R.drawable.pi_amiibo, R.string.menu_emulation_amiibo, build = ::menuAmiibo))
            add(
                item(R.drawable.pi_star, R.string.cheats) {
                    val action = EmulationNavigationDirections
                        .actionGlobalCheatsActivity(NativeLibrary.getRunningTitleId())
                    binding.root.findNavController().navigate(action)
                }
            )
            add(null)
            add(page(R.drawable.pi_settings, R.string.cashew_menu_settings, build = ::menuSettings))
            add(item(R.drawable.pi_users, R.string.multiplayer) { emulationActivity.displayMultiplayerDialog() })
            add(
                item(R.drawable.pi_log, R.string.share_log) {
                    LogShare.share(requireContext(), current = true)
                }
            )
        }
    }

    private fun menuSettings(): List<GameMenu.Entry?> = buildList {
        val titleId = NativeLibrary.getRunningTitleId()
        if (titleId != 0L) {
            add(
                item(R.drawable.pi_game, R.string.cashew_menu_game_settings, game.title) {
                    SettingsActivity.launch(
                        requireContext(),
                        SettingsFile.FILE_NAME_CONFIG,
                        String.format("%016X", titleId),
                        game.title
                    )
                }
            )
        }
        add(
            item(R.drawable.pi_settings, R.string.cashew_menu_all_settings) {
                SettingsActivity.launch(requireContext(), SettingsFile.FILE_NAME_CONFIG, null, null)
            }
        )
        add(
            item(
                R.drawable.pi_gauge,
                R.string.cashew_counter,
                checked = activeSettings.get(BooleanSetting.PERF_OVERLAY_ENABLE)
            ) {
                activeSettings.setByCurrentState(
                    BooleanSetting.PERF_OVERLAY_ENABLE,
                    !activeSettings.get(BooleanSetting.PERF_OVERLAY_ENABLE)
                )
                SettingsFile.saveSetting(BooleanSetting.PERF_OVERLAY_ENABLE, activeSettings)
                updateShowPerformanceOverlay()
            }
        )
        val unlocked = EmulationMenuSettings.drawerLockMode == DrawerLayout.LOCK_MODE_UNLOCKED
        add(
            item(R.drawable.pi_menu, R.string.cashew_lock_menu, checked = unlocked) {
                EmulationMenuSettings.drawerLockMode = if (unlocked) {
                    DrawerLayout.LOCK_MODE_LOCKED_CLOSED
                } else {
                    DrawerLayout.LOCK_MODE_UNLOCKED
                }
            }
        )
    }

    private fun menuStates(): List<GameMenu.Entry?> = listOf(
        page(R.drawable.pi_save_down, R.string.emulation_save_state) { menuSlots(true) },
        page(R.drawable.pi_save_up, R.string.emulation_load_state) { menuSlots(false) }
    )

    private fun menuSlots(isSaving: Boolean): List<GameMenu.Entry?> {
        val saved = NativeLibrary.getSavestateInfo()?.associateBy { it.slot } ?: emptyMap()
        return (0 until NativeLibrary.SAVESTATE_SLOT_COUNT).map { slot ->
            val state = saved[slot]
            val name = if (slot == NativeLibrary.QUICKSAVE_SLOT) {
                getString(R.string.cashew_slot_quick)
            } else {
                getString(R.string.cashew_slot, slot)
            }
            val time = state?.time?.let {
                DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT).format(it)
            } ?: getString(R.string.cashew_slot_empty)
            GameMenu.Entry(0, name, time, enabled = isSaving || state != null) {
                if (isSaving) {
                    NativeLibrary.saveState(slot)
                    Toast.makeText(context, getString(R.string.saving), Toast.LENGTH_SHORT).show()
                } else {
                    NativeLibrary.loadState(slot)
                    binding.drawerLayout.close()
                    Toast.makeText(context, getString(R.string.loading), Toast.LENGTH_SHORT).show()
                }
            }
        }
    }

    private fun menuScreens(): List<GameMenu.Entry?> = buildList {
        val portrait = CitraApplication.appContext.resources.configuration.orientation ==
            Configuration.ORIENTATION_PORTRAIT
        if (portrait) {
            val now = activeSettings.get(IntSetting.PORTRAIT_SCREEN_LAYOUT)
            val layouts = listOf(
                PortraitScreenLayout.TOP_FULL_WIDTH.int to R.string.emulation_portrait_layout_top_full,
                PortraitScreenLayout.ORIGINAL.int to R.string.emulation_screen_layout_original,
                PortraitScreenLayout.CUSTOM_PORTRAIT_LAYOUT.int to R.string.emulation_screen_layout_custom
            )
            val selected = if (layouts.any { it.first == now }) now else layouts[0].first
            layouts.forEach { (id, name) ->
                add(
                    choice(getString(name), id == selected) {
                        if (id == PortraitScreenLayout.CUSTOM_PORTRAIT_LAYOUT.int) customLayoutHint()
                        screenAdjustmentUtil.changePortraitOrientation(id)
                    }
                )
            }
        } else {
            val now = activeSettings.get(IntSetting.SCREEN_LAYOUT)
            val layouts = listOf(
                ScreenLayout.LARGE_SCREEN.int to R.string.emulation_screen_layout_largescreen,
                ScreenLayout.SINGLE_SCREEN.int to R.string.emulation_screen_layout_single,
                ScreenLayout.SIDE_SCREEN.int to R.string.emulation_screen_layout_sidebyside,
                ScreenLayout.HYBRID_SCREEN.int to R.string.emulation_screen_layout_hybrid,
                ScreenLayout.ORIGINAL.int to R.string.emulation_screen_layout_original,
                ScreenLayout.CUSTOM_LAYOUT.int to R.string.emulation_screen_layout_custom
            )
            val selected = if (layouts.any { it.first == now }) now else layouts[0].first
            layouts.forEach { (id, name) ->
                add(
                    choice(getString(name), id == selected) {
                        if (id == ScreenLayout.CUSTOM_LAYOUT.int) customLayoutHint()
                        screenAdjustmentUtil.changeScreenOrientation(id)
                    }
                )
            }
        }
        add(null)
        add(item(R.drawable.pi_copies, R.string.cashew_panel_toggle) { NativeLibrary.cashewTogglePanel() })
        add(item(R.drawable.pi_swap_on, R.string.emulation_swap_screens) { screenAdjustmentUtil.swapScreen() })
        add(
            item(R.drawable.pi_screen_rotate, R.string.emulation_rotate_upright) {
                screenAdjustmentUtil.toggleScreenUpright()
            }
        )
        if (emulationActivity.secondaryDisplayManager.availableDisplays.isNotEmpty()) {
            add(
                page(
                    R.drawable.pi_external,
                    R.string.emulation_secondary_display_management,
                    build = ::menuSecondary
                )
            )
        }
    }

    private fun customLayoutHint() =
        Toast.makeText(requireContext(), R.string.emulation_adjust_custom_layout, Toast.LENGTH_LONG).show()

    private fun menuSecondary(): List<GameMenu.Entry?> = buildList {
        val manager = emulationActivity.secondaryDisplayManager
        val now = activeSettings.get(IntSetting.SECONDARY_DISPLAY_LAYOUT)
        val on = now != SecondaryDisplayLayout.NONE.int &&
            activeSettings.get(BooleanSetting.ENABLE_SECONDARY_DISPLAY)
        if (!on) activeSettings.setByCurrentState(BooleanSetting.ENABLE_SECONDARY_DISPLAY, false)
        add(
            item(R.drawable.pi_external, R.string.emulation_secondary_display_enable, checked = on) {
                if (on) {
                    screenAdjustmentUtil.disableSecondaryDisplay()
                } else {
                    screenAdjustmentUtil.enableSecondaryDisplay(now)
                }
                manager.updateDisplay()
            }
        )
        add(null)
        val layouts = listOf(
            SecondaryDisplayLayout.REVERSE_PRIMARY.int to R.string.emulation_secondary_display_opposite,
            SecondaryDisplayLayout.TOP_SCREEN.int to R.string.emulation_top_screen,
            SecondaryDisplayLayout.BOTTOM_SCREEN.int to R.string.emulation_bottom_screen,
            SecondaryDisplayLayout.SIDE_BY_SIDE.int to R.string.emulation_screen_layout_sidebyside,
            SecondaryDisplayLayout.ORIGINAL.int to R.string.emulation_screen_layout_original,
            SecondaryDisplayLayout.HYBRID.int to R.string.emulation_screen_layout_hybrid,
            SecondaryDisplayLayout.LARGE_SCREEN.int to R.string.emulation_screen_layout_largescreen
        )
        val selected = if (now == SecondaryDisplayLayout.NONE.int) layouts[0].first else now
        layouts.forEach { (id, name) ->
            add(choice(getString(name), id == selected, on) { screenAdjustmentUtil.changeSecondaryOrientation(id) })
        }
        val displays = manager.availableDisplays
        if (on && displays.size > 1) {
            add(null)
            displays.forEach { d ->
                add(
                    choice("${d.displayId} · ${d.name}", d.displayId == manager.currentDisplayId) {
                        manager.preferredDisplayId = d.displayId
                        manager.updateDisplay()
                    }
                )
            }
        }
    }

    private fun menuAmiibo(): List<GameMenu.Entry?> = listOf(
        item(R.drawable.pi_amiibo, R.string.menu_emulation_amiibo_load) {
            emulationActivity.openAmiiboFileLauncher.launch(false)
        },
        item(R.drawable.pi_trash, R.string.menu_emulation_amiibo_remove) { NativeLibrary.removeAmiibo() }
    )

    private fun menuControls(): List<GameMenu.Entry?> = listOf(
        item(
            R.drawable.pi_touch_controls,
            R.string.emulation_show_controller_overlay,
            checked = EmulationMenuSettings.showOverlay
        ) {
            EmulationMenuSettings.showOverlay = !EmulationMenuSettings.showOverlay
            binding.surfaceInputOverlay.refreshControls()
        },
        item(
            R.drawable.pi_haptics,
            R.string.emulation_haptic_feedback,
            checked = EmulationMenuSettings.hapticFeedback
        ) { EmulationMenuSettings.hapticFeedback = !EmulationMenuSettings.hapticFeedback },
        null,
        item(R.drawable.pi_edit, R.string.emulation_edit_layout) {
            editControlsPlacement()
            binding.drawerLayout.close()
        },
        item(R.drawable.pi_buttons, R.string.emulation_toggle_controls) { showToggleControlsDialog() },
        page(R.drawable.pi_resize, R.string.emulation_control_scale, build = ::menuScales),
        item(R.drawable.pi_eye, R.string.emulation_control_opacity) { showAdjustOpacityDialog() },
        null,
        item(R.drawable.pi_motion, R.string.emulation_button_sliding) { showButtonSlidingMenu() },
        item(
            R.drawable.pi_controller,
            R.string.emulation_control_joystick_rel_center,
            checked = EmulationMenuSettings.joystickRelCenter
        ) { EmulationMenuSettings.joystickRelCenter = !EmulationMenuSettings.joystickRelCenter },
        item(
            R.drawable.pi_buttons,
            R.string.emulation_control_dpad_slide_enable,
            checked = EmulationMenuSettings.dpadSlide
        ) { EmulationMenuSettings.dpadSlide = !EmulationMenuSettings.dpadSlide },
        null,
        item(R.drawable.pi_undo, R.string.emulation_touch_overlay_reset) { showResetOverlayDialog() }
    )

    private fun menuScales(): List<GameMenu.Entry?> = buildList {
        fun one(name: Int, target: String) = add(item(0, name) { showAdjustScaleDialog(target) })
        one(R.string.emulation_control_scale_global, "controlScale")
        add(item(0, R.string.emulation_control_scale_reset_all) { resetAllScales() })
        add(null)
        listOf(
            R.string.button_a to NativeLibrary.ButtonType.BUTTON_A,
            R.string.button_b to NativeLibrary.ButtonType.BUTTON_B,
            R.string.button_x to NativeLibrary.ButtonType.BUTTON_X,
            R.string.button_y to NativeLibrary.ButtonType.BUTTON_Y,
            R.string.button_l to NativeLibrary.ButtonType.TRIGGER_L,
            R.string.button_r to NativeLibrary.ButtonType.TRIGGER_R,
            R.string.button_zl to NativeLibrary.ButtonType.BUTTON_ZL,
            R.string.button_zr to NativeLibrary.ButtonType.BUTTON_ZR,
            R.string.button_start to NativeLibrary.ButtonType.BUTTON_START,
            R.string.button_select to NativeLibrary.ButtonType.BUTTON_SELECT,
            R.string.controller_dpad to NativeLibrary.ButtonType.DPAD,
            R.string.controller_circlepad to NativeLibrary.ButtonType.STICK_LEFT,
            R.string.controller_c to NativeLibrary.ButtonType.STICK_C,
            R.string.button_home to NativeLibrary.ButtonType.BUTTON_HOME,
            R.string.button_swap to NativeLibrary.ButtonType.BUTTON_SWAP,
            R.string.button_turbo to NativeLibrary.ButtonType.BUTTON_TURBO,
            R.string.button_combo to Hotkey.COMBO_BUTTON.button
        ).forEach { (name, button) -> one(name, "controlScale-$button") }
    }

    private fun displaySavestateWarning() {
        if (preferences.getBoolean("savestateWarningShown", false)) {
            return
        }

        val dialogCheckboxBinding = DialogCheckboxBinding.inflate(layoutInflater)
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.savestates)
            .setMessage(R.string.savestate_warning_message)
            .setView(dialogCheckboxBinding.root)
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                preferences.edit()
                    .putBoolean("savestateWarningShown", dialogCheckboxBinding.checkBox.isChecked)
                    .apply()
            }
            .show()
    }

    private fun showButtonSlidingMenu() {
        val editor = preferences.edit()

        val buttonSlidingModes = mutableListOf<String>()
        buttonSlidingModes.add(getString(R.string.emulation_button_sliding_disabled))
        buttonSlidingModes.add(getString(R.string.emulation_button_sliding_enabled))
        buttonSlidingModes.add(getString(R.string.emulation_button_sliding_alternative))

        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.emulation_button_sliding)
            .setSingleChoiceItems(
                buttonSlidingModes.toTypedArray(),
                EmulationMenuSettings.buttonSlide
            ) { _: DialogInterface?, which: Int ->
                EmulationMenuSettings.buttonSlide = which
            }
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                editor.apply()
            }
            .show()
    }

    private fun editControlsPlacement() {
        if (binding.surfaceInputOverlay.isInEditMode) {
            binding.doneControlConfig.visibility = View.GONE
            binding.surfaceInputOverlay.setIsInEditMode(false)
        } else {
            binding.doneControlConfig.visibility = View.VISIBLE
            binding.surfaceInputOverlay.setIsInEditMode(true)
        }
    }

    private fun showToggleControlsDialog() {
        val editor = preferences.edit()
        val enabledButtons = BooleanArray(17)
        enabledButtons.forEachIndexed { i: Int, _: Boolean ->
            // Buttons that are disabled by default
            var defaultValue = true
            when (i) {
                // TODO: Remove these magic numbers
                6, 7, 12, 13, 14, 15, 16 -> defaultValue = false
            }
            enabledButtons[i] = preferences.getBoolean("buttonToggle$i", defaultValue)
        }

        val dialog = MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.emulation_toggle_controls)
            .setMultiChoiceItems(
                R.array.n3dsButtons,
                enabledButtons
            ) { _: DialogInterface?, indexSelected: Int, isChecked: Boolean ->
                editor.putBoolean("buttonToggle$indexSelected", isChecked)
            }
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                editor.apply()
                binding.surfaceInputOverlay.refreshControls()
            }
            .show()

        // Band-aid fix for strange dialog flickering issue
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val displayMetrics = requireActivity().windowManager.currentWindowMetrics
            val displayHeight = displayMetrics.bounds.height()
            // The layout visually breaks if we try to set the height directly rather than like this.
            // Why? Fuck you, that's why!
            val newAttributes = dialog.window?.attributes
            newAttributes?.height = (displayHeight * 0.85f).toInt()
            dialog.window?.attributes = newAttributes
        }
    }

    private fun showAdjustScaleDialog(target: String) {
        val sliderBinding = DialogSliderBinding.inflate(layoutInflater)

        sliderBinding.apply {
            val sliderStart = 50
            val sliderMin = 0
            val sliderMax = 150
            slider.valueFrom = sliderMin.toFloat()
            slider.valueTo = sliderMax.toFloat()
            slider.value = preferences.getInt(target, sliderStart)
                .toFloat()
                .coerceIn(slider.valueFrom..slider.valueTo)
            @SuppressLint("SetTextI18n")
            textValue.setText((slider.value + sliderStart).toInt().toString())
            textValue.addTextChangedListener(object : TextWatcher {
                override fun afterTextChanged(s: Editable) {
                    val value = s.toString().toIntOrNull()
                    val realValue = value?.minus(sliderStart)
                    if (realValue == null || realValue < sliderMin || realValue > sliderMax) {
                        textInput.error = "Inappropriate Value"
                    } else {
                        textInput.error = null
                        slider.value = realValue.toFloat()
                    }
                }

                override fun beforeTextChanged(p0: CharSequence?, p1: Int, p2: Int, p3: Int) {}
                override fun onTextChanged(p0: CharSequence?, p1: Int, p2: Int, p3: Int) {}
            })
            slider.addOnChangeListener(
                Slider.OnChangeListener {
                        slider: Slider,
                        progress: Float,
                        _: Boolean
                    ->
                    if (textValue.text.toString() !=
                        (slider.value + sliderStart).toInt().toString()
                    ) {
                        textValue.setText((slider.value + sliderStart).toInt().toString())
                        textValue.setSelection(textValue.length())
                        setControlScale(slider.value.toInt(), target)
                    }
                }
            )
            textInput.suffixText = "%"
        }
        val previousProgress = sliderBinding.slider.value.toInt()

        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.emulation_control_scale)
            .setView(sliderBinding.root)
            .setNegativeButton(android.R.string.cancel) { _: DialogInterface?, _: Int ->
                setControlScale(previousProgress, target)
            }
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                setControlScale(sliderBinding.slider.value.toInt(), target)
            }
            .setNeutralButton(R.string.slider_default) { _: DialogInterface?, _: Int ->
                setControlScale(50, target)
            }
            .show()
    }

    private fun showAdjustOpacityDialog() {
        val sliderBinding = DialogSliderBinding.inflate(layoutInflater)

        sliderBinding.apply {
            slider.valueFrom = 0f
            slider.valueTo = 100f
            slider.value = preferences.getInt("controlOpacity", 50).toFloat()
            textValue.setText(slider.value.toInt().toString())

            textValue.addTextChangedListener(object : TextWatcher {
                override fun afterTextChanged(s: Editable) {
                    val value = s.toString().toIntOrNull()
                    if (value == null || value < slider.valueFrom || value > slider.valueTo) {
                        textInput.error = "Inappropriate Value"
                    } else {
                        textInput.error = null
                        slider.value = value.toFloat()
                    }
                }

                override fun beforeTextChanged(p0: CharSequence?, p1: Int, p2: Int, p3: Int) {}
                override fun onTextChanged(p0: CharSequence?, p1: Int, p2: Int, p3: Int) {}
            })

            slider.addOnChangeListener { _: Slider, value: Float, _: Boolean ->

                if (textValue.text.toString() != slider.value.toInt().toString()) {
                    textValue.setText(slider.value.toInt().toString())
                    textValue.setSelection(textValue.length())
                    setControlOpacity(slider.value.toInt())
                }
            }

            textInput.suffixText = "%"
        }
        val previousProgress = sliderBinding.slider.value.toInt()

        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.emulation_control_opacity)
            .setView(sliderBinding.root)
            .setNegativeButton(android.R.string.cancel) { _: DialogInterface?, _: Int ->
                setControlOpacity(previousProgress)
            }
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                setControlOpacity(sliderBinding.slider.value.toInt())
            }
            .setNeutralButton(R.string.slider_default) { _: DialogInterface?, _: Int ->
                setControlOpacity(50)
            }
            .show()
    }

    private fun setControlScale(scale: Int, target: String) {
        preferences.edit()
            .putInt(target, scale)
            .apply()
        binding.surfaceInputOverlay.refreshControls()
    }

    private fun resetScale(target: String) {
        preferences.edit().putInt(
            target,
            50
        ).apply()
    }

    private fun resetAllScales() {
        resetScale("controlScale")
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_A)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_B)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_X)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_Y)
        resetScale("controlScale-" + NativeLibrary.ButtonType.TRIGGER_L)
        resetScale("controlScale-" + NativeLibrary.ButtonType.TRIGGER_R)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_ZL)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_ZR)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_START)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_SELECT)
        resetScale("controlScale-" + NativeLibrary.ButtonType.DPAD)
        resetScale("controlScale-" + NativeLibrary.ButtonType.STICK_LEFT)
        resetScale("controlScale-" + NativeLibrary.ButtonType.STICK_C)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_HOME)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_SWAP)
        resetScale("controlScale-" + NativeLibrary.ButtonType.BUTTON_TURBO)
        resetScale("controlScale-" + Hotkey.COMBO_BUTTON.button)
        binding.surfaceInputOverlay.refreshControls()
    }

    private fun setControlOpacity(opacity: Int) {
        preferences.edit()
            .putInt("controlOpacity", opacity)
            .apply()
        binding.surfaceInputOverlay.refreshControls()
    }

    private fun showResetOverlayDialog() {
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(getString(R.string.emulation_touch_overlay_reset))
            .setPositiveButton(android.R.string.ok) { _: DialogInterface?, _: Int ->
                resetInputOverlay()
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun resetInputOverlay() {
        resetAllScales()
        preferences.edit()
            .putInt("controlOpacity", 50)
            .apply()

        val editor = preferences.edit()
        // TODO: This code sucks balls. We need to do this differently. -OS
        for (i in 0 until 17) {
            var defaultValue = true
            when (i) {
                6, 7, 12, 13, 14, 15, 16 -> defaultValue = false
            }
            editor.putBoolean("buttonToggle$i", defaultValue)
        }
        editor.apply()

        binding.surfaceInputOverlay.resetButtonPlacement()
    }

    fun updateShowPerformanceOverlay() {
        if (perfStatsUpdater != null) {
            perfStatsUpdateHandler.removeCallbacks(perfStatsUpdater!!)
        }

        if (activeSettings.get(BooleanSetting.PERF_OVERLAY_ENABLE)) {
            @Suppress("UnusedVariable")
            val systemFps = 0
            val fps = 1
            val speed = 2
            val frametime = 3
            val timeSvc = 4
            val timeIpc = 5
            val timeGpu = 6
            val timeSwap = 7
            val timeRem = 8
            perfStatsUpdater = Runnable {
                val sb = StringBuilder()
                val perfStats = NativeLibrary.getPerfStats()
                val dividerString = "\u00A0\u2502 "
                if (perfStats[fps] > 0) {
                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_FPS)) {
                        sb.append(String.format("FPS:\u00A0%d", (perfStats[fps] + 0.5).toInt()))
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_FRAMETIME)) {
                        if (sb.isNotEmpty()) sb.append(dividerString)
                        sb.append(
                            String.format(
                                "Frame:\u00A0%.1fms (GPU: [CMD:\u00A0%.1fms SWP:\u00A0%.1fms] IPC:\u00A0%.1fms SVC:\u00A0%.1fms Rem:\u00A0%.1fms)",
                                (perfStats[frametime] * 1000.0f).toFloat(),
                                (perfStats[timeGpu] * 1000.0f).toFloat(),
                                (perfStats[timeSwap] * 1000.0f).toFloat(),
                                (perfStats[timeIpc] * 1000.0f).toFloat(),
                                (perfStats[timeSvc] * 1000.0f).toFloat(),
                                (perfStats[timeRem] * 1000.0f).toFloat()
                            )
                        )
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_SPEED)) {
                        if (sb.isNotEmpty()) sb.append(dividerString)
                        sb.append(
                            String.format(
                                "Speed:\u00A0%d%%",
                                (perfStats[speed] * 100.0 + 0.5).toInt()
                            )
                        )
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_APP_RAM_USAGE)) {
                        if (sb.isNotEmpty()) sb.append(dividerString)
                        val appRamUsage =
                            File("/proc/self/statm").readLines()[0].split(' ')[1].toLong() * 4096 /
                                1000000
                        sb.append("Process\u00A0RAM:\u00A0$appRamUsage\u00A0MB")
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_AVAILABLE_RAM)) {
                        if (sb.isNotEmpty()) sb.append(dividerString)
                        context?.let { ctx ->
                            val activityManager =
                                ctx.getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
                            val memInfo = ActivityManager.MemoryInfo()
                            activityManager.getMemoryInfo(memInfo)
                            val megabyteBytes = 1048576L
                            val availableRam = memInfo.availMem / megabyteBytes
                            sb.append("Available\u00A0RAM:\u00A0$availableRam\u00A0MB")
                        }
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_SHOW_BATTERY_TEMP)) {
                        if (sb.isNotEmpty()) sb.append(dividerString)
                        val batteryTemp = getBatteryTemperature()
                        val tempF = celsiusToFahrenheit(batteryTemp)
                        sb.append(String.format("%.1f°C/%.1f°F", batteryTemp, tempF))
                    }

                    if (activeSettings.get(BooleanSetting.PERF_OVERLAY_BACKGROUND)) {
                        binding.performanceOverlayShowText.setBackgroundResource(
                            R.color.citra_transparent_black
                        )
                    } else {
                        binding.performanceOverlayShowText.setBackgroundResource(0)
                    }

                    binding.performanceOverlayShowText.text = sb.toString()
                }
                perfStatsUpdateHandler.postDelayed(perfStatsUpdater!!, 1000)
            }
            perfStatsUpdateHandler.post(perfStatsUpdater!!)
            binding.performanceOverlayShowText.visibility = View.VISIBLE
        } else {
            binding.performanceOverlayShowText.visibility = View.GONE
        }
    }

    private fun updateStatsPosition(position: Int) {
        val params =
            binding.performanceOverlayShowText.layoutParams as CoordinatorLayout.LayoutParams
        val padding = (20 * resources.displayMetrics.density).toInt() // 20dp
        params.setMargins(padding, 0, padding, 0)

        when (position) {
            0 -> {
                params.gravity = (Gravity.TOP or Gravity.START)
            }

            1 -> {
                params.gravity = (Gravity.TOP or Gravity.CENTER_HORIZONTAL)
            }

            2 -> {
                params.gravity = (Gravity.TOP or Gravity.END)
            }

            3 -> {
                params.gravity = (Gravity.BOTTOM or Gravity.START)
            }

            4 -> {
                params.gravity = (Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL)
            }

            5 -> {
                params.gravity = (Gravity.BOTTOM or Gravity.END)
            }
        }

        binding.performanceOverlayShowText.layoutParams = params
    }

    private fun getBatteryTemperature(): Float {
        try {
            val batteryIntent =
                requireContext().registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
            // Temperature in tenths of a degree Celsius
            val temperature = batteryIntent?.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0) ?: 0
            // Convert to degrees Celsius
            return temperature / 10.0f
        } catch (e: Exception) {
            return 0.0f
        }
    }

    private fun celsiusToFahrenheit(celsius: Float): Float = (celsius * 9 / 5) + 32

    override fun surfaceCreated(holder: SurfaceHolder) {
        // We purposely don't do anything here.
        // All work is done in surfaceChanged, which we are guaranteed to get even for surface creation.
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        Log.debug("[EmulationFragment] Surface changed. Resolution: " + width + "x" + height)
        emulationState.newSurface(holder.surface)
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        emulationState.clearSurface()
    }

    private val applyCutoutInsets: (View, WindowInsetsCompat) -> WindowInsetsCompat = {
            v,
            windowInsets
        ->
        val cutout = windowInsets.displayCutout
        val mlp = v.layoutParams as ViewGroup.MarginLayoutParams?
        mlp?.setMargins(
            cutout?.safeInsetLeft ?: 0,
            cutout?.safeInsetTop ?: 0,
            cutout?.safeInsetRight ?: 0,
            cutout?.safeInsetBottom ?: 0
        )
        windowInsets
    }

    private fun setInsets() {
        if (!activeSettings.get(BooleanSetting.EXPAND_TO_CUTOUT_AREA)) {
            ViewCompat.setOnApplyWindowInsetsListener(binding.surfaceEmulation, applyCutoutInsets)
        }
        ViewCompat.setOnApplyWindowInsetsListener(binding.surfaceInputOverlay, applyCutoutInsets)
        ViewCompat.setOnApplyWindowInsetsListener(
            binding.performanceOverlayShowText,
            applyCutoutInsets
        )
        ViewCompat.setOnApplyWindowInsetsListener(binding.inGameMenu, applyCutoutInsets)
    }

    private class EmulationState(private val gamePath: String) {
        private var state: State
        private var surface: Surface? = null

        init {
            // Starting state is stopped.
            state = State.STOPPED
        }

        @get:Synchronized
        val isStopped: Boolean
            get() = state == State.STOPPED

        @get:Synchronized
        val isPaused: Boolean
            // Getters for the current state
            get() = state == State.PAUSED

        @get:Synchronized
        val isRunning: Boolean
            get() = state == State.RUNNING

        @Synchronized
        fun stop() {
            if (state == State.STOPPED || !NativeLibrary.isRunning()) {
                Log.warning("[EmulationFragment] Stop called while already stopped.")
            } else {
                Log.debug("[EmulationFragment] Stopping emulation.")
            }
            state = State.STOPPED
            NativeLibrary.stopEmulation()
            EmulationActivity.processGame = null
        }

        // State changing methods
        @Synchronized
        fun pause() {
            if (state != State.PAUSED) {
                state = State.PAUSED
                Log.debug("[EmulationFragment] Pausing emulation.")

                NativeLibrary.pauseEmulation()
                NativeLibrary.playTimeManagerStop()
            } else {
                Log.warning("[EmulationFragment] Pause called while already paused.")
            }
        }

        @Synchronized
        fun unpause() {
            if (state != State.RUNNING) {
                state = State.RUNNING
                Log.debug("[EmulationFragment] Unpausing emulation.")

                NativeLibrary.unPauseEmulation()
                NativeLibrary.playTimeManagerStart(NativeLibrary.playTimeManagerGetCurrentTitleId())
            } else {
                Log.warning("[EmulationFragment] Unpause called while already running.")
            }
        }

        @Synchronized
        fun run(isActivityRecreated: Boolean) {
            if (isActivityRecreated) {
                if (NativeLibrary.isRunning()) {
                    state = State.PAUSED
                }
            } else {
                Log.debug("[EmulationFragment] activity resumed or fresh start")
            }

            // If the surface is set, run now. Otherwise, wait for it to get set.
            if (surface != null) {
                runWithValidSurface()
            }
        }

        // Surface callbacks
        @Synchronized
        fun newSurface(surface: Surface?) {
            this.surface = surface
            if (this.surface != null) {
                runWithValidSurface()
            }
        }

        @Synchronized
        fun clearSurface() {
            if (surface == null) {
                Log.warning("[EmulationFragment] clearSurface called, but surface already null.")
            } else {
                surface = null
                Log.debug("[EmulationFragment] Surface destroyed.")
                when (state) {
                    State.RUNNING -> {
                        NativeLibrary.surfaceDestroyed()
                        state = State.PAUSED
                    }

                    State.PAUSED -> {
                        NativeLibrary.surfaceDestroyed()
                        Log.warning("[EmulationFragment] Surface cleared while emulation paused.")
                    }

                    else -> {
                        Log.warning("[EmulationFragment] Surface cleared while emulation stopped.")
                    }
                }
            }
        }

        private fun runWithValidSurface() {
            NativeLibrary.surfaceChanged(surface!!)
            when (state) {
                State.STOPPED -> {
                    TurboHelper.setTurboEnabled(false, false)
                    Thread({
                        Log.debug("[EmulationFragment] Starting emulation thread.")
                        NativeLibrary.run(gamePath)
                    }, "NativeEmulation").start()
                }

                State.PAUSED -> {
                    Log.debug(
                        "[EmulationFragment] Surface restored while paused. Waiting for resume.."
                    )
                    unpause()
                }

                else -> {
                    Log.debug("[EmulationFragment] Bug, run called while already running.")
                }
            }
            state = State.RUNNING
        }

        private enum class State {
            STOPPED,
            RUNNING,
            PAUSED
        }
    }

    companion object {
        private val perfStatsUpdateHandler = Handler(Looper.myLooper()!!)
    }
}
