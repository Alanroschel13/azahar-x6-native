// Copyright Cashew 3DS Project. GPL-2.0-or-later.
// Formato PK6 (documentado pela comunidade, ex. PKHeX e Citra-Tracker): os 232 bytes depois do cabeçalho de 8
// são XOR com um gerador linear (0x41C64E6D, 0x6073) a partir da constante de criptografia, e os quatro blocos
// de 56 bytes vêm embaralhados conforme ((EC >> 13) & 31) % 24. Os 22 bytes de status usam o mesmo gerador.
#include "pk6.h"
#include <algorithm>

namespace Cashew::XY {
namespace {
constexpr std::size_t kBlock = 56;
constexpr std::uint8_t kPosition[24][4] = {
    {0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 3, 1, 2}, {0, 2, 3, 1}, {0, 3, 2, 1},
    {1, 0, 2, 3}, {1, 0, 3, 2}, {2, 0, 1, 3}, {3, 0, 1, 2}, {2, 0, 3, 1}, {3, 0, 2, 1},
    {1, 2, 0, 3}, {1, 3, 0, 2}, {2, 1, 0, 3}, {3, 1, 0, 2}, {2, 3, 0, 1}, {3, 2, 0, 1},
    {1, 2, 3, 0}, {1, 3, 2, 0}, {2, 1, 3, 0}, {3, 1, 2, 0}, {2, 3, 1, 0}, {3, 2, 1, 0},
};

std::uint16_t U16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t U32(const std::uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
void Put16(std::uint8_t* p, unsigned v) {
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
}

void Crypt(std::uint8_t* data, std::size_t size, std::uint32_t seed) {
    for (std::size_t i = 0; i + 1 < size; i += 2) {
        seed = seed * 0x41C64E6Du + 0x6073u;
        data[i] ^= static_cast<std::uint8_t>(seed >> 16);
        data[i + 1] ^= static_cast<std::uint8_t>(seed >> 24);
    }
}

std::uint16_t Checksum(const std::uint8_t* plain) {
    std::uint16_t sum = 0;
    for (std::size_t i = 8; i < kBoxSize; i += 2) sum = static_cast<std::uint16_t>(sum + U16(plain + i));
    return sum;
}

void AppendUtf8(std::string& out, std::uint32_t c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}
} // namespace

std::optional<PartyMon> DecodePK6(std::span<const std::uint8_t, kBoxSize> box,
                                  std::span<const std::uint8_t, kStatsSize> stats) {
    std::array<std::uint8_t, kBoxSize> enc{};
    std::copy(box.begin(), box.end(), enc.begin());
    const std::uint32_t ec = U32(enc.data());
    if (ec == 0 && U16(enc.data() + 6) == 0) return {}; // espaço vazio
    Crypt(enc.data() + 8, kBoxSize - 8, ec);
    // Desembaralha: o bloco b (A, B, C, D) está na posição kPosition[sv][b]
    std::array<std::uint8_t, kBoxSize> plain = enc;
    const unsigned sv = ((ec >> 13) & 31) % 24;
    for (unsigned b = 0; b < 4; ++b) {
        std::copy_n(enc.data() + 8 + kBlock * kPosition[sv][b], kBlock, plain.data() + 8 + kBlock * b);
    }
    if (Checksum(plain.data()) != U16(plain.data() + 6)) return {};

    std::array<std::uint8_t, kStatsSize> st{};
    std::copy(stats.begin(), stats.end(), st.begin());
    Crypt(st.data(), kStatsSize, ec);

    PartyMon m;
    m.species = U16(plain.data() + 0x08);
    m.exp = U32(plain.data() + 0x10);
    m.ability = plain[0x14];
    m.nature = plain[0x1C];
    m.tid = U16(plain.data() + 0x0C);
    m.shiny = (m.tid ^ U16(plain.data() + 0x0E) ^ U16(plain.data() + 0x18) ^ U16(plain.data() + 0x1A)) < 16;
    m.markings = plain[0x2A] & 63;
    // A maior IV determina a característica. Em empate, começar pelo índice EC % 6.
    const auto ivs = U32(plain.data() + 0x74);
    unsigned best = 0;
    for (unsigned n = 0; n < 6; ++n) {
        const unsigned stat = (ec % 6 + n) % 6;
        const unsigned value = (ivs >> (stat * 5)) & 31;
        if (n == 0 || value > best) {
            best = value;
            m.characteristic = 5 * stat + value % 5;
        }
    }
    m.gender = (plain[0x1D] >> 1) & 3; // 0 macho, 1 fêmea, 2 sem gênero
    m.form = plain[0x1D] >> 3;
    m.met_year = plain[0xD4] ? 2000u + plain[0xD4] : 0u;
    m.met_month = plain[0xD5];
    m.met_day = plain[0xD6];
    m.met_location = U16(plain.data() + 0xDA);
    m.ball = plain[0xDC];
    m.met_level = plain[0xDD] & 0x7F;
    m.item = U16(plain.data() + 0x0A);
    for (unsigned i = 0; i < 4; ++i) {
        m.pp_ups[i] = std::min<unsigned>(3, plain[0x66 + i]);
        m.moves[i] = U16(plain.data() + 0x5A + 2 * i);
        m.pp[i] = plain[0x62 + i];
    }
    auto name = [&](std::size_t at, std::string& out) {
        for (unsigned i = 0; i < 12; ++i) {
            const std::uint16_t c = U16(plain.data() + at + 2 * i);
            if (c == 0) break;
            AppendUtf8(out, c);
        }
    };
    name(0x40, m.nickname);
    name(0xB0, m.trainer);
    // Status do time (a partir de 0xE8): status em 0xE8, nível em 0xEC, HP em 0xF0 e 0xF2
    m.status = st[0];
    m.level = st[0xEC - 0xE8];
    m.hp = U16(st.data() + 0xF0 - 0xE8);
    m.max_hp = U16(st.data() + 0xF2 - 0xE8);
    for (unsigned i = 0; i < 5; ++i)
        m.stats[i] = U16(st.data() + 0xF4 - 0xE8 + 2 * i);
    if (m.species < 1 || m.species > 721) return {};
    for (unsigned mv : m.moves)
        if (mv > 621) return {};
    if (m.level < 1 || m.level > 100 || m.max_hp == 0 || m.hp > m.max_hp || m.nature > 24) return {};
    return m;
}

void EncodePK6ForTest(const PartyMon& mon, std::uint32_t ec, std::array<std::uint8_t, kBoxSize>& box,
                      std::array<std::uint8_t, kStatsSize>& stats) {
    std::array<std::uint8_t, kBoxSize> plain{};
    plain[0] = static_cast<std::uint8_t>(ec);
    plain[1] = static_cast<std::uint8_t>(ec >> 8);
    plain[2] = static_cast<std::uint8_t>(ec >> 16);
    plain[3] = static_cast<std::uint8_t>(ec >> 24);
    Put16(plain.data() + 0x08, mon.species);
    Put16(plain.data() + 0x0A, mon.item);
    Put16(plain.data() + 0x18, mon.shiny ? 15 : 16);
    plain[0x14] = static_cast<std::uint8_t>(mon.ability);
    plain[0x1C] = static_cast<std::uint8_t>(mon.nature);
    for (unsigned i = 0; i < 4; ++i) {
        Put16(plain.data() + 0x5A + 2 * i, mon.moves[i]);
        plain[0x66 + i] = static_cast<std::uint8_t>(mon.pp_ups[i]);
        plain[0x62 + i] = static_cast<std::uint8_t>(mon.pp[i]);
    }
    for (std::size_t i = 0; i < mon.nickname.size() && i < 12; ++i) Put16(plain.data() + 0x40 + 2 * i, static_cast<std::uint8_t>(mon.nickname[i]));
    for (std::size_t i = 0; i < mon.trainer.size() && i < 12; ++i) Put16(plain.data() + 0xB0 + 2 * i, static_cast<std::uint8_t>(mon.trainer[i]));
    Put16(plain.data() + 6, Checksum(plain.data()));
    const unsigned sv = ((ec >> 13) & 31) % 24;
    box = plain;
    for (unsigned b = 0; b < 4; ++b) {
        std::copy_n(plain.data() + 8 + kBlock * b, kBlock, box.data() + 8 + kBlock * kPosition[sv][b]);
    }
    Crypt(box.data() + 8, kBoxSize - 8, ec);
    stats.fill(0);
    stats[0] = static_cast<std::uint8_t>(mon.status);
    stats[0xEC - 0xE8] = static_cast<std::uint8_t>(mon.level);
    Put16(stats.data() + 0xF0 - 0xE8, mon.hp);
    Put16(stats.data() + 0xF2 - 0xE8, mon.max_hp);
    for (unsigned i = 0; i < 5; ++i)
        Put16(stats.data() + 0xF4 - 0xE8 + 2 * i, mon.stats[i]);
    Crypt(stats.data(), kStatsSize, ec);
}
} // namespace Cashew::XY
