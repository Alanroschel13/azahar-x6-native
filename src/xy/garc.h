// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#pragma once
#include <cstdint>
#include <optional>
#include <span>

namespace Cashew::XY {
// Non-owning reader of unpacked Gen VI GARC archives. Storage must outlive the returned view.
using Bytes = std::span<const std::uint8_t>;
std::optional<Bytes> File(Bytes archive, unsigned index, unsigned variant = 0);
} // namespace Cashew::XY
