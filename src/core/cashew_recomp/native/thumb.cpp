// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Tradução das instruções Thumb (16 bits, ARMv6K: Thumb-1 mais REV, SXT/UXT) para ARM64.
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

struct Thumb {
    Emitter& e;
    oaknut::VectorCodeGenerator& code;
    std::uint32_t op;

    std::uint32_t PcValue() const {
        return e.pc + 4;
    }
    std::uint32_t PcAligned() const {
        return (e.pc + 4) & ~3u;
    }
    Step Unsupported(const char* what) {
        e.Uncovered(what);
        return Step::Unsupported;
    }

    // Lista de registradores: empilha ou desempilha. `base` é o registrador do ARM11; sempre com writeback.
    // full_descending: PUSH (STMDB); senão STMIA/LDMIA.
    Step Multiple(unsigned base, std::uint32_t list, bool load, bool decrement, bool writeback) {
        const unsigned n = std::popcount(list);
        if (n == 0) return Unsupported("thumb ldm lista vazia");
        if (decrement) {
            code.SUB(S4, G(base), 4 * n);
            code.MOV(S5, S4);
        } else {
            code.MOV(S4, G(base));
            code.ADD(S5, G(base), 4 * n);
        }
        unsigned k = 0;
        for (unsigned r = 0; r < 16; r++) {
            if (!((list >> r) & 1)) continue;
            code.ADD(T1, S4, 4 * k);
            if (load)
                e.Load(Mem::R32, r == 15 ? S6 : G(r));
            else
                e.Store(Mem::W32, G(r));
            k++;
        }
        if (writeback) code.MOV(G(base), S5);
        if (load && ((list >> 15) & 1)) {
            code.MOV(T1, S6);
            e.JumpIndirectInterwork();
            return Step::End;
        }
        return Step::Next;
    }

    Step Run(std::uint32_t second, bool has_second, unsigned& size) {
        size = 2;
        const unsigned top5 = Bits(op, 15, 11);

        // Deslocamento por imediato (LSL, LSR, ASR)
        if (Bits(op, 15, 13) == 0 && Bits(op, 12, 11) != 3) {
            const unsigned type = Bits(op, 12, 11), n = Bits(op, 10, 6), rm = Bits(op, 5, 3), rd = Bits(op, 2, 0);
            if (type == 0 && n == 0) { // MOVS Rd, Rm
                code.MOV(G(rd), G(rm));
                e.SetNZ(G(rd));
                return Step::Next;
            }
            Op2Spec s;
            s.rm = rm;
            s.type = type;
            s.amount = n;
            bool unchanged;
            const WReg v = EmitOp2(e, s, PcValue(), true, unchanged);
            code.MOV(G(rd), v);
            e.SetNZC(G(rd), unchanged);
            return Step::Next;
        }
        // ADD/SUB registrador ou imediato de 3 bits
        if (top5 == 3) {
            const bool imm = Bit(op, 10), sub = Bit(op, 9);
            const unsigned rn = Bits(op, 5, 3), rd = Bits(op, 2, 0), x = Bits(op, 8, 6);
            if (imm) {
                sub ? code.SUBS(G(rd), G(rn), x) : code.ADDS(G(rd), G(rn), x);
            } else {
                sub ? code.SUBS(G(rd), G(rn), G(x)) : code.ADDS(G(rd), G(rn), G(x));
            }
            return Step::Next;
        }
        // MOV/CMP/ADD/SUB imediato de 8 bits
        if (Bits(op, 15, 13) == 1) {
            const unsigned o = Bits(op, 12, 11), rd = Bits(op, 10, 8), imm = Bits(op, 7, 0);
            switch (o) {
            case 0:
                code.MOV(G(rd), imm);
                e.SetNZ(G(rd));
                break;
            case 1:
                code.SUBS(WZR, G(rd), imm);
                break;
            case 2:
                code.ADDS(G(rd), G(rd), imm);
                break;
            case 3:
                code.SUBS(G(rd), G(rd), imm);
                break;
            }
            return Step::Next;
        }
        // ALU registrador-registrador
        if (Bits(op, 15, 10) == 0x10) {
            const unsigned o = Bits(op, 9, 6), rm = Bits(op, 5, 3), rd = Bits(op, 2, 0);
            const WReg d = G(rd), m = G(rm);
            switch (o) {
            case 0x0:
                code.AND(d, d, m);
                e.SetNZ(d);
                break;
            case 0x1:
                code.EOR(d, d, m);
                e.SetNZ(d);
                break;
            case 0x2: // LSL reg
            case 0x3: // LSR reg
            case 0x4: // ASR reg
            case 0x7: { // ROR reg
                Op2Spec s;
                s.reg_shift = true;
                s.rm = rd;
                s.rs = rm;
                s.type = o == 2 ? 0 : o == 3 ? 1 : o == 4 ? 2 : 3;
                bool unchanged;
                const WReg v = EmitOp2(e, s, PcValue(), true, unchanged);
                code.MOV(d, v);
                e.SetNZC(d, unchanged);
                break;
            }
            case 0x5:
                code.ADCS(d, d, m);
                break;
            case 0x6:
                code.SBCS(d, d, m);
                break;
            case 0x8: // TST
                code.AND(S3, d, m);
                e.SetNZ(S3);
                break;
            case 0x9: // NEG = RSBS Rd, Rm, #0
                code.SUBS(d, WZR, m);
                break;
            case 0xA:
                code.SUBS(WZR, d, m);
                break;
            case 0xB:
                code.ADDS(WZR, d, m);
                break;
            case 0xC:
                code.ORR(d, d, m);
                e.SetNZ(d);
                break;
            case 0xD:
                code.MUL(d, d, m);
                e.SetNZ(d);
                break;
            case 0xE:
                code.BIC(d, d, m);
                e.SetNZ(d);
                break;
            case 0xF:
                code.MVN(d, m);
                e.SetNZ(d);
                break;
            }
            return Step::Next;
        }
        // Registradores altos e BX/BLX
        if (Bits(op, 15, 10) == 0x11) {
            const unsigned o = Bits(op, 9, 8);
            const unsigned rm = Bits(op, 6, 3), rd = (Bit(op, 7) << 3) | Bits(op, 2, 0);
            if (o == 3) {
                const bool link = Bit(op, 7);
                if (link && rm == 15) return Unsupported("thumb blx pc");
                if (rm == 15)
                    code.MOV(T1, PcValue()); // BX PC: vai para ARM em pc+4 (alinhado)
                else
                    code.MOV(T1, G(rm));
                if (link) code.MOV(G(14), (e.pc + 2) | 1);
                e.JumpIndirectInterwork();
                return Step::End;
            }
            WReg m = G(rm);
            if (rm == 15) {
                code.MOV(S0, PcValue());
                m = S0;
            }
            if (o == 1) { // CMP
                if (rd == 15) return Unsupported("thumb cmp pc");
                code.SUBS(WZR, G(rd), m);
                return Step::Next;
            }
            if (rd == 15) {
                // ADD PC, Rm / MOV PC, Rm: fica em Thumb, bit 0 ignorado
                if (o == 0) {
                    code.MOV(T1, PcValue());
                    code.ADD(T1, T1, m);
                } else
                    code.MOV(T1, m);
                code.ORR(T1, T1, 1);
                e.JumpIndirectKey();
                return Step::End;
            }
            if (o == 0)
                code.ADD(G(rd), G(rd), m);
            else
                code.MOV(G(rd), m);
            return Step::Next;
        }
        // LDR literal
        if (top5 == 9) {
            const unsigned rd = Bits(op, 10, 8);
            const std::uint32_t addr = PcAligned() + Bits(op, 7, 0) * 4;
            std::uint32_t value;
            if (Emitter::kFoldLiterals && e.ReadCode32(addr, value)) {
                code.MOV(G(rd), value);
                return Step::Next;
            }
            code.MOV(T1, addr);
            e.Load(Mem::R32, G(rd));
            return Step::Next;
        }
        // LDR/STR com deslocamento em registrador
        if (Bits(op, 15, 12) == 5) {
            const unsigned o = Bits(op, 11, 9), rm = Bits(op, 8, 6), rn = Bits(op, 5, 3), rd = Bits(op, 2, 0);
            code.ADD(T1, G(rn), G(rm));
            switch (o) {
            case 0:
                e.Store(Mem::W32, G(rd));
                break;
            case 1:
                e.Store(Mem::W16, G(rd));
                break;
            case 2:
                e.Store(Mem::W8, G(rd));
                break;
            case 3:
                e.Load(Mem::S8, G(rd));
                break;
            case 4:
                e.Load(Mem::R32, G(rd));
                break;
            case 5:
                e.Load(Mem::R16, G(rd));
                break;
            case 6:
                e.Load(Mem::R8, G(rd));
                break;
            case 7:
                e.Load(Mem::S16, G(rd));
                break;
            }
            return Step::Next;
        }
        // LDR/STR word/byte com imediato
        if (Bits(op, 15, 13) == 3) {
            const bool byte = Bit(op, 12), load = Bit(op, 11);
            const unsigned imm = Bits(op, 10, 6), rn = Bits(op, 5, 3), rd = Bits(op, 2, 0);
            code.ADD(T1, G(rn), byte ? imm : imm * 4);
            if (load)
                e.Load(byte ? Mem::R8 : Mem::R32, G(rd));
            else
                e.Store(byte ? Mem::W8 : Mem::W32, G(rd));
            return Step::Next;
        }
        // LDRH/STRH imediato
        if (Bits(op, 15, 12) == 8) {
            const bool load = Bit(op, 11);
            const unsigned imm = Bits(op, 10, 6), rn = Bits(op, 5, 3), rd = Bits(op, 2, 0);
            code.ADD(T1, G(rn), imm * 2);
            if (load)
                e.Load(Mem::R16, G(rd));
            else
                e.Store(Mem::W16, G(rd));
            return Step::Next;
        }
        // LDR/STR relativo ao SP
        if (Bits(op, 15, 12) == 9) {
            const bool load = Bit(op, 11);
            const unsigned rd = Bits(op, 10, 8);
            code.ADD(T1, G(13), Bits(op, 7, 0) * 4);
            if (load)
                e.Load(Mem::R32, G(rd));
            else
                e.Store(Mem::W32, G(rd));
            return Step::Next;
        }
        // ADD Rd, PC/SP, #imm
        if (Bits(op, 15, 12) == 10) {
            const unsigned rd = Bits(op, 10, 8), imm = Bits(op, 7, 0) * 4;
            if (Bit(op, 11))
                code.ADD(G(rd), G(13), imm);
            else
                code.MOV(G(rd), PcAligned() + imm);
            return Step::Next;
        }
        // Diversos (1011 ....)
        if (Bits(op, 15, 12) == 11) {
            if (Bits(op, 11, 8) == 0) { // ADD/SUB SP, #imm7*4
                const unsigned imm = Bits(op, 6, 0) * 4;
                if (Bit(op, 7))
                    code.SUB(G(13), G(13), imm);
                else
                    code.ADD(G(13), G(13), imm);
                return Step::Next;
            }
            if (Bits(op, 11, 8) == 2) { // SXTH SXTB UXTH UXTB
                const unsigned o = Bits(op, 7, 6), rm = Bits(op, 5, 3), rd = Bits(op, 2, 0);
                switch (o) {
                case 0:
                    code.SXTH(G(rd), G(rm));
                    break;
                case 1:
                    code.SXTB(G(rd), G(rm));
                    break;
                case 2:
                    code.UXTH(G(rd), G(rm));
                    break;
                case 3:
                    code.UXTB(G(rd), G(rm));
                    break;
                }
                return Step::Next;
            }
            if (Bits(op, 11, 8) == 0xA) { // REV REV16 REVSH
                const unsigned o = Bits(op, 7, 6), rm = Bits(op, 5, 3), rd = Bits(op, 2, 0);
                if (o == 2) return Unsupported("thumb rev ?");
                if (o == 0) {
                    code.REV(G(rd), G(rm));
                } else if (o == 1) {
                    code.REV16(G(rd), G(rm));
                } else {
                    code.REV16(S0, G(rm));
                    code.SXTH(G(rd), S0);
                }
                return Step::Next;
            }
            if (Bits(op, 10, 9) == 2) { // PUSH / POP
                const bool load = Bit(op, 11);
                std::uint32_t list = Bits(op, 7, 0);
                if (Bit(op, 8)) list |= load ? (1u << 15) : (1u << 14);
                return Multiple(13, list, load, !load, true);
            }
            if (Bits(op, 11, 8) == 0xE) return Unsupported("thumb bkpt");
            return Unsupported("thumb diversos ?");
        }
        // STMIA / LDMIA
        if (Bits(op, 15, 12) == 12) {
            const bool load = Bit(op, 11);
            const unsigned rn = Bits(op, 10, 8);
            const std::uint32_t list = Bits(op, 7, 0);
            const bool writeback = !(load && ((list >> rn) & 1));
            return Multiple(rn, list, load, false, writeback);
        }
        // B condicional e SVC
        if (Bits(op, 15, 12) == 13) {
            const unsigned c = Bits(op, 11, 8);
            if (c == 15) { // SVC: roda no dynarmic
                e.ExitTo(e.pc | 1);
                return Step::End;
            }
            if (c == 14) return Unsupported("thumb udf");
            const std::int32_t off = static_cast<std::int32_t>(static_cast<std::int8_t>(Bits(op, 7, 0))) * 2;
            const std::uint32_t target = (PcValue() + static_cast<std::uint32_t>(off)) | 1;
            Label skip;
            code.B(ArmCond(c ^ 1), skip);
            e.JumpTo(target);
            code.l(skip);
            return Step::Next;
        }
        // B incondicional
        if (top5 == 0x1C) {
            const std::int32_t off = (static_cast<std::int32_t>(op << 21) >> 20);
            e.JumpTo((PcValue() + static_cast<std::uint32_t>(off)) | 1);
            return Step::End;
        }
        // BL / BLX (par de meias palavras)
        if (top5 == 0x1E) {
            if (!has_second) return Unsupported("thumb bl cortado");
            const unsigned s5 = Bits(second, 15, 11);
            if (s5 != 0x1F && s5 != 0x1D) return Unsupported("thumb bl sem par");
            size = 4;
            const std::int32_t hi = static_cast<std::int32_t>(op << 21) >> 9; // sext(imm11) << 12
            const std::uint32_t lo = Bits(second, 10, 0) << 1;
            const std::uint32_t target = PcValue() + static_cast<std::uint32_t>(hi) + lo;
            code.MOV(G(14), (e.pc + 4) | 1);
            if (s5 == 0x1F)
                e.JumpTo(target | 1);
            else
                e.JumpTo(target & ~3u);
            return Step::End;
        }
        return Unsupported("thumb ?");
    }
};

} // namespace

Step TranslateThumb(Emitter& e, std::uint32_t first, std::uint32_t second, bool has_second, unsigned& size) {
    Thumb t{e, e.code, first};
    return t.Run(second, has_second, size);
}

} // namespace CashewRecomp::Native
