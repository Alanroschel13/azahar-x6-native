// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Recompilador do Cashew 3DS, etapa 4: o contrato entre o ARM64 gerado pelo tradutor e o executor.
//
// Registradores do ARM64 dentro do código traduzido:
//   W0-W14   registradores R0-R14 do ARM11 (sempre neles, de uma função para outra)
//   NZCV     as flags N, Z, C e V do ARM11 (os dois têm o mesmo significado)
//   X15-X17  rascunho; W16 também leva endereços para o caminho lento e o PC de saída
//   X19-X26  rascunho (salvos pelo trampolim)
//   X27      ciclos restantes (com sinal); sai quando fica negativo no começo de um bloco
//   X28      tabela de páginas do 3DS (u8* por página de 4 KB; nulo = caminho lento)
//   X29      ponteiro para Ctx
//   X30      rascunho (os stubs do caminho lento são chamados com BL)
// Os registradores VFP do ARM11 ficam em Ctx::ext (memória), no mesmo formato do dynarmic (ExtRegs).
// O código é independente de posição: os helpers em C++ são chamados pelos ponteiros de Ctx, e a tabela
// de entradas é achada com ADRP. Por isso a imagem pode ser gravada no disco e carregada em qualquer endereço
// alinhado a 4 KB.

#pragma once

#include <cstddef>
#include <cstdint>

namespace CashewRecomp::Native {

struct Ctx;

using Read8Fn = std::uint32_t (*)(Ctx*, std::uint32_t addr);
using Read16Fn = std::uint32_t (*)(Ctx*, std::uint32_t addr);
using Read32Fn = std::uint32_t (*)(Ctx*, std::uint32_t addr);
using Read64Fn = std::uint64_t (*)(Ctx*, std::uint32_t addr);
using Write8Fn = void (*)(Ctx*, std::uint32_t addr, std::uint32_t value);
using Write16Fn = void (*)(Ctx*, std::uint32_t addr, std::uint32_t value);
using Write32Fn = void (*)(Ctx*, std::uint32_t addr, std::uint32_t value);
using Write64Fn = void (*)(Ctx*, std::uint32_t addr, std::uint64_t value);

struct alignas(16) Ctx {
    std::uint32_t regs[16];     ///< R0-R15 (R15 só na saída)
    std::uint32_t nzcv;         ///< flags no formato do ARM64 (bits 31-28)
    std::uint32_t ge;           ///< flags GE do ARM11, nos bits 19-16 (como no CPSR)
    std::uint32_t q;            ///< flag Q (0 ou 1)
    std::uint32_t fpscr;        ///< FPSCR inteiro do ARM11 (as flags NZCV do VFP nos bits 31-28)
    std::uint32_t ext[64];      ///< S0-S31 / D0-D15 (D16-D31 não existem no VFPv2)
    std::int64_t ticks;         ///< ciclos restantes; o executor desconta o que foi gasto
    std::uint32_t exit_pc;      ///< PC de saída; bit 0 = Thumb
    std::uint32_t tls;          ///< CP15 c13 c0 3 (TPIDRURO), lido por MRC
    std::uint32_t excl_valid;   ///< monitor exclusivo local (LDREX/STREX); o executor zera na entrada
    std::uint32_t excl_addr;
    std::uint32_t exit_reason;  ///< 0 = saída comum; 1 = salto indireto para um destino fora da imagem
    std::uint32_t pad0;
    std::uint8_t** page_table;  ///< ponteiros de página do 3DS
    std::uint64_t host_sp;      ///< pilha do host na entrada (uso do trampolim)
    std::uint64_t host_fpcr;    ///< FPCR do host na entrada
    Read8Fn read8;
    Read16Fn read16;
    Read32Fn read32;
    Read64Fn read64;
    Write8Fn write8;
    Write16Fn write16;
    Write32Fn write32;
    Write64Fn write64;
    void* user;                 ///< do executor
};

inline constexpr std::size_t kRegs = offsetof(Ctx, regs);
inline constexpr std::size_t kNzcv = offsetof(Ctx, nzcv);
inline constexpr std::size_t kGe = offsetof(Ctx, ge);
inline constexpr std::size_t kQ = offsetof(Ctx, q);
inline constexpr std::size_t kFpscr = offsetof(Ctx, fpscr);
inline constexpr std::size_t kExt = offsetof(Ctx, ext);
inline constexpr std::size_t kTicks = offsetof(Ctx, ticks);
inline constexpr std::size_t kExitPc = offsetof(Ctx, exit_pc);
inline constexpr std::size_t kTls = offsetof(Ctx, tls);
inline constexpr std::size_t kExclValid = offsetof(Ctx, excl_valid);
inline constexpr std::size_t kExclAddr = offsetof(Ctx, excl_addr);
inline constexpr std::size_t kExitReason = offsetof(Ctx, exit_reason);
inline constexpr std::size_t kPageTable = offsetof(Ctx, page_table);
inline constexpr std::size_t kHostSp = offsetof(Ctx, host_sp);
inline constexpr std::size_t kHostFpcr = offsetof(Ctx, host_fpcr);
inline constexpr std::size_t kRead8 = offsetof(Ctx, read8);
inline constexpr std::size_t kRead16 = offsetof(Ctx, read16);
inline constexpr std::size_t kRead32 = offsetof(Ctx, read32);
inline constexpr std::size_t kRead64 = offsetof(Ctx, read64);
inline constexpr std::size_t kWrite8 = offsetof(Ctx, write8);
inline constexpr std::size_t kWrite16 = offsetof(Ctx, write16);
inline constexpr std::size_t kWrite32 = offsetof(Ctx, write32);
inline constexpr std::size_t kWrite64 = offsetof(Ctx, write64);

/// A imagem começa pelo trampolim: entrar(Ctx*, deslocamento do bloco na imagem). Volta quando o código sai.
using EnterFn = void (*)(Ctx*, std::uint64_t host_offset);

/// Versão do formato da imagem e do contrato; muda sempre que o código gerado muda de significado
inline constexpr std::uint32_t kTranslatorVersion = 3;

} // namespace CashewRecomp::Native
