// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Recompilador do Cashew 3DS: ponto de entrada no núcleo.
// Etapa 1 (esta): ao abrir um jogo, o código dele (code.bin já decifrado e carregado) é analisado
// em segundo plano: funções, blocos e tabelas de salto. O resultado vai para o log ("[cashew] recomp")
// e para <pasta do usuário>/cashew/recomp/<title id>.blocks, que a etapa seguinte (tradução para ARM64) lê.
// Nada sai do aparelho: o jogo e o mapa ficam na pasta do próprio usuário.

#pragma once

#include <cstdint>
#include <vector>

namespace CashewRecomp {

struct LoadedCode {
    std::uint64_t program_id = 0;
    std::uint32_t entry = 0;
    std::uint32_t code_addr = 0, code_size = 0;
    std::uint32_t rodata_addr = 0, rodata_size = 0;
    std::uint32_t data_addr = 0, data_size = 0;
    std::vector<std::uint8_t> image; ///< código, rodata e dados em sequência, como o CodeSet guarda
    std::uint32_t rodata_offset = 0, data_offset = 0;
};

/// Chamado quando o processo do jogo foi criado. Fica com a cópia do código e analisa numa thread própria.
void OnGameLoaded(LoadedCode code);

} // namespace CashewRecomp
