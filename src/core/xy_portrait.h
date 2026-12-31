// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace Core::XYIcons {
std::vector<int> Portrait(std::span<const std::uint8_t> model,
                          std::span<const std::uint8_t> textures);
}
