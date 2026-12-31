// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>
#include "xy/xy.h"
#include "xy/pk6.h"
#include "xy/save6.h"

namespace Core::XYBridge {
using namespace Cashew::XY;
constexpr std::array<std::uint32_t, 3> Bases{136331232, 136338160, 136352016};
constexpr unsigned Stride = 580;
constexpr unsigned Prefix = 266;
using Record = std::array<std::uint8_t, Prefix + 44>;

// Plain battle stats, relative to the first PP byte. See docs/XY.md.
inline Member Decode(const Record& bytes) {
    Member m{};
    m.max_hp = bytes[0] | bytes[1] << 8;
    m.hp = bytes[2] | bytes[3] << 8;
    m.level = bytes[10];
    if (bytes[Prefix - 24] > 17 || bytes[Prefix - 23] > 17)
        return {};
    for (unsigned i = 0; i < 4; ++i)
        m.moves[i] = {bytes[Prefix + 14 * i], bytes[Prefix + 14 * i + 1]};
    return m.Valid() ? m : Member{};
}
// Equipe do jogador fora da batalha (PK6 criptografado). Endereço da comunidade (Citra-Tracker).
constexpr std::uint32_t PartyBase = 0x8CE1CE8;
struct PartyLayout {
    unsigned stride, stats;
};
// Tentamos os formatos conhecidos; só aceitamos o que passa na soma de verificação.
constexpr std::array<PartyLayout, 3> PartyLayouts{{{484, 232 + 112}, {484, 232}, {260, 232}}};
// Cópias PK6 da equipe que o jogo monta na batalha, na ordem da batalha (posição 0 = em campo). Endereços da
// comunidade (Citra-Tracker): selvagem e treinador; mesmo espaçamento do time fora da batalha.
constexpr std::array<std::uint32_t, 2> BattleCopyBases{0x08804A70, 0x08803F28};
constexpr unsigned BattleCopyStride = 484;

// Casa cada posição da cópia da batalha com o índice original da equipe pela constante de criptografia (u32 no
// início do PK6). order[p] = k ou -1. Devolve quantas posições casaram, ou -1 se alguma entrada válida da cópia não
// existe na equipe (cópia velha de outra batalha/equipe) ou se a posição 0 não casou.
inline int MapBattleOrder(const std::array<std::optional<std::uint32_t>, 6>& copy,
                          const std::array<std::optional<std::uint32_t>, 6>& party, std::array<int, 6>& order) {
    order.fill(-1);
    int matched = 0;
    std::array<bool, 6> used{};
    for (unsigned p = 0; p < 6; ++p) {
        if (!copy[p])
            break;
        bool found = false;
        for (unsigned k = 0; k < 6 && !found; ++k) {
            if (party[k] && !used[k] && *party[k] == *copy[p]) {
                order[p] = static_cast<int>(k);
                used[k] = found = true;
            }
        }
        if (!found) {
            order.fill(-1);
            return -1;
        }
        ++matched;
    }
    if (order[0] < 0)
        return -1;
    return matched;
}
// Cópias PK6 a ler pelo tipo de batalha aceito nas structs de 580 (índice em Bases): selvagem (0) -> 0x08804A70,
// treinador (1) -> 0x08803F28, multi (2) -> as duas; nenhuma se a base é desconhecida ou ambígua (-1). As duas
// cópias se sobrepõem em 16 bytes e a de treinador pode sobrar válida depois da batalha.
inline std::vector<std::uint32_t> BattleCopiesFor(int base_index) {
    switch (base_index) {
    case 0: return {BattleCopyBases[0]};
    case 1: return {BattleCopyBases[1]};
    case 2: return {BattleCopyBases[0], BattleCopyBases[1]};
    default: return {};
    }
}

// Escolhe a ordem entre as cópias lidas: só aceita se exatamente uma casar com a equipe. Devolve o índice da cópia
// aceita, -1 se nenhuma casou ou -2 se mais de uma casou (order fica toda -1 nos dois casos).
inline int PickBattleOrder(const std::vector<std::array<std::optional<std::uint32_t>, 6>>& copies,
                           const std::array<std::optional<std::uint32_t>, 6>& party, std::array<int, 6>& order) {
    order.fill(-1);
    int which = -1;
    std::array<int, 6> candidate{};
    for (std::size_t i = 0; i < copies.size(); ++i) {
        if (MapBattleOrder(copies[i], party, candidate) <= 0)
            continue;
        if (which >= 0) {
            order.fill(-1);
            return -2;
        }
        which = static_cast<int>(i);
        order = candidate;
    }
    return which;
}
void Update();
} // namespace Core::XYBridge
