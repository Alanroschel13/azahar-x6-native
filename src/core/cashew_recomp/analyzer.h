// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Analisador estático do código de um jogo de 3DS (ARM11, ARMv6K: modos ARM e Thumb).
// Primeira peça do recompilador: acha as funções e os blocos do code.bin sem executar nada.
// Não depende do resto do emulador, para poder ser testado no computador.

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace CashewRecomp {

/// Um segmento do programa já carregado na memória do 3DS
struct Segment {
    std::uint32_t addr = 0;
    std::span<const std::uint8_t> bytes;
};

struct Program {
    Segment code;                  ///< .text (executável)
    std::vector<Segment> data;     ///< .rodata e .data: lidos para achar ponteiros de função
    std::uint32_t entry = 0;       ///< ponto de entrada; bit 0 ligado = Thumb
    std::vector<std::uint32_t> extra_entries; ///< entradas conhecidas de antemão (patches, símbolos)
};

/// De onde veio a certeza de que um endereço começa uma função
enum class Origin : std::uint8_t {
    Entry,       ///< ponto de entrada do programa
    Call,        ///< alvo de BL / BLX
    Pointer,     ///< endereço guardado num literal do código (carregado e chamado por registrador)
    DataPointer, ///< endereço guardado em .rodata/.data (tabelas de funções, vtables)
    Tail,        ///< alvo de B incondicional que é outra função (começa com PUSH {.., LR} ou é saltado por várias)
    Prologue,    ///< começo típico de função (PUSH {.., LR}) num trecho ainda sem explicação
    Gap,         ///< código válido logo no começo de um trecho sem explicação (função que ninguém chama)
    Extra,
};

struct Block {
    std::uint32_t start = 0;
    std::uint32_t end = 0; ///< primeiro byte depois do bloco
};

struct Function {
    std::uint32_t start = 0;
    bool thumb = false;
    Origin origin = Origin::Call;
    std::vector<Block> blocks;  ///< ordenados por endereço
    std::uint32_t size = 0;     ///< soma dos blocos, em bytes
};

struct JumpTable {
    std::uint32_t at = 0;       ///< instrução que salta pela tabela
    std::uint32_t table = 0;    ///< início da tabela
    std::uint32_t count = 0;
};

struct Result {
    std::vector<Function> functions;  ///< ordenadas por endereço
    std::vector<JumpTable> jump_tables;
    std::uint32_t code_bytes = 0;     ///< tamanho do .text
    std::uint32_t covered_bytes = 0;  ///< bytes marcados como instrução
    std::uint32_t data_bytes = 0;     ///< bytes marcados como literal dentro do .text
    std::uint32_t rejected = 0;       ///< candidatos a função descartados (não eram código)
    std::uint32_t indirect_jumps = 0; ///< saltos por registrador que não são retorno nem tabela

    /// Fração do .text explicada (instrução ou literal), de 0 a 1
    double Coverage() const;
};

Result Analyze(const Program& program);

struct BlockStart {
    std::uint32_t pc;
    bool thumb;
};

/// Onde o dynarmic começa um bloco, para traduzir antes: o começo de cada bloco do mapa e, em ARM,
/// cada instrução em que a condição muda (o dynarmic corta o bloco ali). Em ordem de endereço.
std::vector<BlockStart> PrecompileTargets(const Program& program, const Result& result);

/// Resumo de uma linha, para o log
std::string Summary(const Result& result);

} // namespace CashewRecomp
