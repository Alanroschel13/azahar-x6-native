// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Recompilador do Cashew 3DS: ponto de entrada no núcleo.
// Etapa 1 (esta): ao abrir um jogo, o código dele (code.bin já decifrado e carregado) é analisado
// em segundo plano: funções, blocos e tabelas de salto. O resultado vai para o log ("[cashew] recomp")
// e para <pasta do usuário>/cashew/recomp/<title id>.blocks, que a etapa seguinte (tradução para ARM64) lê.
// Nada sai do aparelho: o jogo e o mapa ficam na pasta do próprio usuário.

#pragma once

#include <chrono>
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

/// Etapa 2: há blocos do mapa esperando tradução (leitura barata, para o laço da CPU)
bool PrecompilePending();

/// Etapa 2: traduz blocos do mapa por até `budget_us` microssegundos, se o processo em execução for o jogo
/// do mapa. `compile(pc, thumb)` traduz um bloco e devolve false quando o cache de código não aceita mais.
/// Chamado pela thread da CPU 0 antes de cada rodada do JIT.
template <typename F>
void PrecompileSlice(std::uint64_t running_program_id, std::uint32_t budget_us, F&& compile);

namespace Detail {
struct Target {
    std::uint32_t pc;
    bool thumb;
};
/// Pega os próximos blocos do mapa do jogo `program_id` (vazio se o mapa for de outro jogo ou já acabou)
bool NextTargets(std::uint64_t program_id, std::vector<Target>& out, std::size_t max);
/// Conta o que foi traduzido; `full` quando o cache encheu (o resto fica para o JIT)
void Report(std::size_t done, double ms, bool full);
} // namespace Detail

template <typename F>
void PrecompileSlice(std::uint64_t running_program_id, std::uint32_t budget_us, F&& compile) {
    using clock = std::chrono::steady_clock;
    // No máximo metade do tempo: depois de uma fatia, o jogo roda pelo menos o mesmo tanto antes da próxima
    static clock::time_point next_slice{};
    const auto t0 = clock::now();
    if (t0 < next_slice) return;
    const auto deadline = t0 + std::chrono::microseconds(budget_us);
    std::vector<Detail::Target> batch;
    std::size_t done = 0;
    bool full = false;
    while (!full && clock::now() < deadline && Detail::NextTargets(running_program_id, batch, 64)) {
        for (const Detail::Target& t : batch) {
            if (!compile(t.pc, t.thumb)) {
                full = true;
                break;
            }
            ++done;
        }
    }
    const auto t1 = clock::now();
    next_slice = t1 + (t1 - t0);
    if (done || full) {
        Detail::Report(done, std::chrono::duration<double, std::milli>(t1 - t0).count(), full);
    }
}

} // namespace CashewRecomp
