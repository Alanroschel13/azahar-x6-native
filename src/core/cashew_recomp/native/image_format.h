// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Formato do arquivo da imagem ARM64 (<title id>.a64) e a conferência completa feita antes de ele virar código
// executável. Sem dependências do Azahar: o runner dos testes usa o mesmo código (ida e volta).

#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "core/cashew_recomp/native/native_abi.h"

namespace CashewRecomp::Native {

struct FileHeader {
    char magic[4];
    std::uint32_t version;
    std::uint64_t program_id;
    std::uint64_t code_hash;
    std::uint32_t code_addr, code_size;
    std::uint32_t image_size, table_offset;
    std::uint32_t entry_count, learned_count;
    std::uint64_t translated, total;
    std::uint64_t created_unix;
};
static_assert(sizeof(FileHeader) == 72);

inline constexpr char kImageMagic[4] = {'C', 'W', '3', 'N'};
inline constexpr std::uint64_t kMaxImage = 128ull << 20;
inline constexpr std::uint32_t kMaxEntries = 1u << 22;
inline constexpr std::uint32_t kMaxLearned = 1u << 20;

/// Tamanhos do cabeçalho (só aritmética em 64 bits, antes de qualquer alocação)
inline bool CheckHeaderSizes(const FileHeader& h, std::uint64_t file_size, std::string* why) {
    const std::uint64_t image_size = h.image_size, entry_count = h.entry_count, learned_count = h.learned_count;
    const std::uint64_t expected = sizeof(FileHeader) + image_size + entry_count * 8 + learned_count * 4;
    const char* bad = nullptr;
    if (std::memcmp(h.magic, kImageMagic, 4) != 0) bad = "assinatura";
    else if (image_size == 0 || image_size > kMaxImage || (image_size & 3) != 0) bad = "tamanho da imagem";
    else if (entry_count > kMaxEntries || learned_count > kMaxLearned) bad = "contagens";
    else if (file_size != expected) bad = "tamanho do arquivo";
    // A tabela começa numa página da imagem (4 palavras de cabeçalho antes dela, ver EmitTable)
    else if (h.table_offset < 16 || ((h.table_offset - 16) & 0xFFF) != 0 || h.table_offset >= image_size) bad = "tabela";
    if (bad && why) *why = bad;
    return bad == nullptr;
}

/// Conteúdo: a tabela de saltos indiretos e cada entrada apontam para dentro da imagem, alinhados
inline bool CheckImageContent(const FileHeader& h, const std::vector<std::uint8_t>& image,
                              const std::vector<std::uint32_t>& entries, std::string* why) {
    auto fail = [&](const char* w) {
        if (why) *why = w;
        return false;
    };
    const std::uint64_t size = image.size();
    if (size != h.image_size || entries.size() != std::uint64_t{h.entry_count} * 2) return fail("tamanhos");
    auto ok_offset = [&](std::uint32_t off) { return (off & 3) == 0 && std::uint64_t{off} + 8 <= size; };
    // Cabeçalho da tabela: deslocamento do hash (32 - log2) e máscara
    std::uint32_t head[2];
    std::memcpy(head, image.data() + h.table_offset - 16, 8);
    const std::uint32_t shift = head[0];
    if (shift < 8 || shift > 28) return fail("cabeçalho da tabela");
    const std::uint32_t log2 = 32 - shift;
    const std::uint64_t slots = std::uint64_t{1} << log2;
    if (head[1] != slots - 1 || std::uint64_t{h.table_offset} + slots * 8 > size) return fail("tamanho da tabela");
    for (std::uint64_t i = 0; i < slots; i++) {
        std::uint32_t slot[2];
        std::memcpy(slot, image.data() + h.table_offset + i * 8, 8);
        if (slot[0] != 0xFFFFFFFFu && !ok_offset(slot[1])) return fail("destino da tabela");
    }
    for (std::size_t i = 0; i < entries.size(); i += 2) {
        if (!ok_offset(entries[i + 1])) return fail("entrada");
    }
    return true;
}

} // namespace CashewRecomp::Native
