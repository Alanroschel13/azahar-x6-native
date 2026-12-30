// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <algorithm>
#include <cstring>
#include "core/arm/dynarmic/arm_tick_counts.h"
#include "core/cashew_recomp/native/emitter.h"

namespace CashewRecomp::Native {

Emitter::Emitter(const Input& in_, Image& out_) : code{words, nullptr}, in{in_}, out{out_} {}

/// SUB Xd, Xn, #imm12 {, LSL #12}
static std::uint32_t EncodeSubImm64(unsigned rd, unsigned rn, std::uint32_t imm12, bool lsl12) {
    return 0xD1000000u | (lsl12 ? 1u << 22 : 0u) | ((imm12 & 0xFFF) << 10) | (rn << 5) | rd;
}

// ---------------------------------------------------------------------------------------------
// Leitura do .text na hora da tradução

bool Emitter::ReadCode32(std::uint32_t addr, std::uint32_t& value) const {
    if (addr < in.code_addr || addr - in.code_addr + 4 > in.code.size()) return false;
    std::memcpy(&value, in.code.data() + (addr - in.code_addr), 4);
    return true;
}
bool Emitter::ReadCode16(std::uint32_t addr, std::uint32_t& value) const {
    if (addr < in.code_addr || addr - in.code_addr + 2 > in.code.size()) return false;
    std::uint16_t v;
    std::memcpy(&v, in.code.data() + (addr - in.code_addr), 2);
    value = v;
    return true;
}
bool Emitter::ReadCode8(std::uint32_t addr, std::uint32_t& value) const {
    if (addr < in.code_addr || addr - in.code_addr + 1 > in.code.size()) return false;
    value = in.code[addr - in.code_addr];
    return true;
}

// ---------------------------------------------------------------------------------------------
// Trampolim: entrar(Ctx* X0, deslocamento X1)

void Emitter::EmitTrampoline() {
    code.l(image_start);
    code.STP(X29, X30, SP, PRE_INDEXED, -96);
    code.STP(X27, X28, SP, 16);
    code.STP(X25, X26, SP, 32);
    code.STP(X23, X24, SP, 48);
    code.STP(X21, X22, SP, 64);
    code.STP(X19, X20, SP, 80);
    code.MOV(Xctx, X0);
    code.MOV(XT0, SP);
    code.STR(XT0, Xctx, kHostSp);
    code.MRS(XT0, oaknut::SystemReg::FPCR);
    code.STR(XT0, Xctx, kHostFpcr);
    // FPCR do guest: DN, FZ e o modo de arredondamento ficam nos mesmos bits do FPSCR
    code.LDR(T0, Xctx, kFpscr);
    code.AND(T0, T0, 0x03C00000);
    code.MSR(oaknut::SystemReg::FPCR, XT0);
    // Flags de exceção acumuladas (IOC DZC OFC UFC IXC IDC): mesmos bits no FPSR do ARM64
    code.LDR(T0, Xctx, kFpscr);
    code.MOV(T2, 0x9Fu);
    code.AND(T0, T0, T2);
    code.MSR(oaknut::SystemReg::FPSR, XT0);
    code.LDR(Xpages, Xctx, kPageTable);
    code.LDR(Xticks, Xctx, kTicks);
    code.STR(WZR, Xctx, kExclValid); // o monitor exclusivo não atravessa uma saída
    code.STR(WZR, Xctx, kExitReason);
    code.ADR(XT1, image_start);
    code.ADD(XT1, XT1, X1);
    code.ADD(XT1, XT1, 4); // pula a checagem de ciclos: a entrada sempre roda o primeiro bloco
    code.LDR(T0, Xctx, kNzcv);
    code.MSR(oaknut::SystemReg::NZCV, XT0);
    for (int r = 0; r < 14; r += 2) {
        code.LDP(G(r), G(r + 1), Xctx, kRegs + r * 4);
    }
    code.LDR(G(14), Xctx, kRegs + 14 * 4);
    code.BR(XT1);
}

void Emitter::EmitExitAndLookup() {
    // Saída: T1 = PC | Thumb
    code.l(exit_label);
    for (int r = 0; r < 14; r += 2) {
        code.STP(G(r), G(r + 1), Xctx, kRegs + r * 4);
    }
    code.STR(G(14), Xctx, kRegs + 14 * 4);
    code.STR(T1, Xctx, kExitPc);
    code.MRS(XT0, oaknut::SystemReg::NZCV);
    code.STR(T0, Xctx, kNzcv);
    code.STR(Xticks, Xctx, kTicks);
    // Devolve as flags de exceção acumuladas ao FPSCR guardado
    code.MRS(XT0, oaknut::SystemReg::FPSR);
    code.MOV(T2, 0x9Fu);
    code.AND(T0, T0, T2);
    code.LDR(T1, Xctx, kFpscr);
    code.BIC(T1, T1, T2);
    code.ORR(T1, T1, T0);
    code.STR(T1, Xctx, kFpscr);
    code.LDR(XT0, Xctx, kHostFpcr);
    code.MSR(oaknut::SystemReg::FPCR, XT0);
    code.LDR(XT0, Xctx, kHostSp);
    code.MOV(SP, XT0);
    code.LDP(X19, X20, SP, 80);
    code.LDP(X21, X22, SP, 64);
    code.LDP(X23, X24, SP, 48);
    code.LDP(X25, X26, SP, 32);
    code.LDP(X27, X28, SP, 16);
    code.LDP(X29, X30, SP, POST_INDEXED, 96);
    code.RET();

    // Busca na tabela de entradas. T1 = valor escrito no PC com troca de modo: bit 0 = Thumb; senão ARM (bits 1-0 limpos)
    code.l(lookup_interwork_label);
    Label is_thumb;
    code.TBNZ(T1, 0, is_thumb);
    code.AND(T1, T1, 0xFFFFFFFC);
    code.l(is_thumb);
    // T1 = chave
    code.l(lookup_label);
    Label loop, found, missing;
    code.MRS(XS0, oaknut::SystemReg::NZCV);
    code.ADRP(XS1, table_label);
    code.LDP(S4, S5, XS1, 0); // deslocamento do hash e máscara (cabeçalho da tabela)
    code.ADD(XS1, XS1, 16);
    code.EOR(T2, T1, T1, LSR, 15);
    code.MOV(T0, 0x9E3779B1u);
    code.MUL(T2, T2, T0);
    code.LSR(T2, T2, S4);
    code.l(loop);
    code.ADD(XS2, XS1, XT2, LSL, 3);
    code.LDR(S3, XS2);
    code.CMP(S3, T1);
    code.B(EQ, found);
    code.CMN(S3, 1);
    code.B(EQ, missing);
    code.ADD(T2, T2, 1);
    code.AND(T2, T2, S5);
    code.B(loop);
    code.l(found);
    code.LDR(S3, XS2, 4);
    code.ADR(XS2, image_start);
    code.ADD(XS2, XS2, XS3);
    code.MSR(oaknut::SystemReg::NZCV, XS0);
    code.BR(XS2);
    code.l(missing);
    code.MSR(oaknut::SystemReg::NZCV, XS0);
    code.MOV(S3, 1);
    code.STR(S3, Xctx, kExitReason); // o executor aprende este destino
    code.B(exit_label);
}

void Emitter::EmitStubs() {
    static constexpr std::size_t helper[] = {kRead8, kRead16, kRead32, kRead8, kRead16, kRead64,
                                             kWrite8, kWrite16, kWrite32, kWrite64};
    for (int k = 0; k < static_cast<int>(Mem::Count); k++) {
        code.l(stubs[k]);
        code.SUB(SP, SP, 224);
        for (int r = 0; r < 16; r += 2) {
            code.STP(GX(r), GX(r + 1), SP, r * 8);
        }
        code.STP(X17, X19, SP, 128);
        code.STP(X20, X21, SP, 144);
        code.STP(X22, X23, SP, 160);
        code.STP(X24, X25, SP, 176);
        code.STP(X26, X30, SP, 192);
        code.MRS(XT0, oaknut::SystemReg::NZCV);
        code.STR(XT0, SP, 208);
        code.MOV(X0, Xctx);
        code.MOV(W1, T1);
        code.MOV(X2, XT2);
        code.LDR(XT0, Xctx, helper[k]);
        code.BLR(XT0);
        const Mem kind = static_cast<Mem>(k);
        if (kind == Mem::S8) {
            code.SXTB(T1, W0);
        } else if (kind == Mem::S16) {
            code.SXTH(T1, W0);
        } else {
            code.MOV(XT1, X0);
        }
        code.LDR(XT0, SP, 208);
        code.MSR(oaknut::SystemReg::NZCV, XT0);
        code.LDP(X26, X30, SP, 192);
        code.LDP(X24, X25, SP, 176);
        code.LDP(X22, X23, SP, 160);
        code.LDP(X20, X21, SP, 144);
        code.LDP(X17, X19, SP, 128);
        for (int r = 14; r >= 0; r -= 2) {
            code.LDP(GX(r), GX(r + 1), SP, r * 8);
        }
        code.ADD(SP, SP, 224);
        code.RET();
    }
}

// ---------------------------------------------------------------------------------------------
// Memória: página pela tabela; nula, desalinhada entre páginas ou MMIO -> stub (helper em C++)

static unsigned MemSize(Mem kind) {
    switch (kind) {
    case Mem::R8:
    case Mem::S8:
    case Mem::W8:
        return 1;
    case Mem::R16:
    case Mem::S16:
    case Mem::W16:
        return 2;
    case Mem::R32:
    case Mem::W32:
        return 4;
    default:
        return 8;
    }
}

void Emitter::Load(Mem kind, WReg dst) {
    Label slow, back;
    const unsigned size = MemSize(kind);
    code.LSR(T0, T1, 12);
    code.LDR(XT0, Xpages, XT0, LSL, 3);
    code.CBZ(XT0, slow);
    code.AND(T2, T1, 0xFFF);
    code.ADD(XT0, XT0, XT2);
    if (size > 1) {
        code.ADD(T2, T2, size - 1);
        code.TBNZ(T2, 12, slow);
    }
    switch (kind) {
    case Mem::R8:
        code.LDRB(dst, XT0);
        break;
    case Mem::S8:
        code.LDRSB(dst, XT0);
        break;
    case Mem::R16:
        code.LDRH(dst, XT0);
        break;
    case Mem::S16:
        code.LDRSH(dst, XT0);
        break;
    default:
        code.LDR(dst, XT0);
        break;
    }
    code.l(back);
    Cold([this, kind, dst, slow, back]() mutable {
        code.l(slow);
        code.BL(stubs[static_cast<int>(kind)]);
        if (dst.index() != T1.index()) code.MOV(dst, T1);
        code.B(back);
    });
}

void Emitter::Load64(XReg dst) {
    Label slow, back;
    code.LSR(T0, T1, 12);
    code.LDR(XT0, Xpages, XT0, LSL, 3);
    code.CBZ(XT0, slow);
    code.AND(T2, T1, 0xFFF);
    code.ADD(XT0, XT0, XT2);
    code.ADD(T2, T2, 7);
    code.TBNZ(T2, 12, slow);
    code.LDR(dst, XT0);
    code.l(back);
    Cold([this, dst, slow, back]() mutable {
        code.l(slow);
        code.BL(stubs[static_cast<int>(Mem::R64)]);
        if (dst.index() != XT1.index()) code.MOV(dst, XT1);
        code.B(back);
    });
}

void Emitter::Store(Mem kind, WReg value) {
    Label slow, back;
    const unsigned size = MemSize(kind);
    code.LSR(T0, T1, 12);
    code.LDR(XT0, Xpages, XT0, LSL, 3);
    code.CBZ(XT0, slow);
    code.AND(T2, T1, 0xFFF);
    code.ADD(XT0, XT0, XT2);
    if (size > 1) {
        code.ADD(T2, T2, size - 1);
        code.TBNZ(T2, 12, slow);
    }
    switch (kind) {
    case Mem::W8:
        code.STRB(value, XT0);
        break;
    case Mem::W16:
        code.STRH(value, XT0);
        break;
    default:
        code.STR(value, XT0);
        break;
    }
    code.l(back);
    Cold([this, kind, value, slow, back]() mutable {
        code.l(slow);
        code.MOV(T2, value);
        code.BL(stubs[static_cast<int>(kind)]);
        code.B(back);
    });
}

void Emitter::Store64(XReg value) {
    Label slow, back;
    code.LSR(T0, T1, 12);
    code.LDR(XT0, Xpages, XT0, LSL, 3);
    code.CBZ(XT0, slow);
    code.AND(T2, T1, 0xFFF);
    code.ADD(XT0, XT0, XT2);
    code.ADD(T2, T2, 7);
    code.TBNZ(T2, 12, slow);
    code.STR(value, XT0);
    code.l(back);
    Cold([this, value, slow, back]() mutable {
        code.l(slow);
        code.MOV(XT2, value);
        code.BL(stubs[static_cast<int>(Mem::W64)]);
        code.B(back);
    });
}

// ---------------------------------------------------------------------------------------------
// Flags

void Emitter::SetNZC(WReg result, bool carry_unchanged) {
    code.MRS(XS0, oaknut::SystemReg::NZCV);
    if (carry_unchanged) {
        code.AND(XS0, XS0, 0x30000000);
    } else {
        code.AND(XS0, XS0, 0x10000000);
        code.BFI(XS0, XT2, 29, 1);
    }
    code.TST(result, result);
    code.MRS(XS1, oaknut::SystemReg::NZCV);
    code.ORR(XS1, XS1, XS0);
    code.MSR(oaknut::SystemReg::NZCV, XS1);
}

void Emitter::SetNZ64(XReg result) {
    code.MRS(XS0, oaknut::SystemReg::NZCV);
    code.AND(XS0, XS0, 0x30000000);
    code.TST(result, result);
    code.MRS(XS1, oaknut::SystemReg::NZCV);
    code.ORR(XS1, XS1, XS0);
    code.MSR(oaknut::SystemReg::NZCV, XS1);
}

// ---------------------------------------------------------------------------------------------
// Fluxo

void Emitter::ExitTo(std::uint32_t key) {
    if (at_piece_start && key == piece_key) self_exit = true;
    code.MOV(T1, key);
    code.B(exit_label);
}

void Emitter::JumpTo(std::uint32_t key) {
    const auto it = block_index.find(key);
    if (it != block_index.end()) {
        code.B(checks[it->second]);
        return;
    }
    const auto piece = piece_labels.find(key);
    if (piece != piece_labels.end()) {
        code.B(*piece->second);
        return;
    }
    ExitTo(key);
}

void Emitter::JumpIndirectKey() {
    code.B(lookup_label);
}

void Emitter::JumpIndirectInterwork() {
    code.B(lookup_interwork_label);
}

// ---------------------------------------------------------------------------------------------
// Blocos

Step Emitter::TranslateOne(std::uint32_t& next_pc, std::uint32_t& ticks) {
    uncovered_kind.clear();
    if (!thumb) {
        std::uint32_t insn;
        if (!ReadCode32(pc, insn)) return Step::Unsupported;
        next_pc = pc + 4;
        ticks = static_cast<std::uint32_t>(Core::TicksForInstruction(false, insn));
        return TranslateArm(*this, insn);
    }
    std::uint32_t first, second = 0;
    if (!ReadCode16(pc, first)) return Step::Unsupported;
    const bool has_second = ReadCode16(pc + 2, second);
    unsigned size = 2;
    const Step s = TranslateThumb(*this, first, second, has_second, size);
    next_pc = pc + size;
    ticks = static_cast<std::uint32_t>(Core::TicksForInstruction(true, first));
    return s;
}

void Emitter::EmitBlock(std::size_t i) {
    const BlockRange& b = in.blocks[i];
    thumb = b.thumb;
    pc = b.start;
    bool first = true;
    // Um bloco do mapa pode virar vários pedaços: depois de um BL ou de um SVC, o resto vira uma entrada nova
    // (é para lá que o BX LR volta, pela tabela). O primeiro pedaço usa a checagem do bloco.
    while (pc < b.end) {
        const std::uint32_t key = pc | (thumb ? 1u : 0u);
        Label* check;
        if (first) {
            check = &checks[i];
        } else {
            if (block_index.count(key)) break; // outro bloco do mapa começa aqui: ele é emitido por conta própria
            const auto known = piece_labels.find(key);
            if (known != piece_labels.end()) {
                // Blocos do mapa que se sobrepõem chegam ao mesmo pedaço: ele já foi emitido pelo outro
                // (o pedaço anterior terminou num salto, então nada cai aqui) e o rótulo não pode ser ligado de novo
                if (known->second->is_bound()) break;
                check = known->second;
            } else {
                extra_checks.emplace_back();
                check = &extra_checks.back();
                piece_labels.emplace(key, check);
            }
        }
        bool ok = false;
        const bool stop = EmitPiece(b, *check, ok);
        if (first) {
            entry_ok[i] = ok;
        } else {
            extra_entries.push_back({key, check, ok});
        }
        first = false;
        for (auto& f : cold) f();
        cold.clear();
        if (stop) break;
    }
}

bool Emitter::EmitPiece(const BlockRange& b, Label& check, bool& ok) {
    const std::uint32_t key = pc | (thumb ? 1u : 0u);
    // Saída por falta de ciclos, logo antes da checagem (alcance curto do TBNZ)
    Label tickout;
    code.l(tickout);
    code.MOV(T1, key);
    code.B(exit_label);
    code.l(check);
    code.TBNZ(Xticks, 63, tickout);
    // O custo do pedaço entra aqui; o valor é corrigido depois de traduzir
    const std::ptrdiff_t sub_at = code.offset();
    code.SUB(Xticks, Xticks, 0);
    code.SUB(Xticks, Xticks, 0, LSL, 12);

    piece_key = key;
    at_piece_start = true;
    self_exit = false;
    std::uint32_t total_ticks = 0;
    const std::ptrdiff_t piece_begin = code.offset();
    bool ended = false, stop = false;
    std::size_t count = 0;
    while (pc < b.end) {
        std::uint32_t next = pc, ticks = 0;
        const std::ptrdiff_t before = code.offset();
        const Step s = TranslateOne(next, ticks);
        at_piece_start = false;
        out.stats.guest_instructions++;
        if (s == Step::Unsupported) {
            // Nada pode ter sido emitido por uma instrução não coberta (regra de todos os tradutores)
            if (code.offset() != before) bug = true;
            out.stats.exits++;
            out.stats.uncovered[uncovered_kind.empty() ? std::string(thumb ? "thumb?" : "arm?") : uncovered_kind]++;
            // O resto do bloco fica com o dynarmic (ele segue em linha reta até o próximo salto)
            for (std::uint32_t p = next; p < b.end; p += thumb ? 2 : 4) out.stats.guest_instructions++;
            ExitTo(pc | (thumb ? 1u : 0u));
            ended = true;
            stop = true;
            break;
        }
        out.stats.translated++;
        total_ticks += ticks;
        count++;
        pc = next;
        if (s == Step::End) {
            split_after = false;
            ended = true;
            break;
        }
        if (split_after && pc < b.end) {
            // Chamada condicional: a volta é um pedaço novo; o caminho sem chamada segue para ele
            split_after = false;
            const std::uint32_t next_key = pc | (thumb ? 1u : 0u);
            if (!block_index.count(next_key) && !piece_labels.count(next_key)) {
                extra_checks.emplace_back();
                piece_labels.emplace(next_key, &extra_checks.back());
            }
            break;
        }
        split_after = false;
        // Pedaços enormes: o resto vira outro pedaço. Os desvios para o caminho lento da memória (TBNZ, alcance de
        // 32 KB) vão para depois do pedaço: o código dele mais o dos caminhos lentos tem de caber nesse alcance.
        if (count >= 4096 || (code.offset() - piece_begin) + static_cast<std::ptrdiff_t>(cold.size()) * 96 > 20 * 1024) {
            if (pc < b.end) {
                const std::uint32_t next_key = pc | (thumb ? 1u : 0u);
                if (!block_index.count(next_key) && !piece_labels.count(next_key)) {
                    extra_checks.emplace_back();
                    piece_labels.emplace(next_key, &extra_checks.back());
                }
            }
            break;
        }
    }
    if (!ended) JumpTo(pc | (thumb ? 1u : 0u));
    // Um pedaço cuja primeira instrução não é coberta não pode ser entrada: o dynarmic chamaria o nativo,
    // que sairia na mesma hora no mesmo PC, sem fim. Ele continua como destino interno (sai na hora).
    // Idem para um pedaço que começa com SVC: ele sai no próprio PC para o dynarmic rodar o SVC.
    ok = count > 0 && !self_exit;

    words[sub_at / 4] = EncodeSubImm64(27, 27, total_ticks & 0xFFF, false);
    words[sub_at / 4 + 1] = EncodeSubImm64(27, 27, (total_ticks >> 12) & 0xFFF, true);
    return stop;
}

void Emitter::EmitTable() {
    // A tabela começa numa página nova: a busca acha o endereço só com ADRP
    while (code.offset() & 0xFFF) code.NOP();
    code.l(table_label);
    std::uint32_t log2 = 4;
    while ((1u << log2) < out.entries.size() * 2 + 16) log2++;
    out.table_log2 = log2;
    code.dw(32 - log2);
    code.dw((1u << log2) - 1);
    code.dw(0);
    code.dw(0);
    out.table_offset = static_cast<std::uint32_t>(code.offset());
    const std::uint32_t n = 1u << out.table_log2;
    std::vector<std::uint32_t> table(n * 2, 0);
    for (std::uint32_t k = 0; k < n; k++) table[k * 2] = 0xFFFFFFFFu;
    for (const Entry& e : out.entries) {
        std::uint32_t h = HashKey(e.key, out.table_log2);
        while (table[h * 2] != 0xFFFFFFFFu) h = (h + 1) & (n - 1);
        table[h * 2] = e.key;
        table[h * 2 + 1] = e.offset;
    }
    for (std::uint32_t w : table) code.dw(w);
}

bool Emitter::Run(std::string* error) {
    // Blocos válidos, sem repetição
    for (std::size_t i = 0; i < in.blocks.size(); i++) {
        const BlockRange& b = in.blocks[i];
        if (b.end <= b.start) continue;
        const std::uint32_t key = b.start | (b.thumb ? 1u : 0u);
        block_index.emplace(key, i);
    }
    checks.resize(in.blocks.size());
    entry_ok.assign(in.blocks.size(), false);

    EmitTrampoline();
    EmitExitAndLookup();
    EmitStubs();

    for (std::size_t i = 0; i < in.blocks.size(); i++) {
        const BlockRange& b = in.blocks[i];
        const std::uint32_t key = b.start | (b.thumb ? 1u : 0u);
        const auto it = block_index.find(key);
        if (it == block_index.end() || it->second != i) continue;
        EmitBlock(i);
        out.stats.blocks++;
        if (in.progress && (i & 1023) == 0) in.progress(static_cast<float>(i) / static_cast<float>(in.blocks.size()));
        if (code.offset() > (120u << 20)) {
            if (error) *error = "imagem passou de 120 MB";
            return false;
        }
    }

    out.entries.clear();
    for (const auto& [key, i] : block_index) {
        if (!entry_ok[i]) continue;
        out.entries.push_back({key, static_cast<std::uint32_t>(checks[i].offset())});
    }
    for (const auto& x : extra_entries) {
        if (x.ok && !block_index.count(x.key)) out.entries.push_back({x.key, static_cast<std::uint32_t>(x.check->offset())});
    }
    // A mesma chave pode ter aparecido em dois pedaços (blocos do mapa que se sobrepõem): fica a primeira
    std::stable_sort(out.entries.begin(), out.entries.end(), [](const Entry& a, const Entry& b) { return a.key < b.key; });
    out.entries.erase(std::unique(out.entries.begin(), out.entries.end(),
                                  [](const Entry& a, const Entry& b) { return a.key == b.key; }),
                      out.entries.end());
    EmitTable();
    if (bug) {
        if (error) *error = "erro interno: instrução não coberta emitiu código";
        return false;
    }
    out.code.resize(words.size() * 4);
    std::memcpy(out.code.data(), words.data(), out.code.size());
    return true;
}

bool Translate(const Input& input, Image& out, std::string* error) {
    out = Image{};
    Emitter e{input, out};
    if (!e.Run(error)) return false;
    return true;
}

} // namespace CashewRecomp::Native
