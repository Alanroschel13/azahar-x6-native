// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Peças internas do tradutor: o gerador de ARM64 e as ajudas que as instruções do ARM11 usam.

#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>
#include <oaknut/oaknut.hpp>
#include "core/cashew_recomp/native/native_abi.h"
#include "core/cashew_recomp/native/translator.h"

namespace CashewRecomp::Native {

using namespace oaknut::util;
using oaknut::Label;
using oaknut::WReg;
using oaknut::XReg;

/// Tipos de acesso do caminho lento (um stub compartilhado para cada)
enum class Mem : int { R8, R16, R32, S8, S16, R64, W8, W16, W32, W64, Count };

/// Resultado da tradução de uma instrução
enum class Step {
    Next,        ///< segue para a próxima instrução
    End,         ///< o fluxo já foi desviado (salto, saída)
    Unsupported, ///< não coberta: sai para o dynarmic nesta instrução (nada foi emitido)
};

inline constexpr WReg T0 = W15, T1 = W16, T2 = W17;   // rascunho; T1 = endereço / PC de saída
inline constexpr XReg XT0 = X15, XT1 = X16, XT2 = X17;
inline constexpr WReg S0 = W19, S1 = W20, S2 = W21, S3 = W22, S4 = W23, S5 = W24, S6 = W25, S7 = W26;
inline constexpr XReg XS0 = X19, XS1 = X20, XS2 = X21, XS3 = X22, XS4 = X23, XS5 = X24, XS6 = X25, XS7 = X26;
inline constexpr XReg Xticks = X27, Xpages = X28, Xctx = X29;

inline WReg G(unsigned r) {
    return WReg{static_cast<int>(r)};
}
inline XReg GX(unsigned r) {
    return XReg{static_cast<int>(r)};
}

class Emitter {
public:
    Emitter(const Input& in, Image& out);

    bool Run(std::string* error);

    // ---- usadas pelas instruções ----
    std::vector<std::uint32_t> words; ///< a imagem, palavra a palavra (antes de `code`)
    oaknut::VectorCodeGenerator code;

    /// Código frio (caminho lento) emitido no fim do bloco atual
    void Cold(std::function<void()> f) {
        cold.push_back(std::move(f));
    }

    /// Vai para o bloco `key` (pela checagem de ciclos) ou sai para o dynarmic se ele não estiver na imagem
    void JumpTo(std::uint32_t key);
    /// Sai do código nativo; o dynarmic continua em `key`
    void ExitTo(std::uint32_t key);
    /// Salto indireto: T1 tem a chave exata (PC | Thumb)
    void JumpIndirectKey();
    /// Salto indireto com troca de modo (BX, LDR PC, POP {PC}): T1 tem o valor escrito no PC
    void JumpIndirectInterwork();

    /// Carrega da memória do 3DS. `addr` é sempre T1. O valor vai para `dst` (pode ser um registrador do ARM11).
    void Load(Mem kind, WReg dst);
    void Load64(XReg dst);
    /// Grava na memória do 3DS. `addr` é T1.
    void Store(Mem kind, WReg value);
    void Store64(XReg value);

    /// N e Z do resultado; C = carry do deslocador (em T2, 0/1) ou o C antigo; V antigo
    void SetNZC(WReg result, bool carry_unchanged);
    /// N e Z do resultado, C e V antigos (multiplicações com S)
    void SetNZ(WReg result) {
        SetNZC(result, true);
    }
    void SetNZ64(XReg result);

    /// Lê uma palavra do .text na hora da tradução (literais), se o endereço estiver no código
    /// Literais do .text viram constantes no código? Não: o LDR_RO do 3DS reescreve o .text ao ligar os módulos
    /// CRO (e cheats ou patches podem fazer o mesmo), e uma constante copiada antes ficaria velha. Ler em tempo
    /// de execução custa uma carga da memória e é sempre certo.
    static constexpr bool kFoldLiterals = false;
    bool ReadCode32(std::uint32_t addr, std::uint32_t& value) const;
    bool ReadCode16(std::uint32_t addr, std::uint32_t& value) const;
    bool ReadCode8(std::uint32_t addr, std::uint32_t& value) const;

    void Uncovered(const std::string& what) {
        uncovered_kind = what;
    }

    /// A instrução foi uma chamada (BL/BLX) que pode não ter desviado: a seguinte começa um pedaço novo (é para lá que a
    /// função chamada volta)
    void SplitAfter() {
        split_after = true;
    }

    // Estado da instrução atual
    std::uint32_t pc = 0;
    bool thumb = false;

private:
    friend struct ArmTranslator;
    friend struct ThumbTranslator;

    const Input& in;
    Image& out;
    std::vector<std::function<void()>> cold;
    std::string uncovered_kind;
    bool bug = false;
    bool split_after = false;
    // Primeira instrução de um pedaço que sai no próprio PC (SVC): o pedaço não pode ser entrada
    std::uint32_t piece_key = 0xFFFFFFFF;
    bool at_piece_start = false, self_exit = false;
    std::unordered_map<std::uint32_t, Label*> piece_labels; ///< pedaços criados por divisão (chave -> rótulo)

    Label image_start, exit_label, lookup_label, lookup_interwork_label, table_label;
    Label stubs[static_cast<int>(Mem::Count)];
    std::unordered_map<std::uint32_t, std::size_t> block_index; ///< chave -> índice em `in.blocks`
    std::vector<Label> checks;
    std::vector<bool> entry_ok;
    struct ExtraEntry {
        std::uint32_t key;
        Label* check;
        bool ok;
    };
    std::deque<Label> extra_checks; ///< deque: os rótulos não mudam de endereço
    std::vector<ExtraEntry> extra_entries;

    void EmitTrampoline();
    void EmitExitAndLookup();
    void EmitStubs();
    void EmitBlock(std::size_t i);
    bool EmitPiece(const BlockRange& b, Label& check, bool& ok);
    void EmitTable();
    Step TranslateOne(std::uint32_t& next_pc, std::uint32_t& ticks);
};

/// ARM: uma instrução. `insn` já lida.
Step TranslateArm(Emitter& e, std::uint32_t insn);
/// Thumb: uma instrução (ou o par BL/BLX). Ajusta `size` (2 ou 4).
Step TranslateThumb(Emitter& e, std::uint32_t first, std::uint32_t second, bool has_second, unsigned& size);
/// VFP (coprocessadores 10 e 11) no formato ARM; Thumb não tem VFP no ARMv6.
Step TranslateVfp(Emitter& e, std::uint32_t insn);

/// Condição do ARM11 -> do ARM64 (mesma codificação)
inline oaknut::Cond ArmCond(unsigned c) {
    return static_cast<oaknut::Cond>(c);
}

} // namespace CashewRecomp::Native
