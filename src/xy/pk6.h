// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace Cashew::XY {
// Um Pokémon do time (formato PK6 do X/Y): 232 bytes criptografados + 22 bytes de status de time (nível, HP).
struct PartyMon {
    unsigned species{}, item{}, level{}, hp{}, max_hp{}, status{};
    unsigned ability{}, nature{}, exp{};
    unsigned characteristic{}, markings{}, shiny{}, tid{}, gender{}, form{}, met_year{}, met_month{}, met_day{}, met_location{}, met_level{}, ball{};
    std::array<unsigned, 5> stats{}; // Ataque, Defesa, Velocidade, At. Esp., Def. Esp. (ordem do PK6)
    std::array<unsigned, 4> moves{}, pp{}, pp_ups{};
    std::string nickname; // UTF-8
    std::string trainer;  // nome do treinador original (OT), UTF-8
};
constexpr std::size_t kBoxSize = 232;
constexpr std::size_t kStatsSize = 22;

// Decifra e confere a soma de verificação. Nulo se o espaço estiver vazio, a soma não bater ou os valores forem
// impossíveis (espécie fora de 1..721, golpe fora de 0..621, nível fora de 1..100, HP maior que o máximo).
std::optional<PartyMon> DecodePK6(std::span<const std::uint8_t, kBoxSize> box,
                                  std::span<const std::uint8_t, kStatsSize> stats);

// Para testes: monta os bytes criptografados de um Pokémon (o inverso de DecodePK6)
void EncodePK6ForTest(const PartyMon& mon, std::uint32_t encryption_constant,
                      std::array<std::uint8_t, kBoxSize>& box, std::array<std::uint8_t, kStatsSize>& stats);
} // namespace Cashew::XY
