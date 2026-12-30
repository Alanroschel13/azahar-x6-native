// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <algorithm>
#include <atomic>
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/cashew_one_screen.h"

namespace Core::CashewOneScreen {

namespace {
std::atomic<bool> battle{false};
std::atomic<bool> panel_hidden{false};
std::atomic<std::uint32_t> version{1};
std::atomic<std::uint64_t> game{0};

/// Recorte da tela de baixo na batalha (frações de 320x240), por jogo. Começa com a tela inteira (nenhum botão fica
/// de fora); os recortes finos entram aqui conforme as capturas da tela de baixo de cada jogo.
struct BattleCrop {
    std::uint64_t program_id;
    float left, top, right, bottom;
};
constexpr BattleCrop kBattleCrops[] = {
    {0x0004000000055D00, 0.0f, 0.0f, 1.0f, 1.0f}, // Pokémon X
    {0x0004000000055E00, 0.0f, 0.0f, 1.0f, 1.0f}, // Pokémon Y
    {0x000400000011C400, 0.0f, 0.0f, 1.0f, 1.0f}, // Pokémon Omega Ruby
    {0x000400000011C500, 0.0f, 0.0f, 1.0f, 1.0f}, // Pokémon Alpha Sapphire
};

bool IsBattleModule(const std::string& name) {
    return name == "DllBattle";
}
/// Em pé: a tela de cima na largura inteira, no alto; o painel sobre o canto inferior direito dela (os controles
/// da tela ficam livres embaixo)
Layout::FramebufferLayout MakePortrait(Layout::FramebufferLayout res, unsigned width, unsigned height) {
    const unsigned top_w = width;
    const unsigned top_h = std::min(height, width * 3 / 5);
    res.top_screen = {0, 0, top_w, top_h};
    if (panel_hidden.load()) {
        res.bottom_screen_enabled = false;
        res.bottom_screen = {0, 0, 1, 1};
        return res;
    }
    const bool in_battle = battle.load();
    float crop_l = 0.f, crop_t = 0.f, crop_r = 1.f, crop_b = 1.f;
    if (in_battle) {
        const std::uint64_t id = game.load();
        for (const auto& c : kBattleCrops) {
            if (c.program_id == id) {
                crop_l = c.left;
                crop_t = c.top;
                crop_r = c.right;
                crop_b = c.bottom;
            }
        }
    }
    const float crop_aspect = (320.f * (crop_r - crop_l)) / (240.f * (crop_b - crop_t));
    const unsigned panel_w = static_cast<unsigned>(static_cast<float>(width) * (in_battle ? 0.52f : 0.38f));
    const unsigned panel_h = std::min(static_cast<unsigned>(static_cast<float>(panel_w) / crop_aspect), top_h);
    const unsigned margin = width / 60;
    const unsigned panel_x = width - panel_w - margin;
    const unsigned panel_y = top_h > panel_h + margin ? top_h - panel_h - margin : 0;
    res.bottom_screen = {panel_x, panel_y, panel_x + panel_w, panel_y + panel_h};
    res.bottom_crop = {crop_l, crop_t, crop_r, crop_b};
    res.bottom_opacity = in_battle ? 0.96f : 0.72f;
    return res;
}
} // namespace

Layout::FramebufferLayout MakeLayout(unsigned width, unsigned height, bool portrait) {
    Layout::FramebufferLayout res{width, height, true, true, {}, {}, true, false};
    // Uma linha no log quando o modo muda (em pé/deitado, batalha, painel escondido)
    static int last_state = -1;
    const int state = (portrait ? 1 : 0) | (battle.load() ? 2 : 0) | (panel_hidden.load() ? 4 : 0);
    if (state != last_state) {
        last_state = state;
        LOG_INFO(Frontend, "[cashew] tela única: {} {}x{}, {}{}", portrait ? "em pé" : "deitado", width, height,
                 battle.load() ? "batalha" : "fora da batalha", panel_hidden.load() ? ", painel escondido" : "");
    }
    if (portrait) return MakePortrait(res, width, height);
    // Tela de cima: a altura inteira, proporção do 3DS (5:3), no centro
    unsigned top_h = height;
    unsigned top_w = height * 5 / 3;
    if (top_w > width) {
        top_w = width;
        top_h = width * 3 / 5;
    }
    const unsigned top_x = (width - top_w) / 2;
    const unsigned top_y = (height - top_h) / 2;
    res.top_screen = {top_x, top_y, top_x + top_w, top_y + top_h};

    const bool in_battle = battle.load();
    if (panel_hidden.load()) {
        res.bottom_screen_enabled = false;
        res.bottom_screen = {0, 0, 1, 1};
        return res;
    }

    // Painel: embaixo, no centro (os controles da tela ficam nos cantos)
    float crop_l = 0.f, crop_t = 0.f, crop_r = 1.f, crop_b = 1.f;
    if (in_battle) {
        const std::uint64_t id = game.load();
        for (const auto& c : kBattleCrops) {
            if (c.program_id == id) {
                crop_l = c.left;
                crop_t = c.top;
                crop_r = c.right;
                crop_b = c.bottom;
            }
        }
    }
    const float frac = in_battle ? 0.46f : 0.30f; // altura do painel em relação à tela
    const float crop_aspect = (320.f * (crop_r - crop_l)) / (240.f * (crop_b - crop_t));
    unsigned panel_h = static_cast<unsigned>(static_cast<float>(height) * frac);
    unsigned panel_w = static_cast<unsigned>(static_cast<float>(panel_h) * crop_aspect);
    panel_w = std::min(panel_w, width / 2);
    const unsigned margin = height / 40;
    const unsigned panel_x = (width - panel_w) / 2;
    const unsigned panel_y = height - panel_h - margin;
    res.bottom_screen = {panel_x, panel_y, panel_x + panel_w, panel_y + panel_h};
    res.bottom_crop = {crop_l, crop_t, crop_r, crop_b};
    res.bottom_opacity = in_battle ? 0.96f : 0.72f;
    return res;
}

void OnModule(const std::string& name, bool loaded) {
    if (!IsBattleModule(name)) return;
    if (battle.exchange(loaded) != loaded) version.fetch_add(1);
}

void TogglePanel() {
    panel_hidden.store(!panel_hidden.load());
    version.fetch_add(1);
}

std::uint32_t Version() {
    return version.load(std::memory_order_relaxed);
}

void Reset(std::uint64_t program_id) {
    game.store(program_id);
    battle.store(false);
    version.fetch_add(1);
}

} // namespace Core::CashewOneScreen
