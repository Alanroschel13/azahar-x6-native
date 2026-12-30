// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Cashew::XY {
// Blocos do save do X/Y (mesmos deslocamentos documentados pelo PKHeX, SaveBlockAccessor6XY).
constexpr std::uint32_t kMyItem = 0x00400, kMyItemSize = 0x00B88;
constexpr std::uint32_t kMyStatus = 0x14000, kMyStatusSize = 0x00170;
constexpr std::uint32_t kParty = 0x14200;
constexpr std::uint32_t kZukan = 0x15000, kZukanSize = 0x006A0;
constexpr std::uint32_t kConfig = 0x16200; // opções (ConfigSave6): u32 com velocidade do texto, efeitos, estilo...

struct Item {
    std::uint16_t id{}, count{};
};
// Bolsos: itens, chave, TM/HM, remédios e bagas (PlayerBag6XY).
using Bag = std::array<std::vector<Item>, 5>;
std::optional<Bag> ParseBag(std::span<const std::uint8_t> my_item);

// Pokédex: 0 = nunca visto, 1 = visto, 2 = capturado; índice = número nacional (1..721).
std::optional<std::array<std::uint8_t, 722>> ParseDex(std::span<const std::uint8_t> zukan);

// Nome do jogador no bloco MyStatus (UTF-16 em 0x48), em UTF-8.
std::string TrainerName(std::span<const std::uint8_t> my_status);
} // namespace Cashew::XY
