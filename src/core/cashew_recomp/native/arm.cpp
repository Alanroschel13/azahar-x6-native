// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Tradução das instruções ARM (32 bits) do ARMv6K para ARM64.
// Regra: uma instrução não coberta devolve Step::Unsupported ANTES de emitir qualquer coisa.

#include <bit>
#include "core/cashew_recomp/native/arm_common.h"

namespace CashewRecomp::Native {

namespace {

inline std::uint32_t Bits(std::uint32_t v, unsigned hi, unsigned lo) {
    return (v >> lo) & ((1u << (hi - lo + 1)) - 1);
}
inline bool Bit(std::uint32_t v, unsigned b) {
    return (v >> b) & 1;
}

struct Arm {
    Emitter& e;
    oaknut::VectorCodeGenerator& code;
    std::uint32_t insn;
    unsigned cond;

    std::uint32_t PcValue() const {
        return e.pc + 8;
    }

    Step Unsupported(const char* what) {
        e.Uncovered(what);
        return Step::Unsupported;
    }

    // ---------------- Condição ----------------
    Label skip;
    bool conditional = false;
    void BeginCond() {
        if (cond != 14) {
            conditional = true;
            code.B(ArmCond(cond ^ 1), skip);
        }
    }
    /// Fim da instrução. `ended_flow`: a instrução desvia sempre que roda (salto, saída)
    Step EndCond(bool ended_flow) {
        if (conditional) {
            code.l(skip);
            return Step::Next;
        }
        return ended_flow ? Step::End : Step::Next;
    }

    // ---------------- Data processing ----------------
    Step DataProcessing() {
        const bool imm = Bit(insn, 25);
        const unsigned opcode = Bits(insn, 24, 21);
        const bool s = Bit(insn, 20);
        const unsigned rn = Bits(insn, 19, 16), rd = Bits(insn, 15, 12);
        const bool test_op = opcode >= 8 && opcode <= 11; // TST TEQ CMP CMN (sempre com S)
        const bool logical = opcode == 0 || opcode == 1 || opcode == 8 || opcode == 9 || opcode >= 12;
        const bool uses_rn = opcode != 13 && opcode != 15;

        Op2Spec op2;
        if (!DecodeOp2(insn, imm, op2)) return Unsupported("arm dp shift reg com PC");
        if (rd == 15 && s && !test_op) return Unsupported("arm dp com S e Rd=PC (retorno de exceção)");
        if (rd == 15 && test_op) return Unsupported("arm dp de teste com Rd=PC");
        if (!imm && Bit(insn, 4) && uses_rn && rn == 15) return Unsupported("arm dp shift reg com Rn=PC");

        BeginCond();
        const bool want_carry = s && logical;
        bool carry_unchanged = true;
        const WReg b = EmitOp2(e, op2, PcValue(), want_carry, carry_unchanged);
        WReg a = WZR;
        if (uses_rn) {
            if (rn == 15) {
                code.MOV(S2, PcValue());
                a = S2;
            } else {
                a = G(rn);
            }
        }
        const WReg d = test_op ? S3 : (rd == 15 ? T1 : G(rd));
        const bool sf = s; // flags pelo ARM64 nas aritméticas
        switch (opcode) {
        case 0x0: // AND
        case 0x8: // TST
            code.AND(d, a, b);
            break;
        case 0x1: // EOR
        case 0x9: // TEQ
            code.EOR(d, a, b);
            break;
        case 0x2: // SUB
            sf ? code.SUBS(d, a, b) : code.SUB(d, a, b);
            break;
        case 0x3: // RSB
            sf ? code.SUBS(d, b, a) : code.SUB(d, b, a);
            break;
        case 0x4: // ADD
            sf ? code.ADDS(d, a, b) : code.ADD(d, a, b);
            break;
        case 0x5: // ADC
            sf ? code.ADCS(d, a, b) : code.ADC(d, a, b);
            break;
        case 0x6: // SBC
            sf ? code.SBCS(d, a, b) : code.SBC(d, a, b);
            break;
        case 0x7: // RSC
            sf ? code.SBCS(d, b, a) : code.SBC(d, b, a);
            break;
        case 0xA: // CMP
            code.SUBS(WZR, a, b);
            break;
        case 0xB: // CMN
            code.ADDS(WZR, a, b);
            break;
        case 0xC: // ORR
            code.ORR(d, a, b);
            break;
        case 0xD: // MOV
            code.MOV(d, b);
            break;
        case 0xE: // BIC
            code.BIC(d, a, b);
            break;
        case 0xF: // MVN
            code.MVN(d, b);
            break;
        }
        if (want_carry) e.SetNZC(d, carry_unchanged);

        if (rd == 15 && !test_op) {
            // ARMv6, estado ARM: escrita no PC por data processing não troca de modo
            code.AND(T1, T1, 0xFFFFFFFC);
            e.JumpIndirectKey();
            return EndCond(true);
        }
        return EndCond(false);
    }

    // ---------------- Multiplicações ----------------
    Step Multiply() {
        const unsigned op = Bits(insn, 23, 21);
        const bool s = Bit(insn, 20);
        const unsigned r19 = Bits(insn, 19, 16), r15 = Bits(insn, 15, 12), rs = Bits(insn, 11, 8), rm = Bits(insn, 3, 0);
        if (r19 == 15 || rs == 15 || rm == 15 || ((op & 4 || op == 1 || op == 2) && r15 == 15))
            return Unsupported("arm mul com PC");
        switch (op) {
        case 0: // MUL Rd(19), Rm, Rs
            BeginCond();
            code.MUL(G(r19), G(rm), G(rs));
            if (s) e.SetNZ(G(r19));
            return EndCond(false);
        case 1: // MLA Rd(19) = Rm*Rs + Rn(15)
            BeginCond();
            code.MADD(G(r19), G(rm), G(rs), G(r15));
            if (s) e.SetNZ(G(r19));
            return EndCond(false);
        case 2: { // UMAAL RdHi(19):RdLo(15) = Rm*Rs + RdLo + RdHi
            if (s) return Unsupported("arm umaal S");
            if (r19 == r15) return Unsupported("arm umaal RdHi=RdLo");
            BeginCond();
            code.MOV(S0, G(r15));               // RdLo zero-extended
            code.UMADDL(XS1, G(rm), G(rs), XS0); // + RdLo
            code.MOV(S0, G(r19));
            code.ADD(XS1, XS1, XS0);             // + RdHi
            code.LSR(XS2, XS1, 32);
            code.MOV(G(r15), S1);
            code.MOV(G(r19), S2);
            return EndCond(false);
        }
        case 4:
        case 5:
        case 6:
        case 7: { // UMULL, UMLAL, SMULL, SMLAL: RdHi(19), RdLo(15)
            if (r19 == r15) return Unsupported("arm mull RdHi=RdLo");
            const bool sign = op & 2, acc = op & 1;
            BeginCond();
            if (acc) {
                code.MOV(S0, G(r15));
                code.BFI(XS0, GX(r19), 32, 32);
            } else {
                code.MOV(XS0, XZR);
            }
            sign ? code.SMADDL(XS1, G(rm), G(rs), XS0) : code.UMADDL(XS1, G(rm), G(rs), XS0);
            code.LSR(XS2, XS1, 32);
            code.MOV(G(r15), S1);
            code.MOV(G(r19), S2);
            if (s) e.SetNZ64(XS1);
            return EndCond(false);
        }
        default:
            return Unsupported("arm mul ?");
        }
    }

    /// Multiplicações de meia palavra (SMLAxy, SMLAWy, SMULWy, SMLALxy, SMULxy)
    Step HalfMultiply() {
        const unsigned op = Bits(insn, 22, 21);
        const unsigned rd = Bits(insn, 19, 16), rn = Bits(insn, 15, 12), rs = Bits(insn, 11, 8), rm = Bits(insn, 3, 0);
        const bool y = Bit(insn, 6), x = Bit(insn, 5);
        if (rd == 15 || rs == 15 || rm == 15 || (op != 3 && rn == 15)) return Unsupported("arm smulxy com PC");
        if (op == 2 && rd == rn) return Unsupported("arm smlalxy RdHi=RdLo");
        auto half = [&](WReg dst, unsigned r, bool top) {
            if (top)
                code.ASR(dst, G(r), 16);
            else
                code.SXTH(dst, G(r));
        };
        BeginCond();
        switch (op) {
        case 0: // SMLAxy: Rd = Rm.x * Rs.y + Rn, Q se transbordar
            half(S0, rm, x);
            half(S1, rs, y);
            code.MUL(S0, S0, S1);
            AddSetQ(G(rd), S0, G(rn));
            break;
        case 1:
            code.SXTW(XS0, G(rm));
            half(S1, rs, y);
            code.SXTW(XS1, S1);
            code.MUL(XS0, XS0, XS1);
            code.ASR(XS0, XS0, 16);
            if (x) { // SMULWy
                code.MOV(G(rd), S0);
            } else { // SMLAWy
                AddSetQ(G(rd), S0, G(rn));
            }
            break;
        case 2: // SMLALxy: RdHi(rd):RdLo(rn) += Rm.x * Rs.y
            half(S0, rm, x);
            half(S1, rs, y);
            code.MOV(S2, G(rn));
            code.BFI(XS2, GX(rd), 32, 32);
            code.SMADDL(XS2, S0, S1, XS2);
            code.LSR(XS3, XS2, 32);
            code.MOV(G(rn), S2);
            code.MOV(G(rd), S3);
            break;
        case 3: // SMULxy
            half(S0, rm, x);
            half(S1, rs, y);
            code.MUL(G(rd), S0, S1);
            break;
        }
        return EndCond(false);
    }

    /// d = a + b (32 bits); liga Q se a soma com sinal transbordar. Não mexe nas flags NZCV.
    void AddSetQ(WReg d, WReg a, WReg b) {
        code.SXTW(XS4, a);
        code.SXTW(XS5, b);
        code.ADD(XS4, XS4, XS5);
        code.MRS(XS6, oaknut::SystemReg::NZCV);
        code.CMP(XS4, S4, SXTW);
        Label ok;
        code.B(EQ, ok);
        code.MOV(S7, 1);
        code.STR(S7, Xctx, kQ);
        code.l(ok);
        code.MSR(oaknut::SystemReg::NZCV, XS6);
        code.MOV(d, S4);
    }

    /// QADD, QSUB, QDADD, QDSUB: Rd = sat(Rm ± sat(2*Rn)), Q se saturar
    Step SatAddSub() {
        const unsigned op = Bits(insn, 22, 21);
        const unsigned rn = Bits(insn, 19, 16), rd = Bits(insn, 15, 12), rm = Bits(insn, 3, 0);
        if (rn == 15 || rd == 15 || rm == 15) return Unsupported("arm qadd com PC");
        BeginCond();
        code.MRS(XS6, oaknut::SystemReg::NZCV);
        code.SXTW(XS1, G(rn));
        if (op & 2) { // dobra Rn com saturação
            code.ADD(XS1, XS1, XS1);
            Saturate32(XS1);
        }
        code.SXTW(XS0, G(rm));
        if (op & 1)
            code.SUB(XS0, XS0, XS1);
        else
            code.ADD(XS0, XS0, XS1);
        Saturate32(XS0);
        code.MSR(oaknut::SystemReg::NZCV, XS6);
        code.MOV(G(rd), S0);
        return EndCond(false);
    }

    /// Satura X (com sinal) para 32 bits; liga Q se mudou. Usa as flags (o chamador salva NZCV).
    void Saturate32(XReg v) {
        Label ok;
        code.CMP(v, WReg{v.index()}, SXTW);
        code.B(EQ, ok);
        code.MOV(S7, 1);
        code.STR(S7, Xctx, kQ);
        code.MOV(S7, 0x7FFFFFFF);
        code.MOV(XS5, 0xFFFFFFFF80000000ull);
        code.CMP(v, 0);
        code.CSEL(v, XS5, XReg{S7.index()}, LT);
        code.l(ok);
    }

    // ---------------- PSR, CLZ, BX ----------------
    Step Misc() {
        const unsigned op = Bits(insn, 22, 21);
        const unsigned op2 = Bits(insn, 7, 4);
        if (op2 == 0 && (op & 1) == 0) { // MRS
            if (Bit(insn, 22)) return Unsupported("arm mrs spsr");
            const unsigned rd = Bits(insn, 15, 12);
            if (rd == 15) return Unsupported("arm mrs pc");
            BeginCond();
            ReadCpsr(G(rd));
            return EndCond(false);
        }
        if (op2 == 0 && (op & 1) == 1) { // MSR reg
            if (Bit(insn, 22)) return Unsupported("arm msr spsr");
            const unsigned rm = Bits(insn, 3, 0);
            if (rm == 15) return Unsupported("arm msr pc");
            BeginCond();
            WriteCpsr(G(rm), Bits(insn, 19, 16));
            return EndCond(false);
        }
        if (op2 == 1 && op == 1) { // BX
            const unsigned rm = Bits(insn, 3, 0);
            BeginCond();
            if (rm == 15)
                code.MOV(T1, PcValue());
            else
                code.MOV(T1, G(rm));
            e.JumpIndirectInterwork();
            return EndCond(true);
        }
        if (op2 == 1 && op == 3) { // CLZ
            const unsigned rd = Bits(insn, 15, 12), rm = Bits(insn, 3, 0);
            if (rd == 15 || rm == 15) return Unsupported("arm clz pc");
            BeginCond();
            code.CLZ(G(rd), G(rm));
            return EndCond(false);
        }
        if (op2 == 3 && op == 1) { // BLX reg
            const unsigned rm = Bits(insn, 3, 0);
            if (rm == 15) return Unsupported("arm blx pc");
            BeginCond();
            code.MOV(T1, G(rm));
            code.MOV(G(14), e.pc + 4);
            e.JumpIndirectInterwork();
            return EndCond(true);
        }
        if (op2 == 5) return SatAddSub();
        if (op2 == 7) return Unsupported("arm bkpt");
        if ((op2 & 9) == 8) return HalfMultiply();
        return Unsupported("arm misc ?");
    }

    void ReadCpsr(WReg d) {
        // NZCV | Q | GE | modo usuário (0x10)
        code.MRS(XS0, oaknut::SystemReg::NZCV);
        code.LDR(S1, Xctx, kQ);
        code.ORR(S0, S0, S1, LSL, 27);
        code.LDR(S1, Xctx, kGe);
        code.ORR(S0, S0, S1);
        code.ORR(d, S0, 0x10);
    }

    void WriteCpsr(WReg v, unsigned mask) {
        if (mask & 8) { // f: NZCV e Q
            code.AND(XS0, XReg{v.index()}, 0xF0000000);
            code.MSR(oaknut::SystemReg::NZCV, XS0);
            code.UBFX(S0, v, 27, 1);
            code.STR(S0, Xctx, kQ);
        }
        if (mask & 4) { // s: GE
            code.AND(S0, v, 0x000F0000);
            code.STR(S0, Xctx, kGe);
        }
        // c e x: bits de controle; no modo usuário a escrita é ignorada
    }

    Step MsrImm() {
        if (Bit(insn, 22)) return Unsupported("arm msr spsr imm");
        const unsigned mask = Bits(insn, 19, 16);
        if (mask == 0) { // hints: NOP, YIELD, WFE, WFI, SEV
            BeginCond();
            return EndCond(false);
        }
        const std::uint32_t value = std::rotr(Bits(insn, 7, 0), Bits(insn, 11, 8) * 2);
        BeginCond();
        code.MOV(S2, value);
        WriteCpsr(S2, mask);
        return EndCond(false);
    }

    // ---------------- Load/store ----------------
    Step LoadStore() {
        const bool reg = Bit(insn, 25), p = Bit(insn, 24), u = Bit(insn, 23), byte = Bit(insn, 22), w = Bit(insn, 21),
                   l = Bit(insn, 20);
        const unsigned rn = Bits(insn, 19, 16), rd = Bits(insn, 15, 12);
        if (!p && w) return Unsupported("arm ldrt/strt");
        const bool writeback = !p || w;
        if (writeback && rn == 15) return Unsupported("arm ldr writeback pc");
        if (rd == 15 && byte) return Unsupported("arm ldrb/strb pc");
        if (reg && Bits(insn, 3, 0) == 15) return Unsupported("arm ldr Rm=PC");
        if (writeback && l && rd == rn) return Unsupported("arm ldr writeback Rt=Rn");

        // Literal: endereço constante dentro do .text -> o valor entra no código
        if (!reg && rn == 15 && l && p && !w) {
            const std::uint32_t addr = u ? PcValue() + Bits(insn, 11, 0) : PcValue() - Bits(insn, 11, 0);
            std::uint32_t value;
            const bool ok = byte ? e.ReadCode8(addr, value) : e.ReadCode32(addr, value);
            if (ok) {
                BeginCond();
                if (rd == 15) {
                    e.JumpTo((value & 1) ? value : (value & ~3u));
                    return EndCond(true);
                }
                code.MOV(G(rd), value);
                return EndCond(false);
            }
        }

        BeginCond();
        // Base
        WReg base = rn == 15 ? S2 : G(rn);
        if (rn == 15) code.MOV(S2, PcValue());
        // Deslocamento -> S1 (ou imediato)
        if (reg) {
            EmitShiftImmNoCarry(e, S1, Bits(insn, 3, 0), Bits(insn, 6, 5), Bits(insn, 11, 7), PcValue());
            if (u)
                code.ADD(S3, base, S1);
            else
                code.SUB(S3, base, S1);
        } else {
            const std::uint32_t off = Bits(insn, 11, 0);
            if (u)
                code.ADD(S3, base, off);
            else
                code.SUB(S3, base, off);
        }
        // S3 = base ± deslocamento
        code.MOV(T1, p ? S3 : base);
        if (l) {
            const WReg dst = rd == 15 ? S4 : G(rd);
            e.Load(byte ? Mem::R8 : Mem::R32, dst);
        } else {
            WReg value = G(rd);
            if (rd == 15) {
                code.MOV(S4, PcValue());
                value = S4;
            }
            e.Store(byte ? Mem::W8 : Mem::W32, value);
        }
        if (writeback) code.MOV(G(rn), S3);
        if (l && rd == 15) {
            code.MOV(T1, S4);
            e.JumpIndirectInterwork();
            return EndCond(true);
        }
        return EndCond(false);
    }

    Step ExtraLoadStore() {
        const bool p = Bit(insn, 24), u = Bit(insn, 23), imm = Bit(insn, 22), w = Bit(insn, 21), l = Bit(insn, 20);
        const unsigned rn = Bits(insn, 19, 16), rd = Bits(insn, 15, 12), sh = Bits(insn, 6, 5);
        if (!p && w) return Unsupported("arm ldrh pós com W");
        const bool writeback = !p || w;
        const bool dual = !l && sh >= 2;
        if (rd == 15) return Unsupported("arm ldrh/ldrd pc");
        if (writeback && rn == 15) return Unsupported("arm ldrh writeback pc");
        if (!imm && Bits(insn, 3, 0) == 15) return Unsupported("arm ldrh Rm=PC");
        if (dual && ((rd & 1) || rd == 14)) return Unsupported("arm ldrd registrador ímpar");
        if (writeback && l && rd == rn) return Unsupported("arm ldrh writeback Rt=Rn");
        if (writeback && dual && sh == 2 && (rd == rn || rd + 1 == rn)) return Unsupported("arm ldrd writeback Rt=Rn");

        const std::uint32_t off_imm = (Bits(insn, 11, 8) << 4) | Bits(insn, 3, 0);
        // Literal
        if (imm && rn == 15 && p && !w && (l || sh == 2)) {
            const std::uint32_t addr = u ? PcValue() + off_imm : PcValue() - off_imm;
            std::uint32_t v0, v1;
            bool ok = false;
            if (l && sh == 1) ok = e.ReadCode16(addr, v0);
            if (l && sh == 2 && e.ReadCode8(addr, v0)) ok = true, v0 = static_cast<std::uint32_t>(static_cast<std::int8_t>(v0));
            if (l && sh == 3 && e.ReadCode16(addr, v0)) ok = true, v0 = static_cast<std::uint32_t>(static_cast<std::int16_t>(v0));
            if (!l && sh == 2) ok = e.ReadCode32(addr, v0) && e.ReadCode32(addr + 4, v1);
            if (ok) {
                BeginCond();
                code.MOV(G(rd), v0);
                if (!l) code.MOV(G(rd + 1), v1);
                return EndCond(false);
            }
        }

        BeginCond();
        WReg base = rn == 15 ? S2 : G(rn);
        if (rn == 15) code.MOV(S2, PcValue());
        if (imm) {
            if (u)
                code.ADD(S3, base, off_imm);
            else
                code.SUB(S3, base, off_imm);
        } else {
            if (u)
                code.ADD(S3, base, G(Bits(insn, 3, 0)));
            else
                code.SUB(S3, base, G(Bits(insn, 3, 0)));
        }
        code.MOV(S4, p ? S3 : base); // endereço
        if (l) {
            code.MOV(T1, S4);
            e.Load(sh == 1 ? Mem::R16 : sh == 2 ? Mem::S8 : Mem::S16, G(rd));
        } else if (sh == 1) { // STRH
            code.MOV(T1, S4);
            e.Store(Mem::W16, G(rd));
        } else if (sh == 2) { // LDRD
            code.MOV(T1, S4);
            e.Load(Mem::R32, S5);
            code.ADD(T1, S4, 4);
            e.Load(Mem::R32, G(rd + 1));
            code.MOV(G(rd), S5);
        } else { // STRD
            code.MOV(T1, S4);
            e.Store(Mem::W32, G(rd));
            code.ADD(T1, S4, 4);
            e.Store(Mem::W32, G(rd + 1));
        }
        if (writeback) code.MOV(G(rn), S3);
        return EndCond(false);
    }

    Step BlockTransfer() {
        const bool p = Bit(insn, 24), u = Bit(insn, 23), s = Bit(insn, 22), w = Bit(insn, 21), l = Bit(insn, 20);
        const unsigned rn = Bits(insn, 19, 16);
        const std::uint32_t list = Bits(insn, 15, 0);
        if (s) return Unsupported("arm ldm/stm ^");
        if (rn == 15) return Unsupported("arm ldm base pc");
        if (list == 0) return Unsupported("arm ldm lista vazia");
        const unsigned n = std::popcount(list);
        const bool loads_base = l && (list >> rn) & 1;

        BeginCond();
        // S4 = primeiro endereço, S5 = base nova
        if (u) {
            code.ADD(S4, G(rn), p ? 4 : 0);
            code.ADD(S5, G(rn), 4 * n);
        } else {
            code.SUB(S4, G(rn), 4 * n - (p ? 0 : 4));
            code.SUB(S5, G(rn), 4 * n);
        }
        unsigned k = 0;
        for (unsigned r = 0; r < 16; r++) {
            if (!((list >> r) & 1)) continue;
            code.ADD(T1, S4, 4 * k);
            if (l) {
                e.Load(Mem::R32, r == 15 ? S6 : G(r));
            } else {
                if (r == 15) {
                    code.MOV(S6, PcValue());
                    e.Store(Mem::W32, S6);
                } else {
                    e.Store(Mem::W32, G(r));
                }
            }
            k++;
        }
        if (w && !loads_base) code.MOV(G(rn), S5);
        if (l && ((list >> 15) & 1)) {
            code.MOV(T1, S6);
            e.JumpIndirectInterwork();
            return EndCond(true);
        }
        return EndCond(false);
    }

    // ---------------- LDREX / STREX (monitor exclusivo local) ----------------
    // Os núcleos do 3DS rodam numa thread só no Azahar; o monitor é zerado a cada entrada no código nativo,
    // então um STREX cujo LDREX ficou do outro lado (dynarmic) falha e o laço do jogo tenta de novo.
    Step Exclusive() {
        const unsigned op = Bits(insn, 22, 20); // 0 strex 1 ldrex 2 strexd 3 ldrexd 4 strexb 5 ldrexb 6 strexh 7 ldrexh
        const unsigned rn = Bits(insn, 19, 16), rd = Bits(insn, 15, 12), rt = Bits(insn, 3, 0);
        const bool load = op & 1, dual = (op >> 1) == 1;
        const Mem lk = op >= 6 ? Mem::R16 : op >= 4 ? Mem::R8 : Mem::R32;
        const Mem sk = op >= 6 ? Mem::W16 : op >= 4 ? Mem::W8 : Mem::W32;
        if (Bits(insn, 11, 8) != 0xF || rn == 15) return Unsupported("arm ldrex ?");
        if (load) {
            if (rd == 15 || (dual && ((rd & 1) || rd == 14))) return Unsupported("arm ldrex reg");
            BeginCond();
            code.MOV(S4, G(rn));
            code.MOV(T1, S4);
            e.Load(lk, G(rd));
            if (dual) {
                code.ADD(T1, S4, 4);
                e.Load(Mem::R32, G(rd + 1));
            }
            code.MOV(S5, 1);
            code.STR(S5, Xctx, kExclValid);
            code.STR(S4, Xctx, kExclAddr);
            return EndCond(false);
        }
        if (rd == 15 || rt == 15 || rd == rn || rd == rt || (dual && (rd == rt + 1 || (rt & 1) || rt == 14)))
            return Unsupported("arm strex reg");
        BeginCond();
        Label fail, done;
        code.LDR(S5, Xctx, kExclValid);
        code.CBZ(S5, fail);
        code.LDR(S5, Xctx, kExclAddr);
        code.EOR(S5, S5, G(rn));
        code.CBNZ(S5, fail);
        code.MOV(S4, G(rn));
        code.MOV(T1, S4);
        e.Store(sk, G(rt));
        if (dual) {
            code.ADD(T1, S4, 4);
            e.Store(Mem::W32, G(rt + 1));
        }
        code.MOV(G(rd), WZR);
        code.B(done);
        code.l(fail);
        code.MOV(G(rd), 1);
        code.l(done);
        code.STR(WZR, Xctx, kExclValid);
        return EndCond(false);
    }

    // ---------------- Saltos ----------------
    Step Branch() {
        const bool link = Bit(insn, 24);
        const std::int32_t off = static_cast<std::int32_t>(insn << 8) >> 6;
        const std::uint32_t target = PcValue() + static_cast<std::uint32_t>(off);
        BeginCond();
        if (link) code.MOV(G(14), e.pc + 4);
        e.JumpTo(target);
        return EndCond(true);
    }

    // ---------------- Mídia ----------------
    Step Media() {
        const unsigned op1 = Bits(insn, 24, 20), op2 = Bits(insn, 7, 5);
        const unsigned rn = Bits(insn, 19, 16), rd = Bits(insn, 15, 12), rm = Bits(insn, 3, 0);
        if ((op1 & 0x18) == 0) return Unsupported("arm soma paralela");
        if (op1 == 0x08 && (op2 & 1) == 0) { // PKHBT / PKHTB
            if (rd == 15 || rn == 15 || rm == 15) return Unsupported("arm pkh pc");
            const unsigned sh = Bits(insn, 11, 7);
            const bool tb = Bit(insn, 6);
            BeginCond();
            if (!tb) { // PKHBT: Rd = (Rm LSL sh)[31:16] : Rn[15:0]
                code.LSL(S0, G(rm), sh);
                code.BFXIL(S0, G(rn), 0, 16);
                code.MOV(G(rd), S0);
            } else { // PKHTB: Rd = Rn[31:16] : (Rm ASR sh)[15:0]  (sh=0 -> ASR 32)
                code.ASR(S1, G(rm), sh == 0 ? 31 : sh);
                code.MOV(S0, G(rn));
                code.BFXIL(S0, S1, 0, 16);
                code.MOV(G(rd), S0);
            }
            return EndCond(false);
        }
        if ((op1 & 0x1A) == 0x0A && (op2 & 1) == 0) { // SSAT / USAT
            if (rd == 15 || rm == 15) return Unsupported("arm ssat pc");
            const bool unsign = Bit(insn, 22);
            const unsigned sat = Bits(insn, 20, 16) + (unsign ? 0 : 1);
            const unsigned sh = Bits(insn, 11, 7);
            const bool asr = Bit(insn, 6);
            BeginCond();
            if (asr)
                code.ASR(S0, G(rm), sh == 0 ? 31 : sh);
            else
                code.LSL(S0, G(rm), sh);
            code.SXTW(XS0, S0);
            const std::int64_t hi = unsign ? (sat >= 32 ? 0xFFFFFFFFll : (1ll << sat) - 1) : (1ll << (sat - 1)) - 1;
            const std::int64_t lo = unsign ? 0 : -(1ll << (sat - 1));
            code.MRS(XS6, oaknut::SystemReg::NZCV);
            code.MOV(XS1, static_cast<std::uint64_t>(hi));
            code.MOV(XS2, static_cast<std::uint64_t>(lo));
            Label done, sat_hi, sat_lo;
            code.CMP(XS0, XS1);
            code.B(GT, sat_hi);
            code.CMP(XS0, XS2);
            code.B(LT, sat_lo);
            code.B(done);
            code.l(sat_hi);
            code.MOV(XS0, XS1);
            code.MOV(S7, 1);
            code.STR(S7, Xctx, kQ);
            code.B(done);
            code.l(sat_lo);
            code.MOV(XS0, XS2);
            code.MOV(S7, 1);
            code.STR(S7, Xctx, kQ);
            code.l(done);
            code.MSR(oaknut::SystemReg::NZCV, XS6);
            code.MOV(G(rd), S0);
            return EndCond(false);
        }
        if (op1 == 0x0B && op2 == 1) { // REV
            if (rd == 15 || rm == 15) return Unsupported("arm rev pc");
            BeginCond();
            code.REV(G(rd), G(rm));
            return EndCond(false);
        }
        if (op1 == 0x0B && op2 == 5) { // REV16
            if (rd == 15 || rm == 15) return Unsupported("arm rev16 pc");
            BeginCond();
            code.REV16(G(rd), G(rm));
            return EndCond(false);
        }
        if (op1 == 0x0F && op2 == 5) { // REVSH
            if (rd == 15 || rm == 15) return Unsupported("arm revsh pc");
            BeginCond();
            code.REV16(S0, G(rm));
            code.SXTH(G(rd), S0);
            return EndCond(false);
        }
        if ((op1 & 0x18) == 0x08 && op2 == 3) { // extensões (bits 7-4 = 0111)
            const unsigned kind = op1 & 7; // 0 sxtb16 2 sxtb 3 sxth 4 uxtb16 6 uxtb 7 uxth
            if (kind == 0 || kind == 4 || kind == 1 || kind == 5) return Unsupported("arm extend16");
            if (rd == 15 || rm == 15) return Unsupported("arm extend pc");
            const unsigned rot = Bits(insn, 11, 10) * 8;
            BeginCond();
            WReg src = G(rm);
            if (rot) {
                code.ROR(S0, G(rm), rot);
                src = S0;
            }
            switch (kind) {
            case 2:
                code.SXTB(S1, src);
                break;
            case 3:
                code.SXTH(S1, src);
                break;
            case 6:
                code.UXTB(S1, src);
                break;
            case 7:
                code.UXTH(S1, src);
                break;
            }
            if (rn == 15)
                code.MOV(G(rd), S1);
            else
                code.ADD(G(rd), G(rn), S1);
            return EndCond(false);
        }
        if (op1 == 0x08 && op2 == 5) return Unsupported("arm sel");
        return Unsupported("arm mídia ?");
    }

    // ---------------- Coprocessador ----------------
    Step Coprocessor() {
        const unsigned cp = Bits(insn, 11, 8);
        if (cp == 10 || cp == 11) return TranslateVfp(e, insn);
        if (cp != 15) return Unsupported("arm coprocessador ?");
        if (Bits(insn, 27, 24) != 0xE || !Bit(insn, 4)) return Unsupported("arm cp15 ?");
        const bool l = Bit(insn, 20);
        const unsigned opc1 = Bits(insn, 23, 21), crn = Bits(insn, 19, 16), rt = Bits(insn, 15, 12), opc2 = Bits(insn, 7, 5),
                       crm = Bits(insn, 3, 0);
        if (l && opc1 == 0 && crn == 13 && crm == 0 && opc2 == 3 && rt != 15) { // MRC TPIDRURO
            BeginCond();
            code.LDR(G(rt), Xctx, kTls);
            return EndCond(false);
        }
        if (!l && opc1 == 0 && crn == 7 && ((crm == 10 && (opc2 == 4 || opc2 == 5)) || (crm == 5 && opc2 == 4))) {
            BeginCond();
            code.DMB(oaknut::BarrierOp::ISH);
            return EndCond(false);
        }
        return Unsupported("arm cp15 outro");
    }

    // ---------------- Decodificação ----------------
    Step Run() {
        if (cond == 15) return Unconditional();
        switch (Bits(insn, 27, 25)) {
        case 0: {
            const bool bit4 = Bit(insn, 4), bit7 = Bit(insn, 7);
            if (bit4 && bit7) {
                const unsigned sh = Bits(insn, 6, 5);
                if (sh == 0) {
                    if (Bits(insn, 27, 24) == 0) return Multiply();
                    if (Bit(insn, 23)) return Exclusive();
                    return Unsupported("arm swp");
                }
                return ExtraLoadStore();
            }
            const unsigned opcode = Bits(insn, 24, 21);
            if ((opcode & 0xC) == 0x8 && !Bit(insn, 20)) return Misc();
            return DataProcessing();
        }
        case 1: {
            const unsigned opcode = Bits(insn, 24, 21);
            if ((opcode & 0xC) == 0x8 && !Bit(insn, 20)) {
                if (opcode == 0x9 || opcode == 0xB) return MsrImm();
                return Unsupported("arm movw/movt");
            }
            return DataProcessing();
        }
        case 2:
            return LoadStore();
        case 3:
            if (Bit(insn, 4)) return Media();
            return LoadStore();
        case 4:
            return BlockTransfer();
        case 5:
            return Branch();
        case 6:
            return Coprocessor();
        case 7:
            if (Bit(insn, 24)) {
                if (cond != 14) return Unsupported("arm svc condicional");
                // O SVC roda no dynarmic (kernel do Azahar); a instrução seguinte volta para o nativo
                e.ExitTo(e.pc);
                return Step::End;
            }
            return Coprocessor();
        }
        return Unsupported("arm ?");
    }

    Step Unconditional() {
        if (Bits(insn, 27, 25) == 5) { // BLX imm
            const std::int32_t off = static_cast<std::int32_t>(insn << 8) >> 6;
            const std::uint32_t target = PcValue() + static_cast<std::uint32_t>(off) + (Bit(insn, 24) ? 2 : 0);
            code.MOV(G(14), e.pc + 4);
            e.JumpTo(target | 1);
            return Step::End;
        }
        if ((insn & 0x0D70F000) == 0x0550F000) { // PLD
            return Step::Next;
        }
        if (insn == 0xF57FF01F) { // CLREX
            code.STR(WZR, Xctx, kExclValid);
            return Step::Next;
        }
        return Unsupported("arm incondicional ?");
    }
};

} // namespace

Step TranslateArm(Emitter& e, std::uint32_t insn) {
    Arm a{e, e.code, insn, insn >> 28};
    return a.Run();
}

} // namespace CashewRecomp::Native
