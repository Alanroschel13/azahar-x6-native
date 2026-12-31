// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "core/frontend/framebuffer_layout.h"
#include <optional>
#include "xy/pk6.h"
#include "xy/save6.h"
#include "xy/xy.h"

namespace Core::CashewOneScreen {
Layout::FramebufferLayout MakeLayout(unsigned width, unsigned height, bool portrait);
void OnModule(const std::string& name, bool loaded);
void TogglePanel();
void OnPad(bool x_pressed, bool b_pressed);
// Toque do jogador já em coordenadas da tela de baixo (320x240), a cada leitura do HID (modo menu: X de fechar).
void OnTouch(u32 x, u32 y, bool pressed);
// Modo menu (telas do jogo lado a lado): sai mandando um B ao jogo; só com o campo carregado. Também é o script 20.
bool ExitMenuMode();
void OnWidgetTap(unsigned index, u32 layout_version);
u32 Version();
// Pokémon X/Y em execução (widescreen experimental na GPU).
bool IsXY();
// Layout 16:9 da tela única ativo (X/Y, widescreen ligado, fora dos modos lado a lado): só então a GPU alarga a
// projeção. Atualizado a cada MakeLayout (todo estado que muda o layout muda a versão e refaz o layout).
bool WideActive();
// Toque num widget (botão recortado) ao encostar: false para ignorar (golpes: só o primeiro até a cena mudar).
bool AcceptWidgetTouch(u32 layout_version);
void Reset(u64 program_id);
// Snapshot: [0] cena, [1] revisão, [2] bits, depois 6 x 11 da equipe na batalha (structs de 580, ordem original
// da equipe), [kSnapActive] índice original de quem está em campo (-1 = desconhecido) e
// [kSnapOrder + p] índice original de quem está na posição p da batalha (-1 = inválido).
inline constexpr unsigned kSnapActive = 3 + 6 * 11;
inline constexpr unsigned kSnapOrder = kSnapActive + 1;
using Snapshot = std::array<int, kSnapOrder + 6>;
struct XYInput {
    u32 buttons{}, x{}, y{}, frames{};
    bool exclusive{}; // durante uma sequência automática, os botões físicos não chegam ao jogo
    u32 mask{};       // botões físicos que não chegam ao jogo (A e direcionais com o menu próprio aberto)
};
Snapshot ReadXY();
void UpdateParty(const Cashew::XY::Party& party, u32 stamp);
// Ordem da batalha lida das cópias PK6 da equipe (posição -> índice original pela constante de criptografia).
void UpdateBattleOrder(const std::array<int, 6>& order);
bool RequestXY(int action, u32 stamp);
// Equipe real lida da memória (fora da batalha também), desenhada pela interface nativa.
bool WantsNativeParty();
void UpdateNativeParty(const std::array<std::optional<Cashew::XY::PartyMon>, 6>& party);
std::string ReadNativeParty();
// Bolsa, Pokédex e nome do jogador lidos do save na memória.
void UpdateSave(const Cashew::XY::Bag& bag, const std::optional<std::array<std::uint8_t, 722>>& dex,
                const std::string& trainer, std::optional<u32> config);
std::string ReadSave();
// Ações feitas por baixo na tela escondida do jogo: 1 Salvar, 2 Opções, 3 troca, 4 item no mapa, 5 item na batalha.
bool RunScript(int kind, const std::vector<int>& args);
// Captura da tela de baixo (escondida), pedida por uma etapa da sequência: ícones da equipe e sprite do resumo.
bool WantsCapture();
void OnCapture(std::vector<u32>&& argb); // 320x240, ARGB
// Copia a última captura: out[0] = número da captura, out[1] = etiqueta, depois 320x240 pixels.
bool ReadCapture(std::vector<int>& out);
XYInput PollXY(bool enabled);
// Resumo ao vivo (scripts 10, 11 e 12): o Resumo do jogo fica aberto por baixo e o recorte do modelo 3D animado
// da tela de baixo é capturado a cada quadro. Retângulo em coordenadas 320x240 da tela de baixo.
inline constexpr unsigned kLiveLeft = 42, kLiveTop = 44, kLiveRight = 138, kLiveBottom = 176; // sem Poké Bolas e marcas
inline constexpr unsigned kLiveMaxScale = 2; // na resolução da superfície, até 2x (192x264 por quadro)
bool WantsLive();
void OnLive(std::vector<u32>&& argb, unsigned w, unsigned h); // ARGB, w x h já na orientação da tela
// Último quadro novo: out = {número do quadro, slot, w, h, pixels ARGB...}; false se não há quadro novo
// ou se out (capacity inteiros) não cabe o quadro. Copia direto, sem alocar.
bool ReadLive(int* out, std::size_t capacity);

// Three samples per control, away from the labels. The last group covers Back.
struct Point {
    int x, y;
};
// X/Y (Mauro, 181 quadros reais): mais 9 pontos para separar a tela de golpes da troca, da Bolsa e de outras que também
// têm o botão azul de voltar: A, B (cinza do fundo), C, D (rosa dos golpes), E1..E3 (borda escura da cápsula), J, K
// (verde da troca).
inline constexpr std::array<Point, 24> Probes{{
    {105, 88}, {205, 88}, {133, 127},
    {27, 220}, {56, 226}, {39, 200},
    {138, 223}, {179, 224}, {158, 200},
    {256, 222}, {293, 222}, {275, 199},
    {285, 228}, {298, 208}, {314, 214},
    {80, 30}, {240, 30}, {160, 50}, {160, 145}, {130, 41}, {130, 42}, {130, 43}, {120, 15}, {280, 24},
}};
struct RGB {
    int r, g, b;
};
using Samples = std::array<RGB, Probes.size()>;
bool NeedsSamples();
void Observe(const Samples& pixels, u32 version);
} // namespace Core::CashewOneScreen
