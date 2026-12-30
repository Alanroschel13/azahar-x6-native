// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <algorithm>
#include <atomic>
#include <chrono>
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/cashew_one_screen.h"

namespace Core::CashewOneScreen {

namespace {
using Clock = std::chrono::steady_clock;

std::atomic<bool> battle{false};
std::atomic<bool> panel_shown{false};   ///< fora da batalha: o usuário pediu a tela de baixo (menu do jogo)
std::atomic<bool> battle_full{false};   ///< na batalha: tela de baixo compacta (golpes, bolsa, time)
std::atomic<std::int64_t> last_touch{0};
std::atomic<std::uint32_t> version{1};
std::atomic<std::uint64_t> game{0};

constexpr auto kBackToButtons = std::chrono::seconds(4);

std::int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

/// Um botão da batalha: a parte da tela de baixo (pixels de 320x240) e se ele abre a tela compacta
struct Button {
    float x0, y0, x1, y1;
    bool opens_panel;
    float cx, cy, rx, ry; ///< o formato do botão (elipse, em pixels da tela de baixo): o fundo cinza fica de fora
};

/// Botões do menu de comando da batalha, medidos na tela de baixo do jogo.
/// Pokémon X/Y: FIGHT (oval vermelho), BAG, RUN e POKÉMON (círculos na beirada de baixo).
constexpr Button kXYButtons[] = {
    {44, 32, 276, 176, true, 159, 104, 113, 69},    // FIGHT
    {0, 180, 90, 240, true, 44, 226, 46, 50},       // BAG
    {110, 182, 210, 240, false, 160, 232, 50, 50},  // RUN
    {230, 180, 320, 240, true, 276, 226, 46, 50},   // POKÉMON
};

/// Jogos com a interface de batalha do X/Y (o Omega Ruby / Alpha Sapphire usam a mesma)
bool IsXY(std::uint64_t id) {
    return id == 0x0004000000055D00 || id == 0x0004000000055E00 || // X, Y
           id == 0x000400000011C400 || id == 0x000400000011C500;   // Omega Ruby, Alpha Sapphire
}

Common::Rectangle<float> Src(const Button& b) {
    return {b.x0 / 320.f, b.y0 / 240.f, b.x1 / 320.f, b.y1 / 240.f};
}

/// A tela de cima: deitado, a altura inteira (5:3, no centro); em pé, a largura inteira no alto
Common::Rectangle<u32> TopRect(unsigned width, unsigned height, bool portrait) {
    if (portrait) {
        return {0, 0, width, std::min(height, width * 3 / 5)};
    }
    unsigned top_h = height;
    unsigned top_w = height * 5 / 3;
    if (top_w > width) {
        top_w = width;
        top_h = width * 3 / 5;
    }
    const unsigned x = (width - top_w) / 2;
    const unsigned y = (height - top_h) / 2;
    return {x, y, x + top_w, y + top_h};
}

/// A tela de baixo inteira, compacta, no canto inferior direito da tela de cima (sem cobrir o centro do jogo)
Common::Rectangle<u32> CornerPanel(const Common::Rectangle<u32>& top, unsigned width, bool portrait, float frac) {
    const unsigned top_w = top.GetWidth(), top_h = top.GetHeight();
    unsigned panel_h = static_cast<unsigned>(static_cast<float>(top_h) * frac);
    unsigned panel_w = panel_h * 4 / 3;
    const unsigned margin = top_h / 30;
    // Deitado, os botões A/B/X/Y da tela ficam à direita: o canto do painel recua um pouco
    // Deitado, os botões A/B/X/Y da tela ocupam ~19 % da largura à direita: o canto fica à esquerda deles
    unsigned right = top.right - margin;
    if (!portrait) right = std::min(right, width - width * 19 / 100);
    right = std::max(right, top.left + panel_w);
    (void)top_w;
    return {right - panel_w, top.bottom - panel_h - margin, right, top.bottom - margin};
}
} // namespace

Layout::FramebufferLayout MakeLayout(unsigned width, unsigned height, bool portrait) {
    Layout::FramebufferLayout res{width, height, true, true, {}, {}, true, false};
    res.top_screen = TopRect(width, height, portrait);
    const auto& top = res.top_screen;
    const bool in_battle = battle.load();
    const std::uint64_t id = game.load();

    static int last_state = -1;
    const int state = (portrait ? 1 : 0) | (in_battle ? 2 : 0) | (battle_full.load() ? 4 : 0) | (panel_shown.load() ? 8 : 0);
    if (state != last_state) {
        last_state = state;
        LOG_INFO(Frontend, "[cashew] tela única: {} {}x{}, {}", portrait ? "em pé" : "deitado", width, height,
                 !in_battle ? (panel_shown.load() ? "fora da batalha, tela de baixo no canto" : "fora da batalha")
                            : (battle_full.load() ? "batalha, tela de baixo no canto" : "batalha, botões integrados"));
    }

    // Por padrão a tela de baixo não aparece: o jogo ocupa tudo
    res.bottom_screen_enabled = false;
    res.bottom_screen = {0, 0, 1, 1};

    if (in_battle && IsXY(id) && !battle_full.load()) {
        // Batalha integrada: FIGHT em cima, BAG / RUN / POKÉMON embaixo, no canto inferior direito
        // Proporções do vídeo de referência: FIGHT com ~24 % da altura do jogo, a fileira 1,25x a largura dele
        const unsigned top_h = top.GetHeight();
        const Button& f = kXYButtons[0];
        const float fight_h = static_cast<float>(top_h) * 0.24f;
        const float fight_w = fight_h * (f.x1 - f.x0) / (f.y1 - f.y0);
        float aspects = 0;
        for (int i = 1; i < 4; i++) {
            const Button& b = kXYButtons[i];
            aspects += (b.x1 - b.x0) / (b.y1 - b.y0);
        }
        const float row_w = fight_w * 1.25f;
        const float row_h = row_w / aspects;
        const float group_h = fight_h + row_h;
        const float group_w = std::max(fight_w, row_w);
        const auto corner = CornerPanel(top, width, portrait, 0.34f);
        const float right = static_cast<float>(corner.right);
        const float bottom = static_cast<float>(corner.bottom);
        const float left = right - group_w;
        // FIGHT centralizado sobre a fileira
        const float fx = left + (group_w - fight_w) / 2.f;
        const float fy = bottom - group_h;
        res.cashew_widgets[0] = {{static_cast<u32>(fx), static_cast<u32>(fy), static_cast<u32>(fx + fight_w),
                                  static_cast<u32>(fy + fight_h)},
                                 Src(f), f.cx / 320.f, f.cy / 240.f, f.rx / 320.f, f.ry / 240.f};
        float x = left + (group_w - row_w) / 2.f;
        const float ry = bottom - row_h;
        for (int i = 1; i < 4; i++) {
            const Button& b = kXYButtons[i];
            const float w = row_h * (b.x1 - b.x0) / (b.y1 - b.y0);
            res.cashew_widgets[i] = {{static_cast<u32>(x), static_cast<u32>(ry), static_cast<u32>(x + w),
                                      static_cast<u32>(ry + row_h)},
                                     Src(b), b.cx / 320.f, b.cy / 240.f, b.rx / 320.f, b.ry / 240.f};
            x += w;
        }
        res.cashew_widget_count = 4;
        return res;
    }

    if ((in_battle) || panel_shown.load()) {
        // Tela de baixo inteira, compacta, no canto (golpes, bolsa, time; ou jogos sem botões medidos)
        res.bottom_screen_enabled = true;
        res.bottom_screen = CornerPanel(top, width, portrait, in_battle ? 0.46f : 0.36f);
        res.bottom_opacity = 0.97f;
    }
    return res;
}

void OnModule(const std::string& name, bool loaded) {
    if (name != "DllBattle") return;
    if (battle.exchange(loaded) != loaded) {
        battle_full.store(false);
        version.fetch_add(1);
    }
}

void TogglePanel() {
    if (battle.load()) {
        battle_full.store(!battle_full.load());
        last_touch.store(NowMs());
    } else {
        panel_shown.store(!panel_shown.load());
    }
    version.fetch_add(1);
}

void OnWidgetTap(unsigned index) {
    if (index < 4 && kXYButtons[index].opens_panel) {
        battle_full.store(true);
        last_touch.store(NowMs());
        version.fetch_add(1);
    }
}

void OnPanelTouch() {
    last_touch.store(NowMs());
}

void Tick() {
    if (battle_full.load() && battle.load() && IsXY(game.load()) &&
        NowMs() - last_touch.load() > std::chrono::duration_cast<std::chrono::milliseconds>(kBackToButtons).count()) {
        battle_full.store(false);
        version.fetch_add(1);
    }
}

std::uint32_t Version() {
    return version.load(std::memory_order_relaxed);
}

void Reset(std::uint64_t program_id) {
    game.store(program_id);
    battle.store(false);
    battle_full.store(false);
    version.fetch_add(1);
}

} // namespace Core::CashewOneScreen
