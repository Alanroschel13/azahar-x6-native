// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#pragma once
#include <array>
#include <cstdint>
#include "xy/xy.h"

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
void Update();
} // namespace Core::XYBridge
