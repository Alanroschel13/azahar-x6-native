// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include "save6.h"

namespace Cashew::XY {
namespace {
std::uint16_t U16(const std::uint8_t* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
struct Pouch {
    std::uint32_t offset, slots;
    std::uint16_t max_count;
};
constexpr std::array<Pouch, 5> kPouches{{
    {0x000, 400, 999}, {0x640, 96, 1}, {0x7C0, 106, 1}, {0x968, 64, 999}, {0xA68, 72, 999},
}};
} // namespace

std::optional<Bag> ParseBag(std::span<const std::uint8_t> raw) {
    if (raw.size() < kMyItemSize)
        return {};
    Bag bag;
    unsigned total = 0;
    for (std::size_t p = 0; p < kPouches.size(); ++p) {
        const auto& pouch = kPouches[p];
        for (std::uint32_t i = 0; i < pouch.slots; ++i) {
            const auto* e = raw.data() + pouch.offset + 4 * i;
            const auto id = U16(e), count = U16(e + 2);
            if (id == 0) {
                if (count != 0)
                    return {};
                continue;
            }
            // Item fora da tabela ou quantidade impossível: não é a Bolsa.
            // Itens-chave e TMs guardam quantidade 0 ou 1; os outros bolsos, 1 a 999.
            const bool single = pouch.max_count == 1;
            if (id > 775 || count > 999 || (!single && count == 0))
                return {};
            bag[p].push_back({id, count});
            ++total;
        }
    }
    if (total == 0)
        return {};
    return bag;
}

std::optional<std::array<std::uint8_t, 722>> ParseDex(std::span<const std::uint8_t> raw) {
    if (raw.size() < kZukanSize)
        return {};
    constexpr std::size_t caught = 0x8, seen = 0x68, region = 0x60;
    std::array<std::uint8_t, 722> dex{};
    unsigned any = 0;
    for (unsigned s = 1; s <= 721; ++s) {
        const unsigned bit = s - 1;
        auto flag = [&](std::size_t at) { return (raw[at + bit / 8] >> (bit % 8)) & 1; };
        bool was_seen = false;
        for (unsigned r = 0; r < 4; ++r)
            was_seen |= flag(seen + r * region) != 0;
        if (flag(caught)) {
            dex[s] = 2;
            if (!was_seen)
                return {}; // capturado sem nunca ter sido visto: não é a Pokédex
        } else if (was_seen) {
            dex[s] = 1;
        }
        any += dex[s] != 0;
    }
    if (!any)
        return {};
    return dex;
}

std::string TrainerName(std::span<const std::uint8_t> raw) {
    std::string out;
    if (raw.size() < 0x48 + 26)
        return out;
    for (unsigned i = 0; i < 12; ++i) {
        const std::uint16_t c = U16(raw.data() + 0x48 + 2 * i);
        if (c == 0)
            break;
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
    return out;
}
} // namespace Cashew::XY
