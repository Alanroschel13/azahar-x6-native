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
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.transition.MaterialFadeThrough
import info.debatty.java.stringsimilarity.Jaccard
import info.debatty.java.stringsimilarity.JaroWinkler
import java.util.Locale
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.citra.citra_emu.BuildConfig
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.NativeLibrary
import org.citra.citra_emu.R
import org.citra.citra_emu.features.settings.model.BooleanSetting
import org.citra.citra_emu.features.settings.model.CitraSettings
import org.citra.citra_emu.features.settings.model.IntSetting
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.features.updatechecker.UpdateChecker
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.ui.cashew.CoverAdapter
import org.citra.citra_emu.ui.cashew.GameActions
import org.citra.citra_emu.ui.cashew.GameFacts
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

/**
 * A tela inicial do Cashew Native: Início (o último jogo na castanha, os recentes e os jogos), Biblioteca (todos os
 * jogos, com filtro, ordem e quatro visuais) e Instalar (CIA, arquivos do sistema e Artic Base).
 */
class GamesFragment : Fragment() {
    private val gamesViewModel: GamesViewModel by activityViewModels()
    private val homeViewModel: HomeViewModel by activityViewModels()
    private val actions = GameActions(this)
    private val tools = HomeTools(this)

    private lateinit var ui: Ui
    private lateinit var parts: HomeParts
    private lateinit var top: LinearLayout
    private lateinit var words: FrameLayout
    private lateinit var findBar: LinearLayout
    private lateinit var findText: EditText
    private lateinit var dock: View
    private lateinit var list: RecyclerView
    private lateinit var refresh: SwipeRefreshLayout
    private lateinit var covers: CoverAdapter
    private lateinit var grid: GridLayoutManager
    private val header = HeaderAdapter()

    private var tab = HOME
    private var find = ""
    private var filter = LibraryFilter.ALL
    private var featuredPath: String? = null
    private var facts: GameFacts? = null
    private var factsPath: String? = null
    private var factsJob: Job? = null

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
        tab = savedInstanceState?.getInt(STATE_TAB) ?: tab
        find = savedInstanceState?.getString(STATE_FIND) ?: find
        featuredPath = savedInstanceState?.getString(STATE_FEATURED) ?: featuredPath
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putInt(STATE_TAB, tab)
        outState.putString(STATE_FIND, find)
        outState.putString(STATE_FEATURED, featuredPath)
    }

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, savedInstanceState: Bundle?): View {
        ui = Ui(requireContext())
        parts = HomeParts(ui, actions)
        header.content = null
        val root = FrameLayout(requireContext())
        root.setBackgroundColor(ui.bg)

        top = ui.column()
        words = FrameLayout(requireContext())
        top.addView(title(), ui.fill())
        if (!wide) top.addView(words, ui.fill())
        findBar = findBar()
        top.addView(findBar, ui.fill(6))

        covers = CoverAdapter(ui, actions::isInserted, actions::play, actions::openPage)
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
            parts.dockCell(R.drawable.pi_search, R.string.cashew_find) { openFind() },
            parts.dockCell(R.drawable.pi_list, R.string.cashew_sort) { sortSheet() },
            parts.dockCell(R.drawable.pi_view_covers, R.string.cashew_view) { viewSheet() }
        )
        val dockPlace = FrameLayout.LayoutParams(Ui.WRAP, Ui.WRAP, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL)
        root.addView(dock, dockPlace)

        ui.insets(root) { l, t, r, b ->
            page.setPadding(l, t + ui.dp(4), r, 0)
            top.updatePadding(left = ui.gutter, right = ui.gutter)
            list.setPadding(ui.gutter - ui.dp(6), ui.dp(4), ui.gutter - ui.dp(6), b + ui.dp(if (wide) 24 else 96))
            dockPlace.bottomMargin = b + ui.dp(14)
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
        factsPath = null
        render()
        checkForUpdates()
    }

    private val wide: Boolean get() = resources.configuration.screenWidthDp >= 600

    // ---- Topo ----

    private fun title(): View {
        val row = ui.row()
        row.minimumHeight = ui.dp(56)
        val badge = ui.image(androidx.core.content.ContextCompat.getDrawable(requireContext(), R.drawable.cashew_badge), 40)
        row.addView(badge)
        val names = ui.column()
        names.setPadding(ui.dp(12), 0, ui.dp(8), 0)
        names.addView(ui.ellipsized(ui.title(ui.str(R.string.app_name)), 1))
        names.addView(ui.ellipsized(ui.text(BuildConfig.VERSION_NAME, 11, ui.accent, 600), 1), ui.fill(1))
        if (wide) {
            row.addView(names, ui.wrap())
            row.addView(words, ui.weight(8))
        } else {
            row.addView(names, ui.weight())
        }
        val bar = ui.row()
        bar.background = ui.round(ui.tint, 999)
        bar.setPadding(ui.dp(4), ui.dp(4), ui.dp(4), ui.dp(4))
        // Em tela larga a barra de baixo cobriria os jogos: as ações dela ficam aqui em cima
        val find = if (wide) {
            listOf<Triple<Int, Int, () -> Unit>>(
                Triple(R.drawable.pi_search, R.string.cashew_find) { openFind() },
                Triple(R.drawable.pi_list, R.string.cashew_sort) { sortSheet() },
                Triple(R.drawable.pi_view_covers, R.string.cashew_view) { viewSheet() }
            )
        } else {
            emptyList()
        }
        val always = listOf<Triple<Int, Int, () -> Unit>>(
            Triple(R.drawable.pi_users, R.string.multiplayer) { tools.multiplayer() },
            Triple(R.drawable.pi_settings, R.string.cashew_settings) {
                findNavController().navigate(R.id.homeSettingsFragment)
            }
        )
        (find + always).forEachIndexed { i, (icon, label, run) ->
            if (i > 0) {
                val line = View(requireContext())
                line.setBackgroundColor(androidx.core.graphics.ColorUtils.setAlphaComponent(ui.text, 0x33))
                bar.addView(line, LinearLayout.LayoutParams(ui.dp(1), ui.dp(28)))
            }
            val b = ui.iconButton(icon, label) { run() }
            b.setImageDrawable(ui.icon(icon))
            ui.tappable(b, 999) { run() }
            bar.addView(b)
        }
        row.addView(bar)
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
        words.removeAllViews()
        words.addView(
            parts.words(listOf(R.string.cashew_home, R.string.cashew_library, R.string.cashew_install), tab) { show(it) },
            FrameLayout.LayoutParams(Ui.WRAP, Ui.WRAP).apply { marginStart = if (wide) 0 else -ui.dp(14) }
        )
        back.isEnabled = tab != HOME || findBar.isVisible
        val all = library()
        dock.isVisible = !wide && all.isNotEmpty() && tab != INSTALL
        refresh.isEnabled = tab != INSTALL

        val box = ui.column()
        box.setPadding(ui.dp(6), 0, ui.dp(6), 0)
        var shown: List<Game> = emptyList()
        when {
            tab == INSTALL -> tools.install(ui, box)

            all.isEmpty() -> empty(box)

            tab == HOME -> {
                val recent = all.sortedByDescending { lastPlayed(it) }
                val game = recent.firstOrNull { it.path == featuredPath } ?: recent.first()
                loadFacts(game)
                ui.add(
                    box,
                    parts.stage(
                        game,
                        wide,
                        resources.configuration.screenHeightDp,
                        facts.takeIf { factsPath == game.path }
                    ) { resetToAuto(game) },
                    6
                )
                if (recent.size > 1) {
                    ui.add(
                        box,
                        parts.recents(recent, game) {
                            featuredPath = it.path
                            render()
                        },
                        14
                    )
                }
                ui.add(box, parts.summary(R.string.cashew_my_games, all.size), 22)
                shown = sorted(all)
            }

            else -> {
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

        val look = libraryView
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

    private fun columns(look: LibraryView): Int {
        val room = resources.configuration.screenWidthDp - 40
        val cell = when (look) {
            LibraryView.LIST -> 380
            LibraryView.COVERS -> 84
            else -> 112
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
        val adapter = CoverAdapter(ui, actions::isInserted, actions::play, actions::openPage)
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
        val frame = org.citra.citra_emu.ui.cashew.CashewFrameView(requireContext())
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

    private fun loadFacts(game: Game) {
        if (factsPath == game.path) return
        factsJob?.cancel()
        val app = requireContext()
        factsJob = viewLifecycleOwner.lifecycleScope.launch {
            val read = withContext(Dispatchers.IO) { GameFacts.read(app, game) }
            facts = read
            factsPath = game.path
            render()
        }
    }

    private fun resetToAuto(game: Game) {
        MaterialAlertDialogBuilder(requireContext())
            .setTitle(R.string.cashew_auto_reset)
            .setMessage(getString(R.string.cashew_auto_reset_ask, game.title))
            .setNegativeButton(android.R.string.cancel, null)
            .setPositiveButton(R.string.cashew_auto_reset) { _, _ ->
                viewLifecycleOwner.lifecycleScope.launch {
                    withContext(Dispatchers.IO) { SettingsFile.deletePerAppFile(GameActions.gameId(game)) }
                    factsPath = null
                    render()
                }
            }
            .show()
    }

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
        const val STATE_FIND = "find"
        const val STATE_FEATURED = "featured"
    }
}
