// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <set>
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/cashew_one_screen.h"

namespace Core::CashewOneScreen {
namespace XY = Cashew::XY;
namespace {
XY::Session session;
XYInput pending;
u32 pending_version{};
bool xy{}, field{}, detail{}, bag{};
std::array<std::optional<XY::PartyMon>, 6> native_party{};
std::string save_text;

// Sequência de toques feita por baixo, na tela do jogo que fica escondida (Salvar, Opções).
// As esperas contam leituras do HID (234 por segundo). Posições medidas na gravação do usuário (320x240).
struct Step {
    XYInput input;
    u32 wait;       // espera depois do toque
    bool end{};     // última etapa: o jogo volta ao campo (Salvar) ou ao menu (Opções)
    bool to_field{};
    bool to_wait{}; // batalha: volta a esperar o próximo turno
    int capture{};  // etiqueta da captura da tela de baixo pedida nesta etapa (0 = nenhuma)
    bool live{};    // Resumo do jogo aberto (script 10): liga a captura contínua do modelo
    bool summary{}; // Resumo do jogo aberto (script 13): mostra as duas telas reais lado a lado
    bool back{};    // toque que volta da Equipe do jogo ao menu do X depois do Resumo (script 13)
};
std::atomic<bool> capture_wanted{false};
int capture_tag{}, captured_tag{};
u32 capture_serial{};
std::vector<u32> capture_pixels;
std::deque<Step> script;
u32 script_wait{};
bool script_active{};
// Resumo ao vivo (scripts 10 a 12). script_quiet: sequência do vivo, que não deixa a interface própria ocupada.
bool live{}, live_opening{}, live_close_after{}, script_quiet{};
// Depois de fechar o Resumo do jogo, até o campo (DllField) voltar a Equipe própria continua na frente.
bool live_restore{};
std::atomic<bool> live_wanted{false};
int live_slot{}, live_frame_slot{};
std::deque<int> live_dirs; // toques da cruz pedidos pelo script 11 (-1 cima, +1 baixo)
u32 live_wait{}, live_skip{}, live_serial{}, live_read{};
u32 live_idle{}; // leituras do HID sem a interface pedir quadro: se passar do limite, fecha o Resumo do jogo
std::vector<u32> live_pixels;
unsigned live_w{}, live_h{};
// Resumo do próprio jogo (script 13): as duas telas reais lado a lado, toque e botões direto ao jogo.
bool game_summary{}, summary_opening{}, summary_back{};
bool status_loaded{}, pokelist_loaded{}; // DllStatus (Resumo) e DllPokeList (Equipe do jogo) carregados
// Modo menu: o X no campo abre o menu do próprio jogo e as duas telas reais aparecem lado a lado, sem sequência
// escondida. O jogador navega o jogo direto (Equipe, Resumo, Bolsa...) e sai pelo B/X no menu do X, pelo X de
// fechar do jogo, pela batalha ou pelo botão da interface (script 20).
bool menu_mode{};
// O modo foi aberto por uma opção do menu nativo (script 21): sai de volta ao menu nativo quando o campo volta.
bool menu_from_native{};
// Último toque do jogador num submenu foi no X vermelho do jogo (fecha tudo até o campo), não na seta de voltar.
bool close_all{};
// Telas que o jogo abre por cima do campo sem descarregá-lo (ex.: Salvar = DllReport). Com alguma delas aberta, o
// B ou o X são do submenu, não fecham o menu do X.
std::set<std::string> over_field;
// Telas do jogo fora do campo e da batalha (PC: DllPCMenu/DllBox; e as outras do mesmo tipo): carregadas sem o
// DllField, mostram as duas telas do jogo lado a lado, como o fallback do FullDex.
std::set<std::string> away_modules;
bool IsAwayModule(const std::string& name) {
    static const std::set<std::string> base{"DllField",    "DllBackGround", "DllBattle",  "DllStartMenu",
                                            "DllTitle",    "DllSequence",   "DllPokeList", "DllStatus",
                                            "DllReport"};
    // Complementos do campo (DllUS*: espelho, Centro Pokémon...; DllFieldEvent*: eventos) não são telas próprias.
    return !base.contains(name) && !name.starts_with("DllUS") && !name.starts_with("DllFieldEvent");
}
bool touch_down{}, touch_held{};
u32 touch_x{}, touch_y{};
constexpr u32 kSecond = 234;
// Quanto tempo um toque fica apertado (leituras do HID). O jogo roda a 30 quadros: 4 leituras (17 ms) às vezes
// caíam entre dois quadros e o toque se perdia, por isso o usuário precisava tocar 2 ou 3 vezes.
constexpr u32 kHold = 14;
Step Tap(u32 x, u32 y, u32 wait) { return {{0, x, y, kHold}, wait}; }
// Depois de ligar o vivo e de cada troca o pedestal fica vazio por um tempo (gravações): ~1 s (60 quadros) descartado.
constexpr u32 kLiveSkip = kSecond;
// Intervalo entre dois toques da cruz: nunca dentro da transição, senão o jogo ignora o toque e o slot dessincroniza.
constexpr u32 kLiveGap = kLiveSkip;
// Other: só no X/Y, uma tela da batalha que não é comando, golpes nem espera (aprender golpe, sim/não, alvo, apelido,
// próximo Pokémon...): aparece a tela do jogo lado a lado, nada fica escondido (como o fallback do FullDex).
enum class View { Field, Waiting, Commands, Moves, Menu, Other };
std::mutex mutex;
std::atomic<u32> version{1};
std::atomic<bool> sampling{false};
bool supported{}, battle{}, manual{}, entered_submenu{};
// Histerese das cenas da batalha (FullDex): a View só muda depois de amostras consecutivas iguais.
View sample_view = View::Field;
unsigned sample_count{};
std::atomic<bool> xy_title{false}, wide_active{false};
// Um botão recortado (comandos ou golpes) já foi tocado nesta cena: os outros toques são ignorados até a cena mudar
// ou passar 1,5 s (se o jogo perdeu o toque, dá para tocar de novo).
bool moves_tapped{};
std::chrono::steady_clock::time_point moves_tapped_at{};
View logged_view = View::Field;
// Batalha: equipe ou Bolsa do próprio jogo lado a lado (script 23), até o jogo voltar a pedir comando.
bool battle_screens{};
std::array<int, 6> battle_order{-1, -1, -1, -1, -1, -1};
View view = View::Field;

void Show(View next) {
    if (view != next) {
        view = next;
        ++version;
        sample_count = 0; // a histerese recomeça a cada troca de cena
        moves_tapped = false;
    }
}

// PC, Caixa e outras telas próprias do jogo fora do campo e da batalha: as duas telas lado a lado.
bool AwayRaw() {
    return xy && !battle && !field && !menu_mode && !game_summary && !script_active && !away_modules.empty();
}
// Só liga depois de ~0,3 s com a condição valendo (fim da batalha, cenas e trocas de mapa não piscam).
u32 away_stable{};
bool AwayScreens() {
    return AwayRaw() && away_stable >= 70;
}

View Detect(const Samples& pixels) {
    auto matches = [&](unsigned group, auto predicate) {
        const auto first = pixels.begin() + group * 3;
        return std::count_if(first, first + 3, predicate);
    };
    const auto blue = [](RGB c) { return c.b > 85 && c.b > c.r + 32 && c.b > c.g + 12; };
    const auto red = matches(0, [](RGB c) { return c.r > 85 && c.r > std::max(c.g, c.b) + 32; });
    const auto orange = matches(1, [](RGB c) { return c.r > 95 && c.r > c.b + 45 && c.g > c.b + 12; });
    const auto green = matches(3, [](RGB c) { return c.g > 75 && c.g > std::max(c.r, c.b) + 16; });
    if (red && ((orange > 0) + (matches(2, blue) > 0) + (green > 0) >= 2))
        return View::Commands;
    if (matches(4, blue) >= 2)
        return View::Moves;
    return View::Waiting;
}

// X/Y. Ordem: comandos > golpes > espera > outra (regra do Mauro, validada em 181 quadros reais, nenhum golpe falso).
// O botão azul de voltar (grupo 4) sozinho nunca basta para golpes: a troca e a Bolsa também o têm. Golpes pedem
// ainda o fundo cinza em A e B, o rosa dos botões em C e D, a borda escura da cápsula em E1..E3 e nada do verde da
// troca em J e K. A espera é a tela de comandos escurecida (~(46,6,7) no LUTAR) ou preta (transição), ou a do Mauro
// (sem voltar, vermelho em C, cinza em A e B, sem cápsula). O resto é "outra" (tela do jogo lado a lado).
View DetectXY(const Samples& pixels) {
    const View v = Detect(pixels);
    // Botão azul de voltar (grupo 4). A tela de comandos tem ali o POKÉMON verde; a Bolsa da batalha tem o vermelho,
    // o amarelo e o azul que o Detect antigo confundia com comandos, mas também tem o voltar azul.
    const auto blue = [](RGB c) { return c.b > 85 && c.b > c.r + 32 && c.b > c.g + 12; };
    const bool back = std::count_if(pixels.begin() + 12, pixels.begin() + 15, blue) >= 2;
    enum : unsigned { A = 15, B, C, D, E1, E2, E3, J, K };
    const auto gray = [](RGB c) {
        const int hi = std::max({c.r, c.g, c.b}), lo = std::min({c.r, c.g, c.b});
        const int mean = (c.r + c.g + c.b) / 3;
        return hi - lo <= 40 && mean >= 140 && mean <= 205;
    };
    const auto pink = [](RGB c) {
        return c.r >= 160 && c.r <= 235 && c.g >= 100 && c.g <= 160 && c.b >= 85 && c.b <= 165 && c.r - c.g >= 35 &&
               std::abs(c.g - c.b) <= 35;
    };
    const auto red = [](RGB c) { return c.r >= 140 && c.g < 100 && c.b < 100 && c.r - c.g >= 75; };
    const auto green = [](RGB c) { return c.g >= 90 && c.g - c.r >= 40 && c.g - c.b >= 40; };
    const auto lum = [](RGB c) { return (c.r + c.g + c.b) / 3; };
    const bool capsule = std::min({lum(pixels[E1]), lum(pixels[E2]), lum(pixels[E3])}) <= 100;
    // Espera do Mauro: a tela de comandos desfocada (sem o texto LUTAR e sem a borda nítida da elipse em E1..E3),
    // que o Detect antigo ainda vê como comandos. Testada antes dos comandos.
    const bool mauro_wait = !back && red(pixels[C]) && gray(pixels[A]) && gray(pixels[B]) && !capsule;
    // Comandos de verdade: os 3 pontos do LUTAR são o vermelho dele (log do aparelho: ~225,120,120) e não há cartões
    // verdes da equipe. A tela "qual Pokémon mandar?" depois de um desmaio passava no Detect antigo com 1 ponto
    // avermelhado e o resto verde.
    const bool fight_red = std::all_of(pixels.begin(), pixels.begin() + 3, [](RGB c) {
        return c.r > 85 && c.r > std::max(c.g, c.b) + 32;
    });
    const bool party_green = green(pixels[0]) || green(pixels[1]) || green(pixels[2]) || green(pixels[J]) ||
                             green(pixels[K]);
    if (v == View::Commands && !back && !mauro_wait && (!fight_red || party_green))
        return View::Other;
    if (v == View::Commands && !back)
        return mauro_wait ? View::Waiting : View::Commands;
    if (back && gray(pixels[A]) && gray(pixels[B]) && pink(pixels[C]) && pink(pixels[D]) && capsule &&
        !green(pixels[J]) && !green(pixels[K]))
        return View::Moves;
    const auto first = pixels.begin(), legacy = pixels.begin() + 15; // pontos da calibração antiga da espera
    const bool dim = std::all_of(first, legacy, [](RGB c) { return std::max({c.r, c.g, c.b}) < 90; });
    const bool dark = std::all_of(pixels.begin(), pixels.end(), [](RGB c) { return std::max({c.r, c.g, c.b}) < 24; });
    const auto dim_red = std::count_if(first, first + 3,
                                       [](RGB c) { return c.r >= 20 && c.r > c.g + 15 && c.r > c.b + 15; });
    return dark || (dim && dim_red >= 2) || mauro_wait ? View::Waiting : View::Other;
}

const char* ViewName(View v) {
    switch (v) {
    case View::Commands: return "comandos";
    case View::Moves: return "golpes";
    case View::Waiting: return "espera";
    case View::Other: return "outra (tela do jogo lado a lado)";
    default: return "?";
    }
}

void LiveOff() {
    live = live_opening = live_close_after = false;
    live_wanted = false;
    live_dirs.clear();
    live_wait = live_skip = live_idle = 0;
    live_pixels.clear();
}

void MenuOff() {
    if (menu_mode)
        ++version;
    menu_mode = menu_from_native = touch_down = close_all = false;
}

void SummaryOff() {
    if (game_summary)
        ++version;
    game_summary = summary_opening = summary_back = false;
}

// Volta da Equipe do jogo ao menu do X que espera um toque (script 13) ainda não aplicado: o usuário saiu de
// tudo pelo X vermelho do jogo, então o toque é cancelado.
void CancelSummaryBack() {
    if (!summary_back)
        return;
    summary_back = false;
    script.clear();
    script_active = script_quiet = false;
    script_wait = 0;
    live_restore = false;
    ++version;
}

// Volta da Equipe do jogo ao menu do X por baixo, depois do Resumo do jogo (script 13). Cada toque espera ~1 s
// (no log real o toque que funcionou veio 1,67 s depois) e só sai se a Equipe do jogo ainda estiver aberta e o
// campo não tiver voltado (decidido em PollXY); até 2 tentativas. A Equipe própria fica na frente (live_restore).
void StartSummaryBack() {
    // Segunda tentativa só 3 s depois: se o primeiro toque pegou mas a Equipe do jogo ainda não descarregou, o
    // segundo cairia no menu do X, onde (295,222) é o botão que fecha o menu.
    Step first = Tap(295, 222, 3 * kSecond), second = Tap(295, 222, kSecond);
    first.back = second.back = true;
    script.clear();
    script.push_back({{}, kSecond});
    script.push_back(first);
    script.push_back(second);
    script.push_back({{}, kSecond / 4, true, false});
    script_active = script_quiet = true;
    script_wait = 0;
    summary_back = live_restore = true;
    ++version;
}

// Fecha o Resumo do jogo por baixo: volta duas vezes (Resumo, Equipe) até o menu do X, como o fim do script 7.
void StartLiveClose() {
    const u32 settle = live_skip; // resto da transição de uma troca recente: o toque não pode cair nela
    LiveOff();
    script.clear();
    if (settle)
        script.push_back({{}, settle});
    script.push_back(Tap(295, 222, kSecond * 3 / 2));
    script.push_back(Tap(295, 222, kSecond));
    script.push_back({{}, kSecond / 4, true, false});
    script_active = script_quiet = true;
    live_restore = true;
    script_wait = 0;
    ++version;
}
} // namespace

Layout::FramebufferLayout MakeLayout(unsigned width, unsigned height, bool portrait) {
    std::scoped_lock lock(mutex);
    // Widescreen experimental (X/Y): a tela de cima em 16:9 no modo normal; a projeção 3D é alargada na GPU
    // (video_core/pica/cashew_widescreen.h). O modo lado a lado abaixo não muda.
    const bool wide = xy && Settings::values.cashew_widescreen.GetValue();
    const unsigned w = wide ? std::min(width, height * 16 / 9) : std::min(width, height * 5 / 3);
    const unsigned h = wide ? std::min(height, (width * 9 + 8) / 16) : std::min(height, (width * 3 + 2) / 5);
    wide_active = wide && !(game_summary || menu_mode || battle_screens || AwayScreens());
    const unsigned x = (width - w) / 2;
    const unsigned y = portrait ? 0 : (height - h) / 2;
    Layout::FramebufferLayout res{width, height, true, false, {x, y, x+w, y+h}, {}, true, false};
    res.cashew_version = version.load();
    if (!w || !h)
        return res;

    if (xy && (game_summary || menu_mode || battle_screens || AwayScreens())) {
        // Modo menu e Resumo do próprio jogo: tela de cima (400x240) à esquerda e a de baixo (320x240) à direita, mesma
        // altura, juntas 720x240 na maior escala que cabe em toda a largura. O toque na direita vai ao jogo.
        const unsigned tw = width * 240 <= height * 720 ? width : height * 3;
        const unsigned th = tw / 3;
        const unsigned left = (width - tw) / 2, top = portrait ? 0 : (height - th) / 2;
        const unsigned split = left + tw * 400 / 720;
        res.top_screen = {left, top, split, top + th};
        res.bottom_screen_enabled = true;
        res.bottom_screen = {split, top, left + tw, top + th};
        return res;
    }

    if (xy && battle && (view == View::Moves || view == View::Commands)) {
        // Golpes da batalha como no FullDex: os 4 botões de golpe e o voltar recortados da tela de baixo do jogo e
        // postos no canto inferior direito da tela de cima, no lugar das barras nativas (400x240 da tela de cima,
        // retângulos do XYOverlay). O toque num deles vai para (mask_cx, mask_cy) na tela de baixo (emu_window).
        // Recortes medidos (Mauro, 320x240, +-2 px): botões em cápsula (raio = metade da altura); os de fora são
        // cortados pela borda da tela. O voltar é um quarto de círculo no canto: recorte inteiro, toque em (298,220).
        auto put = [&](float l, float t, float r, float b, float sx, float sy, float ex, float ey, float tx, float ty,
                       bool capsule) {
            auto& item = res.cashew_widgets[res.cashew_widget_count++];
            // Widescreen: o overlay centraliza 400x240 numa área de 426,7x240; os botões rentes à direita andam a folga
            // inteira (2 x (426,7 - 400) / 2) para continuar rentes à borda, como o edgeShift do XYOverlay.
            const float units = wide ? 240.f * 16.f / 9.f : 400.f, shift = units - 400.f;
            item.dst = {x + static_cast<unsigned>((l + shift) * w / units), y + static_cast<unsigned>(t * h / 240),
                        x + static_cast<unsigned>((r + shift) * w / units), y + static_cast<unsigned>(b * h / 240)};
            item.src = {sx / 320, sy / 240, ex / 320, ey / 240};
            item.mask_cx = tx / 320; // destino do toque
            item.mask_cy = ty / 240;
            // Cápsula desenhada (máscara) e área de toque em cápsula nos golpes; o voltar fica sem máscara.
            item.mask_rx = capsule ? (ex - sx) / 640 : 0;
            item.mask_ry = capsule ? (ey - sy) / 480 : 0;
            item.capsule = capsule;
        };
        if (view == View::Commands) {
            // Comandos da batalha como no FullDex: LUTAR, BOLSA, FUGIR e POKÉMON recortados da tela de baixo, com a
            // máscara elíptica/circular medida (Mauro); o recorte de cada um é o retângulo do botão visível. O destino
            // mantém a proporção do recorte dentro da caixa (centrado, rente embaixo). O toque vai ao ponto seguro.
            struct Command {
                float l, t, r, b;          // caixa na tela de cima (400x240)
                float sx, sy, ex, ey;      // recorte (320x240)
                float cx, cy, rx, ry;      // elipse do botão (320x240)
                float tx, ty;              // toque
            };
            constexpr std::array<Command, 4> commands{{
                {298.f, 150.f, 394.f, 209.f, 47.f, 35.f, 273.f, 174.f, 160.f, 104.5f, 113.f, 69.5f, 160.f, 104.f},
                {298.f, 212.f, 329.f, 234.f, 0.f, 178.f, 87.f, 240.f, 31.f, 234.f, 56.f, 56.f, 44.f, 213.f},
                {330.5f, 212.f, 361.5f, 234.f, 111.f, 190.f, 208.f, 240.f, 159.5f, 238.f, 48.5f, 48.5f, 160.f, 218.f},
                {363.f, 212.f, 394.f, 234.f, 233.f, 178.f, 320.f, 240.f, 289.f, 234.f, 56.f, 56.f, 276.f, 213.f},
            }};
            for (const auto& c : commands) {
                const float bw = c.r - c.l, bh = c.b - c.t, aspect = (c.ex - c.sx) / (c.ey - c.sy);
                // Unidades da tela de cima não são quadradas em pixels só no widescreen esticado; a proporção é a do
                // layout 5:3 (1 unidade = 1 pixel do jogo), como as caixas do XYOverlay.
                const float fw = std::min(bw, bh * aspect), fh = fw / aspect;
                const float l = c.l + (bw - fw) / 2, t = c.b - fh;
                put(l, t, l + fw, c.b, c.sx, c.sy, c.ex, c.ey, c.tx, c.ty, false);
                auto& item = res.cashew_widgets[res.cashew_widget_count - 1];
                item.mask_cx = c.cx / 320;
                item.mask_cy = c.cy / 240;
                item.mask_rx = c.rx / 320;
                item.mask_ry = c.ry / 240;
                item.touch_x = c.tx / 320;
                item.touch_y = c.ty / 240;
                item.exact_mask = true;
            }
            return res;
        }
        struct Button {
            float l, t, r, b, sx, sy, ex, ey;
        };
        constexpr std::array<Button, 4> moves{{
            // Altura 26,5 = 73,5 * 57 / 158: a mesma proporção do recorte (sem esticar).
            {244.f, 180.f, 317.5f, 206.5f, 0.f, 41.f, 158.f, 98.f},
            {320.5f, 180.f, 394.f, 206.5f, 161.f, 41.f, 320.f, 98.f},
            {244.f, 209.f, 317.5f, 235.5f, 0.f, 101.f, 158.f, 159.f},
            {320.5f, 209.f, 394.f, 235.5f, 161.f, 101.f, 320.f, 159.f},
        }};
        for (const auto& m : moves)
            put(m.l, m.t, m.r, m.b, m.sx, m.sy, m.ex, m.ey, (m.sx + m.ex) / 2, (m.sy + m.ey) / 2, true);
        put(352.f, 165.f, 394.f, 177.f, 255.f, 196.f, 320.f, 240.f, 298.f, 220.f, false);
        return res;
    }
    // X/Y: a tela de baixo nunca aparece. Equipe e golpes são redesenhados pela interface nativa.
    // Só a Bolsa e a troca na batalha ainda usam a tela do jogo, até ganharem a versão nativa.
    if (xy && (view != View::Menu || !bag))
        return res;
    if (view == View::Menu) {
        // Native touch menu centred over the playfield. Preserve the full 320:240 touch domain.
        const unsigned mh = std::max(1u, h * 9 / 10);
        const unsigned mw = std::min(w, mh * 4 / 3);
        const unsigned left = x + (w - mw) / 2, top = y + (h - mh) / 2;
        res.bottom_screen_enabled = true;
        res.bottom_screen = {left, top, left + mw, top + mh};
        return res;
    }
    if (view != View::Commands && view != View::Moves)
        return res;

    // Positions in a 400x240 playfield. Keep the right edge clear of Android ABXY.
    const unsigned edge = portrait ? x + w : std::min(x + w, width * 81 / 100);
    auto add = [&](unsigned left, unsigned top, unsigned right, unsigned bottom,
                   float sx, float sy, float ex, float ey) {
        auto& item = res.cashew_widgets[res.cashew_widget_count++];
        item.dst = {edge - (400-left)*w/400, y + top*h/240,
                    edge - (400-right)*w/400, y + bottom*h/240};
        item.src = {sx/320, sy/240, ex/320, ey/240};
        item.mask_cx = (sx+ex)/640;
        item.mask_cy = (sy+ey)/480;
        item.mask_rx = (ex-sx)/640;
        item.mask_ry = (ey-sy)/480;
        item.capsule = view == View::Moves && res.cashew_widget_count <= 4;
    };
    if (view == View::Commands) {
        add(286, 135, 385, 191, 47, 36, 273, 172);
        add(275, 196, 312, 233, 9, 179, 78, 240);
        add(317, 196, 354, 233, 124, 181, 196, 240);
        add(359, 196, 396, 233, 242, 179, 311, 240);
    } else {
        add(242, 121, 317, 152, 0, 42, 158, 99);
        add(320, 121, 395, 152, 162, 42, 320, 99);
        add(242, 155, 317, 186, 0, 102, 158, 159);
        add(320, 155, 395, 186, 162, 102, 320, 159);
        add(359, 194, 395, 230, 271, 194, 320, 240);
    }
    return res;
}

void OnModule(const std::string& name, bool loaded) {
    {
        std::scoped_lock lock(mutex);
        // Uma tela nova do jogo abriu depois do toque (ex.: Resumo a partir da Equipe): o toque não fechou tudo.
        if (loaded && name != "DllField")
            close_all = false;
        // Lista fechada, confirmada no aparelho: o Salvar (DllReport) abre por cima do campo sem descarregá-lo.
        // Outros módulos ficam carregados junto com o campo sem ser menu (ex.: DllUSMirror) e não podem contar.
        if (name == "DllReport") {
            if (loaded)
                over_field.insert(name);
            else
                over_field.erase(name);
        }
        if (IsAwayModule(name)) {
            if (loaded)
                away_modules.insert(name);
            else
                away_modules.erase(name);
            ++version; // o layout muda (lado a lado ou não)
        }
    }
    if (name == "DllStatus" || name == "DllPokeList") {
        std::scoped_lock lock(mutex);
        const bool status = name == "DllStatus";
        (status ? status_loaded : pokelist_loaded) = loaded;
        if (!xy || loaded)
            return;
        if (!status) {
            CancelSummaryBack(); // a Equipe do jogo fechou antes do toque: nada a voltar
            if (game_summary && !status_loaded)
                SummaryOff();
            return;
        }
        if (!game_summary)
            return;
        // O Resumo do jogo fechou (B ou voltar). Se a Equipe do jogo ficou aberta, volta dela ao menu do X por
        // baixo; a Equipe própria continua na frente até o campo voltar (live_restore).
        SummaryOff();
        if (pokelist_loaded && !battle)
            StartSummaryBack();
        return;
    }
    if (name == "DllField") {
        std::scoped_lock lock(mutex);
        if (loaded)
            away_modules.clear(); // voltou ao campo: um módulo que sobrou carregado não conta mais
        if (xy && menu_mode) {
            // No modo menu o campo descarrega e volta com os submenus do jogo. Aberto pelo menu nativo, o campo que
            // volta é a opção voltando ao menu do X do jogo: volta ao menu nativo (view Menu, máscara de novo).
            field = loaded;
            if (loaded && menu_from_native) {
                // X vermelho num submenu (Equipe, Bolsa...): o jogo fechou tudo e está no campo, com o menu do X
                // fechado. Senão (seta de voltar ou B) a opção voltou ao menu do X: menu nativo de novo.
                const bool to_field = close_all;
                MenuOff();
                if (to_field) {
                    detail = bag = false;
                    Show(View::Field);
                }
            }
            return;
        }
        if (xy && loaded && (game_summary || summary_back)) {
            // O campo voltou com o Resumo do jogo na frente (X vermelho do jogo): sai de tudo, volta ao campo.
            CancelSummaryBack();
            SummaryOff();
            field = false; // segue o caminho normal abaixo: Equipe própria fechada, campo
        }
        const bool restoring = live_restore;
        if (loaded)
            live_restore = false;
        if (xy && script_active) {
            // Abrir a Equipe ou a Bolsa do jogo descarrega o campo por um instante: faz parte da sequência.
            field = loaded;
            return;
        }
        if (xy && live) {
            // O campo mudou sem sequência com o Resumo do jogo aberto: fecha o Resumo por garantia.
            field = loaded;
            StartLiveClose();
            return;
        }
        if (xy && loaded && restoring && !battle) {
            // O campo voltou depois de uma sequência de volta já terminada: era o menu do X, a Equipe própria segue.
            field = true;
            ++version;
            return;
        }
        if (xy && field != loaded) {
            field = loaded;
            detail = bag = false;
            pending = {};
            if (!battle) Show(View::Field);
            ++version;
        }
        return;
    }
    if (name != "DllBattle")
        return;
    std::scoped_lock lock(mutex);
    if (battle == loaded)
        return;
    battle = loaded;
    if (xy && loaded) session.party = {};
    pending = {};
    script.clear();
    script_active = script_quiet = false;
    LiveOff();
    SummaryOff();
    MenuOff();
    battle_screens = false;
    battle_order.fill(-1);
    sample_count = 0;
    live_restore = false;
    detail = bag = false;
    sampling = supported && battle;
    manual = false;
    Show(!battle ? View::Field : supported ? View::Waiting : View::Menu);
    ++version;
}

void TogglePanel() {
    std::scoped_lock lock(mutex);
    if (xy)
        return; // No X/Y o menu nativo abre pelo X; não existe mais painel da tela de baixo.
    detail = bag = false;
    manual = view != View::Menu;
    Show(manual ? View::Menu : battle ? View::Waiting : View::Field);
}

void OnPad(bool x_pressed, bool b_pressed) {
    std::scoped_lock lock(mutex);
    if (!supported || script_active || game_summary || battle_screens)
        return; // durante a sequência automática os botões não chegam ao jogo (ver PollXY); no Resumo do jogo
                // eles são do jogo
    if (xy && !battle && menu_mode) {
        // O botão já chegou ao jogo. Aberto pelo menu nativo, o B/X nunca sai: pode estar voltando de uma tela que
        // não descarrega o campo; a volta é pelo campo que carrega ou pelo "‹ Menu" (script 22). No modo direto
        // (script 20), B ou X no menu do X o fecham.
        if (menu_from_native && b_pressed)
            close_all = false; // o B depois do toque volta um passo, não fecha tudo
        if (!menu_from_native && (x_pressed || b_pressed) && field && over_field.empty()) {
            MenuOff();
            Show(View::Field);
        }
        return;
    }
    // Fora do modo menu: o X no campo abre o menu nativo (o menu do X do jogo abre escondido atrás).
    if (b_pressed && view == View::Menu) {
        if (xy && detail && !battle && bag) {
            // B fecha a Bolsa do jogo e volta ao menu.
            detail = bag = false;
            ++version;
            return;
        }
        // Na Equipe nativa o menu do jogo continua aberto atrás; o B do jogo o fecha, então fechamos tudo.
        detail = bag = false;
        manual = false;
        Show(battle ? View::Waiting : View::Field);
    } else if (x_pressed && !battle) {
        detail = bag = manual = false;
        Show(view == View::Menu ? View::Field : View::Menu);
    }
}

void OnWidgetTap(unsigned index, u32 layout_version) {
    std::scoped_lock lock(mutex);
    if (version != layout_version || view != View::Commands)
        return;
    if (index == 1 || index == 3) {
        manual = entered_submenu = false;
        // X/Y: BOLSA e POKÉMON são as telas do próprio jogo, lado a lado (como o script 23).
        if (xy && battle)
            battle_screens = true;
        Show(View::Menu);
    }
}

bool NeedsSamples() {
    return sampling.load();
}

void Observe(const Samples& pixels, u32 stamp) {
    std::scoped_lock lock(mutex);
    if (!sampling || stamp != version || manual)
        return;
    const View raw = xy ? DetectXY(pixels) : Detect(pixels);
    // Histerese (FullDex): 4 amostras iguais seguidas para trocar de cena; 2 quando o jogo volta a pedir comando
    // com as telas do jogo lado a lado (script 23), para os comandos nativos voltarem logo.
    if (raw != sample_view) {
        sample_view = raw;
        sample_count = 0;
    }
    ++sample_count;
    // "Outra" pede mais amostras (~1/3 s): transições, botões deslizando e fades não abrem o lado a lado à toa.
    const unsigned need = raw == View::Commands && battle_screens ? 2 : raw == View::Other ? 10 : 4;
    if (sample_count < need)
        return;
    const View next = raw;
    if (xy) {
        if (next != logged_view) {
            logged_view = next;
            std::string dump;
            for (std::size_t i = 0; i < pixels.size(); ++i)
                dump += fmt::format(" ({},{})={},{},{}", Probes[i].x, Probes[i].y, pixels[i].r, pixels[i].g, pixels[i].b);
            LOG_INFO(Core, "[cashew] batalha: cena {}; amostras{}", ViewName(next), dump);
        }
        if (view == View::Menu && !entered_submenu) {
            // Logo depois do toque em BOLSA/POKÉMON: os últimos quadros de comando ainda aparecem.
            if (next == View::Commands) {
                // O jogo perdeu o toque em BOLSA/POKÉMON: ~1 s só de comandos, volta à batalha integrada.
                if (battle_screens && sample_count >= 40) {
                    battle_screens = false;
                    Show(View::Commands);
                    ++version;
                }
                return;
            }
            entered_submenu = true;
        }
        if (next == View::Other) {
            // Tela da batalha não reconhecida: a tela do jogo lado a lado, entrada livre (sai com comando, golpes ou
            // espera).
            if (!battle_screens) {
                battle_screens = entered_submenu = true;
                Show(View::Menu);
                ++version;
            }
            return;
        }
        Show(next);
        if (battle_screens) {
            battle_screens = false;
            ++version;
        }
        return;
    }
    if (view == View::Menu) {
        // Ignore the last command frames while Bag/Party is opening.
        if (next != View::Commands)
            entered_submenu = true;
        if (!entered_submenu || next != View::Commands)
            return;
    }
    Show(next);
    // O jogo voltou a pedir comando: a equipe/Bolsa do jogo (script 23) fechou, volta à batalha integrada.
    battle_screens = false;
}

u32 Version() {
    return version.load();
}

bool IsXY() {
    return xy_title.load();
}

bool WideActive() {
    return wide_active.load();
}

bool AcceptWidgetTouch(u32 layout_version) {
    std::scoped_lock lock(mutex);
    if (!xy || !battle || (view != View::Moves && view != View::Commands) || layout_version != version)
        return true;
    const auto now = std::chrono::steady_clock::now();
    if (moves_tapped && now - moves_tapped_at < std::chrono::milliseconds(1500))
        return false;
    moves_tapped = true;
    moves_tapped_at = now;
    return true;
}

void Reset(u64 id) {
    std::scoped_lock lock(mutex);
    xy = XY::Supported(id);
    xy_title = xy;
    wide_active = false;
    sample_count = 0;
    moves_tapped = false;
    field = detail = bag = false;
    over_field.clear();
    away_modules.clear();
    away_stable = 0;
    pending = {};
    script.clear();
    script_active = script_quiet = false;
    script_wait = 0;
    LiveOff();
    SummaryOff();
    MenuOff();
    battle_screens = false;
    battle_order.fill(-1);
    status_loaded = pokelist_loaded = false;
    live_restore = false;
    capture_wanted = false;
    capture_pixels.clear();
    const auto revision = session.revision;
    session = {};
    native_party = {};
    save_text.clear();
    session.revision = revision + 1;
    supported = id == 0x0004000000055D00 || id == 0x0004000000055E00 ||
                id == 0x000400000011C400 || id == 0x000400000011C500;
    sampling = false;
    battle = manual = false;
    view = View::Field;
    ++version;
}
// The Android host exposes semantic actions, never screen or memory addresses, to the UI.
static void RefreshScene() {
    using XY::Scene;
    Scene next = Scene::Hidden;
    // Abrir a Equipe e o Resumo do jogo descarrega o campo (DllField): enquanto o Resumo ao vivo ou a sequência
    // dele correm por baixo, a Equipe própria continua na frente.
    const bool here = field || live || live_opening || live_restore || game_summary || menu_mode ||
                      (script_active && script_quiet);
    if (xy && here && !battle && !manual)
        next = view == View::Menu ? (detail ? Scene::Detail : Scene::Menu) : Scene::Field;
    if (AwayScreens())
        next = Scene::Detail; // PC/Caixa etc.: a interface recebe o estado (bit 8) e fica transparente
    if (xy && battle) {
        if (view == View::Commands) next = Scene::Commands;
        if (view == View::Moves) next = Scene::Moves;
        if (view == View::Menu) next = Scene::Detail;
    }
    session.Enter(next);
}

void UpdateParty(const XY::Party& party, [[maybe_unused]] u32 stamp) {
    std::scoped_lock lock(mutex);
    // A versão muda durante a troca (cenas da batalha); a amostra continua valendo, então não é descartada.
    if (xy && battle)
        session.party = party;
}

void UpdateBattleOrder(const std::array<int, 6>& order) {
    std::scoped_lock lock(mutex);
    if (xy && battle)
        battle_order = order;
}

Snapshot ReadXY() {
    std::scoped_lock lock(mutex);
    RefreshScene();
    Snapshot out{};
    out[0] = static_cast<int>(session.scene);
    out[1] = static_cast<int>(session.revision);
    // As sequências do Resumo ao vivo correm por baixo sem deixar a interface própria ocupada.
    // Bit 3: telas do próprio jogo na frente (modo menu ou Resumo do jogo; a interface própria fica transparente).
    // Bit 4: campo carregado (no modo menu, dá para sair: script 20).
    out[2] = battle | (bag << 1) | ((script_active && !script_quiet) << 2) | ((game_summary || menu_mode) << 3) |
             ((field && over_field.empty()) << 4); // pode sair para o mapa (menu do X na frente)
    if (battle_screens || AwayScreens())
        out[2] |= 8;
    // Quem está em campo não é conhecido: a cópia PK6 da batalha não é reordenada na troca (log do aparelho), então
    // k e a ordem ficam -1 e o bloco do ativo (out[3..13]) vai zerado na batalha. Os golpes da batalha são os botões
    // do próprio jogo recortados da tela de baixo (MakeLayout, view Moves). battle_order fica só no log.
    out[kSnapActive] = -1;
    for (unsigned p = 0; p < 6; ++p)
        out[kSnapOrder + p] = -1;
    for (unsigned i = 0; i < session.party.size(); ++i) {
        const unsigned at = 3 + i * 11;
        if (battle && i == 0)
            continue;
        const auto& m = session.party[i];
        out[at] = m.level;
        out[at + 1] = m.hp;
        out[at + 2] = m.max_hp;
        for (unsigned j = 0; j < 4; ++j) {
            out[at + 3 + j * 2] = m.moves[j].pp;
            out[at + 4 + j * 2] = m.moves[j].max_pp;
        }
    }
    return out;
}

bool RequestXY(int action, u32 stamp) {
    using XY::Action;
    std::scoped_lock lock(mutex);
    RefreshScene();
    const auto a = static_cast<Action>(action);
    if (xy && (game_summary || menu_mode || battle_screens || AwayScreens()))
        return false; // a tela do jogo está na frente: a entrada vai direto a ele
    if (xy && (live || live_opening || summary_opening)) {
        // Com o Resumo do jogo aberto por baixo, só a saída da Equipe própria passa: fecha o Resumo antes.
        if (a != Action::Back || !session.Accepts(a, stamp) || view != View::Menu || !detail || bag || battle)
            return false;
        if (live_opening || summary_opening)
            live_close_after = true;
        else
            StartLiveClose();
        detail = false;
        RefreshScene();
        return true;
    }
    if (!xy || pending.frames || script_active || !session.Accepts(a, stamp))
        return false;
    switch (a) {
    case Action::Open: pending = {1u << 10, 0, 0, kHold}; break;
    case Action::Close: pending = {1u << 1, 0, 0, kHold}; break;
    case Action::Party:
        // Equipe nativa: nada é enviado ao jogo; a interface desenha o time lido da memória.
        detail = true;
        break;
    case Action::Bag:
        detail = bag = true;
        pending = {0, 79u, 120, kHold}; // BAG no menu do X (gravação do usuário)
        ++version;
        break;
    case Action::Original:
        if (xy) {
            // Pokédex, Salvar e Opções ainda não têm versão nativa: mostra o menu do jogo até o B.
            detail = bag = true;
            ++version;
            break;
        }
        manual = true;
        detail = bag = false;
        break;
    case Action::Fight: pending = {0, 160, 104, kHold}; break;
    case Action::Items: pending = {0, 44, 213, kHold}; break;
    case Action::Escape: pending = {0, 160, 216, kHold}; break;
    case Action::Switch: pending = {0, 276, 213, kHold}; break;
    case Action::Back:
        if (view == View::Menu && detail && !bag && !battle) {
            detail = false; // Sai da Equipe nativa; nada vai ao jogo.
            RefreshScene();
            return true;
        }
        if (view != View::Moves) return false;
        pending = {0, 298, 220, kHold};
        break;
    default: {
        const unsigned i = action - static_cast<int>(Action::Move1);
        pending = {0, i % 2 ? 241u : 79u, i / 2 ? 131u : 70u, kHold};
        break;
    }
    }
    if (a == Action::Items || a == Action::Switch) {
        // Troca e Bolsa da batalha ainda passam pela tela do jogo, até ganharem a versão nativa.
        manual = entered_submenu = false;
        bag = true;
        Show(View::Menu);
        ++version;
    }
    pending_version = version.load();
    RefreshScene();
    return true;
}

XYInput PollXY(bool enabled) {
    std::scoped_lock lock(mutex);
    if (AwayRaw()) {
        if (away_stable < 70 && ++away_stable == 70)
            ++version; // agora sim: telas do jogo lado a lado
    } else if (away_stable) {
        const bool was = away_stable >= 70;
        away_stable = 0;
        if (was)
            ++version;
    }
    if (script_active && !pending.frames) {
        if (!enabled || !xy) {
            script.clear();
            LiveOff();
            SummaryOff();
        } else if (script_wait) {
            --script_wait;
            return {};
        }
        if (script.empty()) {
            script_active = script_quiet = false;
            ++version;
        } else {
            const Step step = script.front();
            script.pop_front();
            pending = step.input;
            script_wait = step.wait;
            if (step.capture) {
                capture_tag = step.capture;
                capture_wanted = true;
            }
            pending_version = version.load();
            if (step.live) {
                live_opening = false;
                if (live_close_after) {
                    StartLiveClose(); // o Resumo próprio fechou enquanto o do jogo abria
                } else {
                    live = live_wanted = true;
                    live_wait = 0;
                    live_skip = kLiveSkip;
                    live_pixels.clear();
                }
            }
            if (step.summary) {
                summary_opening = false;
                if (live_close_after) {
                    StartLiveClose(); // o Resumo próprio fechou enquanto o do jogo abria
                } else if (status_loaded) {
                    game_summary = true;
                    ++version; // relayout: as duas telas do jogo lado a lado
                } else if (pokelist_loaded) {
                    StartSummaryBack(); // o SUMMARY não abriu e o jogo ficou na Equipe: volta ao menu do X
                }
                // sem Resumo nem Equipe do jogo: a sequência termina e a Equipe própria continua
            }
            if (step.back) {
                if (pokelist_loaded && !field) {
                    summary_back = false; // o toque saiu: o campo que voltar agora é o fim da sequência
                } else {
                    // A Equipe do jogo já fechou (ou o campo voltou): nada a tocar, encerra a sequência. Sem nenhum
                    // toque dado foi o X vermelho do jogo: o campo que voltar fecha a Equipe própria também.
                    if (summary_back)
                        live_restore = false;
                    pending = {};
                    script.clear();
                    script_wait = 0;
                    summary_back = false;
                }
            }
            if (step.end) {
                script.clear();
                script_wait = step.wait;
                script.push_back({{}, 0});
                if (step.to_field) {
                    detail = bag = false;
                    Show(View::Field);
                }
                if (step.to_wait)
                    Show(View::Waiting);
            }
        }
    }
    if (live) {
        if (!enabled || !xy || battle || view != View::Menu || bag) {
            LiveOff(); // a cena saiu do menu ou da Equipe: o jogo já não está no Resumo
        } else {
            if (live_skip)
                --live_skip;
            // Proteção: a interface pede quadro a cada ~32 ms com o Resumo aberto. Se parar de pedir por 5 s
            // (Resumo próprio fechado por um caminho imprevisto), fecha o Resumo do jogo para nada ficar preso.
            if (++live_idle > 5 * kSecond && !script_active) {
                StartLiveClose(); // segue a leitura normal: a entrada continua exclusiva (sequência ativa)
            }
            if (live_wait) {
                --live_wait;
            } else if (!script_active && !pending.frames && !live_dirs.empty()) {
                // Troca de integrante no Resumo do jogo pela cruz. O jogo dá a volta (último -> primeiro).
                const int dir = live_dirs.front();
                live_dirs.pop_front();
                int count = 0;
                while (count < 6 && native_party[count])
                    ++count;
                if (count > 1) {
                    pending = {dir < 0 ? 1u << 6 : 1u << 7, 0, 0, kHold};
                    pending_version = version.load();
                    live_slot = ((live_slot + dir) % count + count) % count;
                    live_skip = kLiveSkip;
                    live_wait = kLiveGap;
                }
            }
        }
    }
    // Proteção: Resumo do jogo ligado sem o Resumo nem a Equipe do jogo carregados não existe; desliga.
    if (game_summary && (!enabled || !xy || battle || (!status_loaded && !pokelist_loaded)))
        SummaryOff();
    if (!enabled || !xy || (!pending.buttons && !script_active && pending_version != version))
        pending = {};
    auto result = pending;
    // No Resumo ao vivo nenhum botão físico chega ao jogo (o B o tiraria do Resumo escondido); a cruz do
    // script 11 passa porque vem em buttons.
    result.exclusive = script_active || live;
    // Com o menu próprio aberto no campo, o menu do X do jogo fica aberto e escondido atrás.
    // O A e os direcionais iriam para ele (abrindo a Equipe do jogo, que só tem fundo verde em cima).
    if (xy && field && !battle && view == View::Menu && !bag && !game_summary && !menu_mode)
        result.mask = 0x1u | 0xF0u | 0x800u | 0xF0000000u; // A, cruz, Y e direções do analógico
    if (pending.frames && --pending.frames == 0)
        pending = {};
    return result;
}

bool WantsNativeParty() {
    std::scoped_lock lock(mutex);
    return xy && (battle || view == View::Menu);
}

void UpdateNativeParty(const std::array<std::optional<XY::PartyMon>, 6>& party) {
    std::scoped_lock lock(mutex);
    if (party[0])
        native_party = party;
}

// Uma linha por Pokémon: espécie, nível, HP, HP máx., status, golpes (4), PP (4), apelido e treinador, separados por TAB.
std::string ReadNativeParty() {
    std::scoped_lock lock(mutex);
    std::string out;
    for (const auto& m : native_party) {
        if (!m)
            break;
        std::string name;
        for (const char c : m->nickname)
            if (c != '\t' && c != '\n') name += c;
        out += std::to_string(m->species) + '\t' + std::to_string(m->level) + '\t' + std::to_string(m->hp) + '\t' +
               std::to_string(m->max_hp) + '\t' + std::to_string(m->status);
        for (const auto v : m->moves) out += '\t' + std::to_string(v);
        for (const auto v : m->pp) out += '\t' + std::to_string(v);
        std::string trainer;
        for (const char c : m->trainer)
            if (c != '\t' && c != '\n') trainer += c;
        out += '\t' + name + '\t' + trainer;
        out += '\t' + std::to_string(m->item) + '\t' + std::to_string(m->ability) + '\t' + std::to_string(m->nature) +
               '\t' + std::to_string(m->exp);
        for (const auto v : m->stats) out += '\t' + std::to_string(v);
        for (const auto v : {m->tid, m->gender, m->met_year, m->met_month, m->met_day, m->met_location, m->met_level,
                             m->ball, m->form, m->shiny, m->characteristic, m->markings,
                             m->pp_ups[0], m->pp_ups[1], m->pp_ups[2], m->pp_ups[3]})
            out += '\t' + std::to_string(v);
        out += '\n';
    }
    return out;
}

void UpdateSave(const XY::Bag& bag, const std::optional<std::array<std::uint8_t, 722>>& dex, const std::string& trainer,
                std::optional<u32> config) {
    std::string out = config ? "cfg\t" + std::to_string(*config) + '\n' : std::string{};
    out += "name\t";
    for (const char c : trainer)
        if (c != '\t' && c != '\n') out += c;
    out += '\n';
    if (dex) {
        unsigned seen = 0, caught = 0;
        std::string flags;
        for (unsigned s = 1; s <= 721; ++s) {
            seen += (*dex)[s] != 0;
            caught += (*dex)[s] == 2;
            flags += static_cast<char>('0' + (*dex)[s]);
        }
        out += "dex\t" + std::to_string(seen) + '\t' + std::to_string(caught) + '\t' + flags + '\n';
    }
    for (std::size_t p = 0; p < bag.size(); ++p)
        for (const auto& item : bag[p])
            out += "bag\t" + std::to_string(p) + '\t' + std::to_string(item.id) + '\t' + std::to_string(item.count) + '\n';
    std::scoped_lock lock(mutex);
    save_text = std::move(out);
}

std::string ReadSave() {
    std::scoped_lock lock(mutex);
    return save_text;
}

bool WantsCapture() {
    return capture_wanted.load();
}

void OnCapture(std::vector<u32>&& argb) {
    std::scoped_lock lock(mutex);
    if (!capture_wanted || argb.size() != 320 * 240)
        return;
    capture_wanted = false;
    capture_pixels = std::move(argb);
    captured_tag = capture_tag;
    ++capture_serial;
}

bool WantsLive() {
    return live_wanted.load();
}

void OnLive(std::vector<u32>&& argb, unsigned w, unsigned h) {
    std::scoped_lock lock(mutex);
    // Quadros da transição (pedestal vazio ou o Pokémon anterior) são descartados.
    if (!live || live_skip || !w || !h || argb.size() != static_cast<std::size_t>(w) * h)
        return;
    live_pixels = std::move(argb);
    live_w = w;
    live_h = h;
    live_frame_slot = live_slot;
    ++live_serial;
}

bool ReadLive(int* out, std::size_t capacity) {
    std::scoped_lock lock(mutex);
    live_idle = 0;
    if (!out || live_pixels.empty() || live_serial == live_read || capacity < 4 + live_pixels.size())
        return false;
    live_read = live_serial;
    out[0] = static_cast<int>(live_serial);
    out[1] = live_frame_slot;
    out[2] = static_cast<int>(live_w);
    out[3] = static_cast<int>(live_h);
    std::copy(live_pixels.begin(), live_pixels.end(), out + 4);
    return true;
}

bool ReadCapture(std::vector<int>& out) {
    std::scoped_lock lock(mutex);
    if (capture_pixels.size() != 320 * 240)
        return false;
    out.resize(2 + capture_pixels.size());
    out[0] = static_cast<int>(capture_serial);
    out[1] = captured_tag;
    std::copy(capture_pixels.begin(), capture_pixels.end(), out.begin() + 2);
    return true;
}

namespace {
// Cartões da Equipe do jogo (gravação do usuário): duas colunas; a direita fica 10 pontos mais baixa.
std::pair<u32, u32> PartyCard(unsigned slot) {
    return {slot % 2 ? 240u : 78u, (slot % 2 ? 38u : 28u) + 65u * (slot / 2)};
}
Step Capture(int tag, u32 wait) {
    Step s{{}, wait};
    s.capture = tag;
    return s;
}
} // namespace

// Sai do modo menu pela interface ("✕ Mapa"): volta à tela única; com o menu do X na frente também o fecha com B.
static bool ExitMenu() {
    if (!xy || !menu_mode || battle || script_active || pending.frames)
        return false;
    // Saída garantida: sempre sai do modo. Só manda o B ao jogo quando ele fecha o menu do X (campo carregado e
    // sem Salvar aberto); num submenu ou no Salvar o B seria do submenu, então só volta à tela única.
    if (field && over_field.empty()) {
        pending = {1u << 1, 0, 0, kHold};
        pending_version = version.load();
    }
    MenuOff();
    Show(View::Field);
    return true;
}

bool ExitMenuMode() {
    std::scoped_lock lock(mutex);
    return ExitMenu();
}

void OnTouch(u32 x, u32 y, bool pressed) {
    std::scoped_lock lock(mutex);
    if (pressed) {
        if (!touch_held) {
            // Só o ponto onde o dedo encostou conta: um arrasto que termina no X de fechar não fecha.
            touch_held = true;
            touch_down = menu_mode;
            touch_x = x;
            touch_y = y;
        }
        return;
    }
    touch_held = false;
    if (!touch_down)
        return;
    touch_down = false;
    // Nos submenus do jogo (campo descarregado) o X vermelho fica em x 243..268 da barra de baixo (Equipe, Resumo,
    // Bolsa; gravações do usuário) e a seta de voltar em 283..308. Guarda qual foi o último toque.
    if (xy && menu_mode && !field)
        close_all = touch_x >= 240 && touch_x <= 272 && touch_y >= 210;
    // Ao soltar no X de fechar do menu do X do jogo (o jogo fecha o menu sozinho): volta à tela única.
    if (xy && menu_mode && field && over_field.empty() && !battle && touch_x >= 284 && touch_x <= 314 &&
        touch_y >= 212) {
        MenuOff();
        detail = bag = false;
        Show(View::Field);
    }
}

bool RunScript(int kind, const std::vector<int>& args) {
    std::scoped_lock lock(mutex);
    if (!xy)
        return false;
    if (kind == 20)
        return ExitMenu();
    if (kind == 22 && battle_screens) {
        // "‹ Voltar" na batalha: um B curto fecha a grade da equipe/Bolsa do jogo; espera (Waiting) até o Observe
        // ver o jogo pedindo comando de novo, aí os comandos nativos voltam.
        if (pending.frames || script_active)
            return false;
        battle_screens = false;
        Show(View::Waiting);
        ++version;
        pending = {1u << 1, 0, 0, kHold};
        pending_version = version.load();
        return true;
    }
    if (kind == 22) {
        // "‹ Menu": volta do modo aberto pelo menu nativo ao menu nativo, sem mandar nada ao jogo (o menu do X do
        // jogo está aberto atrás). Só com o campo carregado e sem o Salvar aberto.
        if (!menu_mode || !menu_from_native || !field || !over_field.empty() || battle)
            return false;
        MenuOff();
        Show(View::Menu);
        RefreshScene();
        return true;
    }
    if (kind == 11) {
        // Resumo ao vivo: cima (-1) ou baixo (+1). Enfileira mesmo durante a abertura; PollXY espaça os toques.
        if (!(live || live_opening) || args.empty() || (args[0] != -1 && args[0] != 1) || live_dirs.size() >= 6)
            return false;
        live_dirs.push_back(args[0]);
        return true;
    }
    if (kind == 12) {
        // Fecha o Resumo do jogo. Se ainda está abrindo, fecha logo que abrir (nunca fica preso no Resumo).
        if (live_opening || summary_opening) {
            live_close_after = true;
            live_dirs.clear();
            return true;
        }
        if (!live)
            return script_active && script_quiet; // já está fechando
        StartLiveClose();
        RefreshScene();
        return true;
    }
    if (script_active || pending.frames || live || game_summary || menu_mode)
        return false;
    if (kind == 21) {
        // Opção do menu do X do jogo escolhida no menu nativo: um toque no botão e as telas do jogo aparecem lado a
        // lado na hora (modo menu). 0 POKÉMON, 1 POKÉDEX, 2 BAG, 3 cartão, 5 OPTIONS (4 SAVE é o script 1).
        constexpr std::array<std::pair<u32, u32>, 6> items{{{79, 60}, {235, 60}, {79, 120}, {235, 120}, {}, {235, 180}}};
        if (args.empty() || args[0] < 0 || args[0] > 5 || args[0] == 4 || battle || !field || view != View::Menu ||
            bag || !over_field.empty())
            return false;
        const auto [x, y] = items[static_cast<std::size_t>(args[0])];
        detail = false;
        menu_mode = menu_from_native = true;
        touch_down = false;
        ++version;
        pending = {0, x, y, kHold};
        pending_version = version.load();
        RefreshScene();
        return true;
    }
    if (kind == 23) {
        // Batalha: POKÉMON (0) ou BAG (1) do próprio jogo, como no FullDex. Um toque e as telas do jogo aparecem lado a
        // lado com a entrada livre; a troca e o item são feitos no jogo. Sai quando o jogo volta a pedir comando
        // (Observe), pelo "‹ Voltar" (script 22) ou no fim da batalha. (Os antigos scripts 3 e 5, toques escondidos
        // na grade do jogo, saíram: a ordem da grade é a da batalha e errava o Pokémon.)
        if (!battle || view != View::Commands || args.empty() || (args[0] != 0 && args[0] != 1))
            return false;
        manual = entered_submenu = false;
        battle_screens = true;
        Show(View::Menu);
        ++version;
        pending = args[0] == 0 ? XYInput{0, 276, 213, kHold} : XYInput{0, 44, 213, kHold};
        pending_version = version.load();
        RefreshScene();
        return true;
    }
    // Salvar, Opções e itens no mapa: só com o menu do X do jogo aberto atrás do menu nativo, no campo.
    // Da Equipe própria (detail sem bag) só as sequências da Equipe (6 a 9); o menu do X do jogo está aberto atrás.
    if (battle || !field || view != View::Menu || bag || (detail && kind < 6))
        return false;
    if (kind == 13) {
        // Resumo do próprio jogo: Equipe, o Pokémon e SUMMARY. Com o jogo já no Resumo (2,5 s) as duas telas reais
        // aparecem lado a lado e toque e botões vão direto ao jogo. A Equipe própria continua aberta atrás.
        if (args.empty() || args[0] < 0 || args[0] > 5)
            return false;
        const auto [cx, cy] = PartyCard(static_cast<unsigned>(args[0]));
        script.clear();
        script.push_back(Tap(79, 60, kSecond * 3 / 2));
        script.push_back(Tap(cx, cy, kSecond));
        script.push_back(Tap(275, 103, kSecond * 5 / 2));
        Step on{{}, 0};
        on.summary = true;
        script.push_back(on);
        LiveOff();
        SummaryOff();
        summary_opening = true;
        script_active = script_quiet = true;
        script_wait = 0;
        ++version;
        RefreshScene();
        return true;
    }
    if (kind == 10) {
        // Resumo ao vivo: Equipe, o Pokémon e SUMMARY, como o script 7, mas fica no Resumo do jogo. Depois de
        // 2,5 s parado nele liga a captura contínua. A Equipe própria continua aberta (detail não muda).
        if (args.empty() || args[0] < 0 || args[0] > 5)
            return false;
        const auto [cx, cy] = PartyCard(static_cast<unsigned>(args[0]));
        script.clear();
        script.push_back(Tap(79, 60, kSecond * 3 / 2));
        script.push_back(Tap(cx, cy, kSecond));
        script.push_back(Tap(275, 103, kSecond * 5 / 2));
        Step on{{}, 0};
        on.live = true;
        script.push_back(on);
        LiveOff();
        live_opening = true;
        live_slot = args[0];
        script_active = script_quiet = true;
        script_wait = 0;
        ++version;
        RefreshScene();
        return true;
    }
    script.clear();
    if (kind == 1) {
        // Salvar: SAVE no menu do X, espera o texto, toca YES e espera gravar. O jogo fecha o menu.
        script.push_back(Tap(79, 180, 2 * kSecond));
        script.push_back(Tap(275, 80, 6 * kSecond));
        script.push_back({{}, kSecond / 2, true, true});
    } else if (kind == 2) {
        // Opções: OPTIONS, setas de cada linha (velocidade do texto, efeitos, estilo), CONFIRM e Yes.
        script.push_back(Tap(235, 180, kSecond * 3 / 2));
        constexpr u32 rows[] = {60, 90, 120};
        for (std::size_t r = 0; r < args.size() && r < 3; ++r) {
            const int d = std::clamp(args[r], -2, 2);
            for (int k = 0; k < std::abs(d); ++k)
                script.push_back(Tap(d > 0 ? 306 : 152, rows[r], kSecond / 3));
        }
        script.push_back(Tap(137, 226, kSecond));
        script.push_back(Tap(285, 76, 2 * kSecond));
        script.push_back({{}, kSecond / 2, true, false});
    } else if (kind == 6) {
        // Ícones da equipe: abre a Equipe do jogo por baixo, captura a tela e volta ao menu do X.
        script.push_back(Tap(79, 60, kSecond * 3 / 2));
        script.push_back(Capture(100, kSecond / 2));
        script.push_back(Tap(295, 222, kSecond));
        script.push_back({{}, kSecond / 4, true, false});
    } else if (kind == 7) {
        // Sprite do resumo: Equipe, o Pokémon, SUMMARY, espera o modelo aparecer, captura e volta duas vezes.
        if (args.empty() || args[0] < 0 || args[0] > 5)
            return false;
        const auto [cx, cy] = PartyCard(static_cast<unsigned>(args[0]));
        script.push_back(Tap(79, 60, kSecond * 3 / 2));
        script.push_back(Tap(cx, cy, kSecond));
        script.push_back(Tap(275, 103, kSecond * 5 / 2));
        script.push_back(Capture(200 + args[0], kSecond / 2));
        script.push_back(Tap(295, 222, kSecond * 3 / 2));
        script.push_back(Tap(295, 222, kSecond));
        script.push_back({{}, kSecond / 4, true, false});
    } else if (kind == 8 || kind == 9) {
        // MOVE (8) ou ITEMS (9) da Equipe do jogo: o botão, os dois Pokémon e volta ao menu do X.
        if (args.size() < 2 || args[0] < 0 || args[0] > 5 || args[1] < 0 || args[1] > 5 || args[0] == args[1])
            return false;
        const auto [ax, ay] = PartyCard(static_cast<unsigned>(args[0]));
        const auto [bx, by] = PartyCard(static_cast<unsigned>(args[1]));
        script.push_back(Tap(79, 60, kSecond * 3 / 2));
        script.push_back(Tap(kind == 8 ? 40 : 110, 222, kSecond * 2 / 3));
        script.push_back(Tap(ax, ay, kSecond * 2 / 3));
        script.push_back(Tap(bx, by, kSecond * 3 / 2));
        script.push_back(Tap(295, 222, kSecond));
        script.push_back({{}, kSecond / 4, true, false});
    } else if (kind == 4) {
        // Item no mapa: BAG, aba do bolso, item na lista, USE, o Pokémon, e volta ao menu do X.
        if (args.size() < 3 || args[0] < 0 || args[0] > 4 || args[1] < 0 || args[1] > 5 || args[2] < -1 || args[2] > 5)
            return false;
        script.push_back(Tap(79, 120, kSecond * 3 / 2));
        script.push_back(Tap(16 + 32 * static_cast<u32>(args[0]), 18, kSecond / 2));
        script.push_back(Tap(235, 28 + 30 * static_cast<u32>(args[1]), kSecond * 3 / 4));
        script.push_back(Tap(275, 133, kSecond));
        if (args[2] >= 0)
            script.push_back(Tap(60, 52 + 33 * static_cast<u32>(args[2]), 3 * kSecond));
        script.push_back(Tap(305, 222, kSecond));
        script.push_back({{}, kSecond / 4, true, false});
    } else {
        return false;
    }
    script_active = true;
    script_wait = 0;
    detail = bag = false;
    ++version;
    RefreshScene();
    return true;
}
} // namespace Core::CashewOneScreen
