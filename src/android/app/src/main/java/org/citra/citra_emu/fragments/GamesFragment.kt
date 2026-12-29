// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.fragments

import android.annotation.SuppressLint
import android.content.SharedPreferences
import android.os.Bundle
import android.view.Gravity
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputMethodManager
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.LinearLayout
import androidx.activity.OnBackPressedCallback
import androidx.core.content.edit
import androidx.core.view.isVisible
import androidx.core.view.updatePadding
import androidx.core.widget.doOnTextChanged
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.lifecycleScope
import androidx.lifecycle.repeatOnLifecycle
import androidx.navigation.fragment.findNavController
import androidx.preference.PreferenceManager
import androidx.recyclerview.widget.ConcatAdapter
import androidx.recyclerview.widget.GridLayoutManager
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.PagerSnapHelper
import androidx.recyclerview.widget.RecyclerView
import androidx.swiperefreshlayout.widget.SwipeRefreshLayout
import com.google.android.material.transition.MaterialFadeThrough
import info.debatty.java.stringsimilarity.Jaccard
import info.debatty.java.stringsimilarity.JaroWinkler
import java.util.Locale
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch
import org.citra.citra_emu.BuildConfig
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.features.settings.model.BooleanSetting
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.IntSetting
import org.citra.citra_emu.features.updatechecker.UpdateChecker
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.ui.cashew.CoverAdapter
import org.citra.citra_emu.ui.cashew.GameActions
import org.citra.citra_emu.ui.cashew.HomeParts
import org.citra.citra_emu.ui.cashew.HomeTools
import org.citra.citra_emu.ui.cashew.LibraryFilter
import org.citra.citra_emu.ui.cashew.LibrarySort
import org.citra.citra_emu.ui.cashew.LibraryView
import org.citra.citra_emu.ui.cashew.Sheets
import org.citra.citra_emu.ui.cashew.Ui
import org.citra.citra_emu.utils.BuildUtil
import org.citra.citra_emu.viewmodel.GamesViewModel
import org.citra.citra_emu.viewmodel.HomeViewModel

/** Início, coleção e central compartilham a lista. Ajustes abre sua própria tela. */
class GamesFragment : Fragment() {
    private val gamesViewModel: GamesViewModel by activityViewModels()
    private val homeViewModel: HomeViewModel by activityViewModels()
    private val actions = GameActions(this)
    private val tools = HomeTools(this)

    private lateinit var ui: Ui
    private lateinit var parts: HomeParts
    private lateinit var top: LinearLayout
    private lateinit var findBar: LinearLayout
    private lateinit var findText: EditText
    private lateinit var dock: LinearLayout
    private lateinit var list: RecyclerView
    private lateinit var refresh: SwipeRefreshLayout
    private lateinit var covers: CoverAdapter
    private lateinit var grid: GridLayoutManager
    private val header = HeaderAdapter()

    private var tab = HOME
    private var find = ""
    private var filter = LibraryFilter.ALL

    private val preferences: SharedPreferences
        get() = PreferenceManager.getDefaultSharedPreferences(CitraApplication.appContext)

    private var libraryView: LibraryView
        get() = preferences.getString(PREF_VIEW, null).let { k ->
            LibraryView.entries.firstOrNull { it.key == k } ?: LibraryView.GRID
        }
        set(value) = preferences.edit { putString(PREF_VIEW, value.key) }

    private var librarySort: LibrarySort
        get() = preferences.getString(PREF_SORT, null).let { k ->
            LibrarySort.entries.firstOrNull { it.key == k } ?: LibrarySort.NAME
        }
        set(value) = preferences.edit { putString(PREF_SORT, value.key) }

    private val back = object : OnBackPressedCallback(false) {
        override fun handleOnBackPressed() {
            if (findBar.isVisible) closeFind() else show(HOME)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enterTransition = MaterialFadeThrough()
        filter = LibraryFilter.entries.getOrNull(savedInstanceState?.getInt("filter") ?: 0) ?: filter
        tab = savedInstanceState?.getInt(STATE_TAB) ?: tab
        find = savedInstanceState?.getString(STATE_FIND) ?: find
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putInt("filter", filter.ordinal)
        outState.putInt(STATE_TAB, tab)
        outState.putString(STATE_FIND, find)
    }

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, savedInstanceState: Bundle?): View {
        ui = Ui(requireContext())
        parts = HomeParts(ui, actions)
        header.content = null
        val root = FrameLayout(requireContext())
        root.setBackgroundColor(ui.bg)

        top = ui.column()
        top.addView(title(), ui.fill())
        findBar = findBar()
        top.addView(findBar, ui.fill(6))

        covers = coverAdapter()
        list = RecyclerView(requireContext())
        list.clipToPadding = false
        list.isVerticalScrollBarEnabled = false
        list.itemAnimator = null
        grid = GridLayoutManager(requireContext(), 1)
        grid.spanSizeLookup = object : GridLayoutManager.SpanSizeLookup() {
            override fun getSpanSize(position: Int): Int = if (position == 0) grid.spanCount else 1
        }
        list.layoutManager = grid
        list.adapter = ConcatAdapter(header, covers)

        refresh = SwipeRefreshLayout(requireContext())
        refresh.addView(list, ViewGroup.LayoutParams(Ui.MATCH, Ui.MATCH))
        refresh.setProgressBackgroundColorSchemeColor(ui.primary)
        refresh.setColorSchemeColors(ui.onPrimary)
        refresh.setOnRefreshListener { gamesViewModel.reloadGames(false) }

        val page = ui.column()
        page.addView(top, ui.fill())
        page.addView(refresh, LinearLayout.LayoutParams(Ui.MATCH, 0, 1f))
        root.addView(page)

        dock = parts.dock(
            rail,
            parts.dockCell(R.drawable.cw_home, R.string.cashew_home) { show(HOME) },
            parts.dockCell(R.drawable.pi_view_covers, R.string.cw_collection) { show(LIBRARY) },
            parts.dockCell(R.drawable.pi_layers, R.string.cw_hub) { show(INSTALL) },
            parts.dockCell(R.drawable.pi_settings, R.string.cashew_settings) {
                findNavController().navigate(R.id.homeSettingsFragment)
            }
        )
        val dockPlace = if (rail) {
            FrameLayout.LayoutParams(ui.dp(RAIL_DP), Ui.WRAP, Gravity.START or Gravity.CENTER_VERTICAL)
        } else {
            FrameLayout.LayoutParams(Ui.WRAP, Ui.WRAP, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL)
        }
        root.addView(dock, dockPlace)

        ui.insets(root) { l, t, r, b ->
            val side = if (rail) ui.dp(RAIL_DP + 12) else 0
            page.setPadding(l + side, t + ui.dp(4), r, 0)
            top.updatePadding(left = ui.gutter, right = ui.gutter)
            list.setPadding(ui.gutter - ui.dp(6), ui.dp(4), ui.gutter - ui.dp(6), b + ui.dp(if (rail) 24 else 108))
            if (rail) {
                dockPlace.marginStart = l + ui.dp(10)
                dockPlace.topMargin = t
                dockPlace.bottomMargin = b
            } else {
                dockPlace.width = (resources.displayMetrics.widthPixels - l - r - ui.dp(24)).coerceIn(1, ui.dp(460))
                dockPlace.bottomMargin = b + ui.dp(14)
            }
            dock.layoutParams = dockPlace
        }
        return root
    }

    // This is using the correct scope, lint is just acting up
    @SuppressLint("UnsafeRepeatOnLifecycleDetector")
    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        requireActivity().onBackPressedDispatcher.addCallback(viewLifecycleOwner, back)
        viewLifecycleOwner.lifecycleScope.launch {
            viewLifecycleOwner.repeatOnLifecycle(Lifecycle.State.STARTED) {
                combine(gamesViewModel.games, gamesViewModel.isReloading) { _, reloading -> reloading }
                    .collect {
                        refresh.isRefreshing = it
                        render()
                    }
            }
        }
        viewLifecycleOwner.lifecycleScope.launch {
            viewLifecycleOwner.repeatOnLifecycle(Lifecycle.State.RESUMED) {
                gamesViewModel.shouldSwapData.collect {
                    if (it) {
                        render()
                        gamesViewModel.setShouldSwapData(false)
                    }
                }
            }
        }
    }

    override fun onResume() {
        super.onResume()
        homeViewModel.setStatusBarShadeVisibility(visible = true)
        // De volta do jogo ou dos ajustes: o tempo jogado, a ordem e os valores podem ter mudado
        render()
        checkForUpdates()
    }

    private val wide: Boolean get() = resources.configuration.screenWidthDp >= 600

    /** Deitado (mais largo que alto e pouca altura): a barra vai para a lateral */
    private val rail: Boolean
        get() = resources.configuration.let { it.screenWidthDp > it.screenHeightDp && it.screenHeightDp < 600 }

    // ---- Topo ----

    private fun title(): View {
        val row = ui.row()
        row.minimumHeight = ui.dp(56)
        val badge = ui.image(androidx.core.content.ContextCompat.getDrawable(requireContext(), R.drawable.cashew_badge), 40)
        row.addView(badge)
        row.addView(ui.ellipsized(ui.title(ui.str(R.string.app_name)), 1), ui.weight(8))
        row.addView(ui.iconButton(R.drawable.pi_search, R.string.cashew_find) { openFind() })
        val add = ui.iconButton(R.drawable.pi_add, R.string.cw_add_games) { addSheet() }
        add.setImageDrawable(ui.tinted(R.drawable.pi_add, ui.onPrimary))
        add.background = ui.ripple(ui.round(ui.primary, 15), 15)
        row.addView(add, LinearLayout.LayoutParams(ui.dp(48), ui.dp(48)).apply { marginStart = ui.dp(6) })
        return row
    }

    private fun findBar(): LinearLayout {
        val row = ui.row()
        row.background = ui.round(ui.tint, 14)
        row.setPadding(ui.dp(14), 0, ui.dp(2), 0)
        row.addView(ui.image(ui.icon(R.drawable.pi_search), 22))
        findText = EditText(requireContext())
        findText.background = null
        findText.setTextColor(ui.text)
        findText.setHintTextColor(ui.text2)
        findText.textSize = 16f
        findText.setSingleLine()
        findText.imeOptions = EditorInfo.IME_ACTION_SEARCH or EditorInfo.IME_FLAG_NO_EXTRACT_UI
        findText.hint = ui.str(R.string.home_search_games)
        findText.setText(find)
        findText.doOnTextChanged { s, _, _, _ ->
            if (find != s.toString()) {
                find = s.toString()
                render()
            }
        }
        row.addView(findText, LinearLayout.LayoutParams(0, ui.dp(48), 1f).apply { marginStart = ui.dp(6) })
        row.addView(ui.iconButton(R.drawable.ic_cw_close, R.string.cashew_close) { closeFind() })
        row.isVisible = find.isNotEmpty()
        return row
    }

    private fun openFind() {
        if (tab != LIBRARY) show(LIBRARY)
        findBar.isVisible = true
        back.isEnabled = true
        findText.requestFocus()
        inputMethod?.showSoftInput(findText, InputMethodManager.SHOW_IMPLICIT)
    }

    private fun closeFind() {
        inputMethod?.hideSoftInputFromWindow(findText.windowToken, 0)
        findBar.isVisible = false
        find = ""
        findText.setText("")
        render()
    }

    private val inputMethod: InputMethodManager?
        get() = requireContext().getSystemService(InputMethodManager::class.java)

    // ---- Conteúdo ----

    private fun show(which: Int) {
        tab = which
        if (which != LIBRARY && findBar.isVisible) {
            inputMethod?.hideSoftInputFromWindow(findText.windowToken, 0)
            findBar.isVisible = false
            find = ""
            findText.setText("")
        }
        render()
        list.scrollToPosition(0)
        list.alpha = 0f
        list.animate().alpha(1f).setDuration(180).start()
    }

    private fun library(): List<Game> {
        val games = gamesViewModel.games.value
        return if (preferences.getBoolean(CitraSettings.PREF_SHOW_HOME_APPS, false)) {
            games
        } else {
            games.filter { !it.isSystemTitle }
        }
    }

    private fun lastPlayed(g: Game) = preferences.getLong(g.keyLastPlayedTime, 0L)

    private fun sorted(games: List<Game>): List<Game> = when (librarySort) {
        LibrarySort.NAME -> games
        LibrarySort.PLAYED -> games.sortedByDescending { lastPlayed(it) }
        LibrarySort.ADDED -> games.sortedByDescending { preferences.getLong(it.keyAddedToLibraryTime, 0L) }
        LibrarySort.TIME -> games.sortedByDescending { NativeLibrary.playTimeManagerGetPlayTime(it.titleId) }
    }

    private fun filtered(games: List<Game>): List<Game> {
        val since = System.currentTimeMillis() - DAY_MS
        return when (filter) {
            LibraryFilter.ALL -> games
            LibraryFilter.FAVORITES -> games.filter { actions.isFavorite(it) }
            LibraryFilter.PLAYED -> games.filter { lastPlayed(it) > since }
            LibraryFilter.ADDED -> games.filter { preferences.getLong(it.keyAddedToLibraryTime, 0L) > since }
            LibraryFilter.INSTALLED -> games.filter { it.isInstalled }
        }
    }

    /** Os que contêm o que foi escrito vêm primeiro; depois os parecidos, para perdoar um erro de digitação */
    private fun search(games: List<Game>): List<Game> {
        val term = find.trim().lowercase(Locale.getDefault())
        if (term.isEmpty()) return games
        val similarity = if (term.length > 1) Jaccard(2) else JaroWinkler()
        return games.mapNotNull { g ->
            val name = g.title.lowercase(Locale.getDefault())
            val score = similarity.similarity(term, name) + if (name.contains(term)) 1.0 else 0.0
            if (score > 0.25) g to score else null
        }.sortedByDescending { it.second }.map { it.first }
    }

    private fun render() {
        val root = view ?: return
        // As linhas são refeitas: com controle, o foco volta para onde estava
        val focused = root.findFocus()?.contentDescription?.takeIf { !root.isInTouchMode }
        parts.select(dock, tab)
        back.isEnabled = tab != HOME || findBar.isVisible
        val all = library()
        refresh.isEnabled = tab != INSTALL

        val box = ui.column()
        box.setPadding(ui.dp(6), 0, ui.dp(6), 0)
        var shown: List<Game> = emptyList()
        when {
            tab == INSTALL -> {
                ui.add(box, ui.title(ui.str(R.string.cw_hub)), 12)
                tools.hub(ui, box)
            }

            all.isEmpty() -> empty(box)

            tab == HOME -> {
                val recent = all.sortedByDescending { lastPlayed(it) }
                val game = recent.first()
                ui.add(box, parts.stage(game, wide, lastPlayed(game) > 0), 8)
                val played = recent.drop(1).filter { lastPlayed(it) > 0 }
                shown = played.ifEmpty { recent.drop(1) }.take(6)
                val section = ui.row()
                val title = if (played.isEmpty()) R.string.cw_collection else R.string.cw_recent
                section.addView(ui.heading(ui.str(title)), ui.weight())
                section.addView(ui.button(ui.str(R.string.cw_all), Ui.Kind.QUIET) { show(LIBRARY) })
                ui.add(box, section, 16)
            }

            else -> {
                val toolbar = ui.row()
                toolbar.addView(ui.heading(ui.str(R.string.cw_collection)), ui.weight())
                toolbar.addView(ui.iconButton(R.drawable.pi_list, R.string.cashew_sort) { sortSheet() })
                toolbar.addView(ui.iconButton(R.drawable.pi_view_covers, R.string.cashew_view) { viewSheet() })
                ui.add(box, toolbar, 6)
                shown = search(sorted(filtered(all)))
                ui.add(
                    box,
                    ui.filters(LibraryFilter.entries.map { ui.str(it.label) }, filter.ordinal) {
                        filter = LibraryFilter.entries[it]
                        render()
                    },
                    8
                )
                ui.add(box, parts.summary(librarySort.label, shown.size), 14)
                if (shown.isEmpty()) {
                    ui.add(box, ui.small(ui.str(R.string.cashew_nothing_here)), 10)
                }
            }
        }
        box.addView(View(requireContext()), LinearLayout.LayoutParams(1, ui.dp(12)))

        val look = if (tab == HOME) LibraryView.GRID else libraryView
        if (look == LibraryView.CAROUSEL && shown.isNotEmpty()) {
            ui.add(box, carousel(shown), 0)
            shown = emptyList()
        }
        covers.view = look
        grid.spanCount = columns(look)
        header.show(box)
        covers.submitList(shown)
        // A marca de cartucho inserido e o tempo jogado não fazem parte do jogo em si
        covers.notifyItemRangeChanged(0, covers.itemCount)
        if (focused != null) {
            root.post {
                val found = ArrayList<View>()
                root.findViewsWithText(found, focused, View.FIND_VIEWS_WITH_CONTENT_DESCRIPTION)
                found.firstOrNull { it.isFocusable && it.contentDescription == focused }?.requestFocus()
            }
        }
    }

    private fun coverAdapter() = CoverAdapter(ui, actions) { game ->
        actions.toggleFavorite(game)
        if (filter == LibraryFilter.FAVORITES && tab == LIBRARY) render()
    }

    private fun columns(look: LibraryView): Int {
        val room = resources.configuration.screenWidthDp - 40
        val cell = when (look) {
            LibraryView.LIST -> 380
            LibraryView.COVERS -> 84
            else -> if (wide) 164 else 140
        }
        return (room / cell).coerceAtLeast(1)
    }

    /** Uma capa grande por vez, para passar com o dedo ou com o direcional */
    private fun carousel(games: List<Game>): View {
        val strip = RecyclerView(requireContext())
        val size = if (wide) (resources.configuration.screenHeightDp - 190).coerceIn(130, 260) else 230
        strip.layoutManager = LinearLayoutManager(requireContext(), RecyclerView.HORIZONTAL, false)
        strip.clipToPadding = false
        strip.isNestedScrollingEnabled = false
        val side = ((resources.configuration.screenWidthDp - 40 - size) / 2).coerceAtLeast(0)
        strip.setPadding(ui.dp(side), 0, ui.dp(side), 0)
        val adapter = coverAdapter()
        strip.adapter = object : RecyclerView.Adapter<CoverAdapter.Cell>() {
            override fun getItemCount() = adapter.itemCount
            override fun getItemViewType(position: Int) = adapter.getItemViewType(position)
            override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) =
                adapter.onCreateViewHolder(parent, viewType).apply {
                    itemView.layoutParams = RecyclerView.LayoutParams(ui.dp(size), Ui.WRAP).apply {
                        marginStart = ui.dp(4)
                        marginEnd = ui.dp(4)
                    }
                }

            override fun onBindViewHolder(holder: CoverAdapter.Cell, position: Int) = holder.bind(games[position])
        }.also { outer ->
            adapter.submitList(games) { outer.notifyDataSetChanged() }
        }
        PagerSnapHelper().attachToRecyclerView(strip)
        return strip
    }

    private fun empty(box: LinearLayout) {
        val card = ui.card()
        val frame = android.widget.ImageView(requireContext()).apply {
            setImageResource(R.drawable.cw_sunset)
            scaleType = android.widget.ImageView.ScaleType.CENTER_CROP
            drawable?.isFilterBitmap = false
            CoverAdapter.clip(ui, this, 18)
        }
        card.addView(frame, LinearLayout.LayoutParams(Ui.MATCH, ui.dp(120)))
        if (gamesViewModel.isReloading.value) {
            ui.add(card, ui.heading(ui.str(R.string.cashew_searching)), 16)
        } else {
            ui.add(card, ui.heading(ui.str(R.string.cashew_empty_title)), 16)
            ui.add(card, ui.small(ui.str(R.string.cashew_empty_text)), 6)
            ui.add(
                card,
                ui.button(ui.str(R.string.cashew_pick_folder), Ui.Kind.PRIMARY, R.drawable.pi_folder_games) {
                    tools.pickGamesFolder()
                },
                16
            )
            ui.add(
                card,
                ui.button(ui.str(R.string.install_game_content), Ui.Kind.TONAL, R.drawable.pi_download) {
                    tools.installCia()
                },
                10
            )
        }
        ui.add(box, card, 12)
    }

    /** O "+": as formas de pôr jogos no Cashew 3DS, sem passar pela Central */
    private fun addSheet() = Sheets.show(
        requireContext(),
        getString(R.string.cw_add_games),
        listOf(
            Sheets.Item(R.drawable.pi_folder_games, getString(R.string.cashew_pick_folder)) { tools.pickGamesFolder() },
            Sheets.Item(R.drawable.pi_download, getString(R.string.install_cia_title)) { tools.installCia() },
            Sheets.Item(R.drawable.pi_layers, getString(R.string.cw_hub)) { show(INSTALL) }
        )
    )

    private fun sortSheet() = Sheets.show(
        requireContext(),
        getString(R.string.cashew_sort),
        LibrarySort.entries.map {
            Sheets.Item(it.icon, getString(it.label), selected = it == librarySort) {
                librarySort = it
                render()
            }
        }
    )

    private fun viewSheet() = Sheets.show(
        requireContext(),
        getString(R.string.cashew_view),
        LibraryView.entries.map {
            Sheets.Item(it.icon, getString(it.label), selected = it == libraryView) {
                libraryView = it
                render()
            }
        }
    )

    // ---- Atualização ----

    private fun getMajorVersion(version: String): Int? = version.split('.')[0].toIntOrNull()

    private fun isPrereleaseBuild(): Boolean {
        val version = BuildConfig.GIT_VERSION
        return (
            version.contains("alpha") ||
                version.contains("beta") ||
                version.contains("rc") ||
                version.contains("test")
            )
    }

    private fun checkForUpdates() {
        // Perform update check
        @Suppress("SimplifyBooleanWithConstants", "RedundantSuppression")
        if (!BuildConfig.DEBUG &&
            !BuildUtil.isGooglePlayBuild &&
            CitraSettings.activeSettings.get(BooleanSetting.CHECK_FOR_UPDATES) &&
            !homeViewModel.updatePromptShown
        ) {
            Thread({
                val checkForPrereleaseUpdates =
                    isPrereleaseBuild() ||
                        (CitraSettings.activeSettings.get(IntSetting.UPDATE_CHECK_CHANNEL) == 1)
                val latestReleaseTag = UpdateChecker.getLatestRelease(checkForPrereleaseUpdates)

                if (!latestReleaseTag.isNullOrEmpty() &&
                    latestReleaseTag != BuildConfig.GIT_VERSION
                ) {
                    val latestMajorVersion = getMajorVersion(latestReleaseTag)
                    val currentMajorVersion = getMajorVersion(BuildConfig.GIT_VERSION)
                    if (latestMajorVersion != null &&
                        currentMajorVersion != null &&
                        currentMajorVersion <= latestMajorVersion
                    ) {
                        UpdateAvailableNotificationFragment.newInstance(
                            latestReleaseTag,
                            checkForPrereleaseUpdates
                        )
                            .show(
                                requireActivity().supportFragmentManager,
                                UpdateAvailableNotificationFragment.TAG
                            )
                    }
                }
            }).start()
            homeViewModel.updatePromptShown = true
        }
    }

    /** A linha de cima da lista: tudo o que vem antes das capas */
    private class HeaderAdapter : RecyclerView.Adapter<HeaderAdapter.Holder>() {
        class Holder(val box: FrameLayout) : RecyclerView.ViewHolder(box)

        var content: View? = null

        fun show(v: View) {
            content = v
            notifyItemChanged(0)
        }

        override fun getItemCount() = 1

        override fun getItemViewType(position: Int) = HEADER_TYPE

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) = Holder(
            FrameLayout(parent.context).apply { layoutParams = RecyclerView.LayoutParams(Ui.MATCH, Ui.WRAP) }
        )

        override fun onBindViewHolder(holder: Holder, position: Int) {
            val v = content ?: return
            if (v.parent === holder.box) return
            (v.parent as? ViewGroup)?.removeView(v)
            holder.box.removeAllViews()
            holder.box.addView(v)
        }
    }

    private companion object {
        const val HOME = 0
        const val LIBRARY = 1
        const val INSTALL = 2
        const val HEADER_TYPE = 100
        const val DAY_MS = 86_400_000L
        const val PREF_VIEW = "CashewLibraryView"
        const val PREF_SORT = "CashewLibrarySort"
        const val STATE_TAB = "tab"
        const val RAIL_DP = 84
        const val STATE_FIND = "find"
    }
}
