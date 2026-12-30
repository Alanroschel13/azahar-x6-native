// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace Cashew::XY {
// Non-owning reader of unpacked Gen VI GARC archives. Storage must outlive the returned view.
using Bytes = std::span<const std::uint8_t>;
std::optional<Bytes> File(Bytes archive, unsigned index, unsigned variant = 0);

// Resumo de um GARC inteiro: cada arquivo, quantas variantes (idiomas/versões) e o tamanho da primeira.
// Nulo se o arquivo estiver truncado ou com qualquer tabela inconsistente (nada é lido fora dos limites).
struct Entry {
    unsigned index{};
    unsigned variants{};
    std::uint32_t first_size{};
};
struct Summary {
    unsigned files{};
    std::uint64_t data_bytes{};
    std::vector<Entry> entries;
};
std::optional<Summary> Inspect(Bytes archive);
} // namespace Cashew::XY
