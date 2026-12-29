// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

package org.citra.citra_emu.fragments

import android.content.ActivityNotFoundException
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.widget.LinearLayout
import android.widget.Toast
import androidx.fragment.app.Fragment
import androidx.fragment.app.activityViewModels
import androidx.navigation.fragment.findNavController
import com.google.android.material.transition.MaterialSharedAxis
import org.citra.citra_emu.BuildConfig
import org.citra.citra_emu.R
import org.citra.citra_emu.ui.cashew.CashewFrameView
import org.citra.citra_emu.ui.cashew.Ui
import org.citra.citra_emu.viewmodel.HomeViewModel

/** Sobre o Cashew 3DS: a versão, os links e o crédito a quem fez o emulador */
class AboutFragment : Fragment() {
    private val homeViewModel: HomeViewModel by activityViewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enterTransition = MaterialSharedAxis(MaterialSharedAxis.X, true)
        returnTransition = MaterialSharedAxis(MaterialSharedAxis.X, false)
        reenterTransition = MaterialSharedAxis(MaterialSharedAxis.X, false)
    }

    override fun onCreateView(
        inflater: LayoutInflater,
        container: ViewGroup?,
        savedInstanceState: Bundle?
    ): View {
        val ui = Ui(requireContext())
        val page = ui.Page(ui.str(R.string.about), { findNavController().popBackStack() })
        page.body.addView(CashewFrameView(requireContext()), LinearLayout.LayoutParams(Ui.MATCH, ui.dp(150)))
        ui.add(page.body, ui.text(ui.str(R.string.app_name), 30, ui.text, 800), 18)
        ui.add(page.body, ui.text(ui.str(R.string.citra_description), 15, ui.text2), 6)
        ui.group(
            page.body,
            0,
            Ui.SECTION_GAP,
            ui.Row(
                R.drawable.pi_users,
                ui.str(R.string.contributors),
                ui.str(R.string.contributors_description)
            ) { openLink(R.string.contributors_link) },
            ui.Row(
                R.drawable.pi_info,
                ui.str(R.string.licenses),
                ui.str(R.string.licenses_description)
            ) {
                exitTransition = MaterialSharedAxis(MaterialSharedAxis.X, true)
                findNavController().navigate(R.id.action_aboutFragment_to_licensesFragment)
            },
            ui.Row(R.drawable.pi_copies, ui.str(R.string.build), BuildConfig.VERSION_NAME, false) { copyBuild() }
        )
        ui.group(
            page.body,
            0,
            Ui.GAP,
            ui.Row(R.drawable.pi_globe, ui.str(R.string.cashew_website)) { openLink(R.string.website_link) },
            ui.Row(R.drawable.pi_question, ui.str(R.string.cashew_support)) { openLink(R.string.support_link) }
        )
        return page.root
    }

    override fun onResume() {
        super.onResume()
        homeViewModel.setStatusBarShadeVisibility(visible = false)
    }

    private fun copyBuild() {
        val clipBoard =
            requireContext().getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        clipBoard.setPrimaryClip(ClipData.newPlainText(getString(R.string.build), BuildConfig.GIT_HASH))
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) {
            Toast.makeText(requireContext(), R.string.copied_to_clipboard, Toast.LENGTH_SHORT).show()
        }
    }

    private fun openLink(link: Int) = try {
        startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(getString(link))))
    } catch (_: ActivityNotFoundException) {
        Toast.makeText(requireContext(), getString(link), Toast.LENGTH_LONG).show()
    }
}
