// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

package org.citra.citra_emu.ui.cashew

import android.os.SystemClock
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.ImageView
import androidx.fragment.app.FragmentActivity
import androidx.navigation.findNavController
import androidx.preference.PreferenceManager
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import org.citra.citra_emu.CitraApplication
import org.citra.citra_emu.HomeNavigationDirections
import org.citra.citra_emu.R
import org.citra.citra_emu.databinding.ItemCashewHomeBinding
import org.citra.citra_emu.features.settings.ui.SettingsActivity
import org.citra.citra_emu.features.settings.utils.SettingsFile
import org.citra.citra_emu.model.Game
import org.citra.citra_emu.utils.GameIconUtils
import org.citra.citra_emu.utils.LogShare

/**
 * Cashew 3DS: o topo da tela inicial, como o Início do Cashew Native. O último jogo aparece em destaque, com a capa
 * na silhueta da castanha e as ações Jogar, Ajustes (deste jogo) e Log; a faixa de recentes troca o destaque.
 * É um item só, que fica acima da lista de jogos e ocupa a linha inteira.
 */
class CashewHomeAdapter(private val activity: FragmentActivity) :
    RecyclerView.Adapter<CashewHomeAdapter.Holder>() {

    private var games: List<Game> = emptyList()
    private var recents: List<Game> = emptyList()
    private var featured: Game? = null
    private var featuredIsLast = false
    private var lastClick = 0L

    fun update(list: List<Game>) {
        val before = itemCount
        games = list
        val prefs = PreferenceManager.getDefaultSharedPreferences(CitraApplication.appContext)
        val played = list.map { it to prefs.getLong(it.keyLastPlayedTime, 0L) }
            .filter { it.second > 0L }
            .sortedByDescending { it.second }
            .map { it.first }
        recents = played.take(MAX_RECENTS)
        val keep = featured?.let { f -> list.firstOrNull { it.path == f.path } }
        featured = keep ?: played.firstOrNull() ?: list.firstOrNull()
        featuredIsLast = featured != null && played.firstOrNull()?.path == featured?.path
        // O ConcatAdapter só recalcula a contagem em insert/remove: 0 -> 1 e 1 -> 0 precisam ser avisados assim
        when {
            before == 0 && itemCount == 1 -> notifyItemInserted(0)
            before == 1 && itemCount == 0 -> notifyItemRemoved(0)
            itemCount == 1 -> notifyItemChanged(0)
        }
    }

    override fun getItemCount(): Int = if (games.isEmpty()) 0 else 1

    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Holder {
        val binding = ItemCashewHomeBinding.inflate(LayoutInflater.from(parent.context), parent, false)
        binding.cashewRecent.layoutManager =
            LinearLayoutManager(parent.context, LinearLayoutManager.HORIZONTAL, false)
        return Holder(binding)
    }

    override fun onBindViewHolder(holder: Holder, position: Int) {
        val b = holder.binding
        val game = featured ?: return
        b.cashewLabel.setText(if (featuredIsLast) R.string.cashew_home_last else R.string.cashew_home_first)
        b.cashewTitle.text = game.title
        b.cashewSubtitle.text = game.company
        b.cashewCover.setImageDrawable(null)
        GameIconUtils.loadGameIcon(activity, game, b.cashewCover)
        b.cashewCover.contentDescription = activity.getString(R.string.cashew_home_open_game, game.title)
        b.cashewPlay.setOnClickListener { play(it, game) }
        b.cashewCover.setOnClickListener { play(it, game) }
        b.cashewSettings.setOnClickListener {
            SettingsActivity.launch(
                activity,
                SettingsFile.FILE_NAME_CONFIG,
                String.format("%016X", game.titleId),
                game.title
            )
        }
        b.cashewLog.setOnClickListener { LogShare.share(activity) }
        b.cashewLibrary.text = activity.getString(R.string.cashew_home_library, games.size)

        val showRecents = recents.size > 1
        b.cashewRecentLabel.visibility = if (showRecents) View.VISIBLE else View.GONE
        b.cashewRecent.visibility = if (showRecents) View.VISIBLE else View.GONE
        b.cashewRecent.adapter = if (showRecents) RecentAdapter(recents) { picked ->
            featured = picked
            featuredIsLast = recents.firstOrNull()?.path == picked.path
            notifyItemChanged(0)
        } else null
    }

    private fun play(view: View, game: Game) {
        // Toque duplo: o mesmo limite de 1 s do GameAdapter
        if (SystemClock.elapsedRealtime() - lastClick < 1000) return
        lastClick = SystemClock.elapsedRealtime()
        PreferenceManager.getDefaultSharedPreferences(CitraApplication.appContext).edit()
            .putLong(game.keyLastPlayedTime, System.currentTimeMillis())
            .apply()
        view.findNavController().navigate(HomeNavigationDirections.actionGlobalEmulationActivity(game))
    }

    class Holder(val binding: ItemCashewHomeBinding) : RecyclerView.ViewHolder(binding.root)

    private inner class RecentAdapter(
        private val items: List<Game>,
        private val onPick: (Game) -> Unit
    ) : RecyclerView.Adapter<RecentAdapter.RecentHolder>() {
        inner class RecentHolder(val icon: ImageView) : RecyclerView.ViewHolder(icon)

        override fun getItemCount(): Int = items.size

        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): RecentHolder =
            RecentHolder(
                LayoutInflater.from(parent.context)
                    .inflate(R.layout.item_cashew_recent, parent, false) as ImageView
            )

        override fun onBindViewHolder(holder: RecentHolder, position: Int) {
            val game = items[position]
            holder.icon.contentDescription = game.title
            GameIconUtils.loadGameIcon(activity, game, holder.icon)
            holder.icon.setOnClickListener { onPick(game) }
        }
    }

    companion object {
        private const val MAX_RECENTS = 10
    }
}
