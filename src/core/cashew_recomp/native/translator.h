// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Recompilador do Cashew 3DS, etapa 4: traduz o código ARM11 (ARMv6K, ARM e Thumb) do jogo para ARM64,
// antes de jogar, bloco a bloco, a partir do mapa da etapa 1. O resultado é uma imagem independente de
// posição que o executor carrega e roda direto na CPU do celular. O que o tradutor ainda não cobre sai
// do código nativo e volta para o dynarmic, na instrução exata.

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace CashewRecomp::Native {

struct BlockRange {
    std::uint32_t start = 0;
    std::uint32_t end = 0; ///< primeiro byte depois do bloco
    bool thumb = false;
};

struct Input {
    std::uint32_t code_addr = 0;
    std::span<const std::uint8_t> code; ///< o .text como está na memória do jogo
    std::vector<BlockRange> blocks;
    std::function<void(float)> progress; ///< opcional: 0 a 1, chamado de tempos em tempos
};

struct Entry {
    std::uint32_t key = 0;    ///< PC | Thumb
    std::uint32_t offset = 0; ///< começo do bloco na imagem (depois da checagem de ciclos)
};

struct Stats {
    std::uint64_t guest_instructions = 0; ///< instruções dos blocos
    std::uint64_t translated = 0;         ///< viraram ARM64
    std::uint64_t exits = 0;              ///< blocos que terminam numa instrução não coberta
    std::map<std::string, std::uint32_t> uncovered; ///< tipo de instrução -> quantas vezes
    std::uint32_t blocks = 0;
};

struct Image {
    std::vector<std::uint8_t> code; ///< trampolim, blocos, stubs e tabela de entradas
    std::uint32_t table_offset = 0; ///< tabela hash: {u32 chave, u32 deslocamento} * 2^table_log2
    std::uint32_t table_log2 = 0;
    std::vector<Entry> entries;     ///< ordenadas pela chave
    Stats stats;
};

/// Traduz. Devolve false (com `error`) se a imagem não puder ser feita; nesse caso o jogo roda no dynarmic.
bool Translate(const Input& input, Image& out, std::string* error);

/// A mesma função de espalhamento que o código gerado usa na tabela de entradas
inline std::uint32_t HashKey(std::uint32_t key, std::uint32_t log2) {
    return ((key ^ (key >> 15)) * 0x9E3779B1u) >> (32 - log2);
}

} // namespace CashewRecomp::Native
