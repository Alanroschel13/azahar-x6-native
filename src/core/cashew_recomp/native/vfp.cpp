// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// VFPv2 (coprocessadores 10 e 11) do ARM11 para ARM64.
// Os registradores do VFP ficam em Ctx::ext (S0-S31 = D0-D15); cada instrução lê e grava ali.
// O FPCR do ARM64 recebe DN, FZ e o arredondamento do FPSCR, então as contas dão o mesmo resultado.
// As flags do VCMP vão para o FPSCR guardado (bits 31-28); as flags inteiras do ARM11 ficam no NZCV do host.
// Regra: uma instrução não coberta devolve Step::Unsupported ANTES de emitir qualquer coisa.

#include "core/cashew_recomp/native/emitter.h"

namespace CashewRecomp::Native {

namespace {

inline std::uint32_t Bits(std::uint32_t v, unsigned hi, unsigned lo) {
    return (v >> lo) & ((1u << (hi - lo + 1)) - 1);
}
inline bool Bit(std::uint32_t v, unsigned b) {
    return (v >> b) & 1;
}

using oaknut::DReg;
using oaknut::SReg;
constexpr SReg Fs0{0}, Fs1{1}, Fs2{2}, Fs3{3};
constexpr DReg Fd0{0}, Fd1{1}, Fd2{2}, Fd3{3};

struct Vfp {
    Emitter& e;
    oaknut::VectorCodeGenerator& code;
    std::uint32_t insn;
    unsigned cond;

    Step Unsupported(const char* what) {
        e.Uncovered(what);
        return Step::Unsupported;
    }

    Label skip;
    bool conditional = false;
    void BeginCond() {
        if (cond != 14) {
            conditional = true;
            code.B(ArmCond(cond ^ 1), skip);
        }
    }
    Step EndCond() {
        if (conditional) code.l(skip);
        return Step::Next;
    }

    // Índices: simples = (Vx << 1) | bit; duplo = (bit << 4) | Vx (só 0-15 no VFPv2)
    unsigned Sd() const {
        return (Bits(insn, 15, 12) << 1) | Bit(insn, 22);
    }
    unsigned Sn() const {
        return (Bits(insn, 19, 16) << 1) | Bit(insn, 7);
    }
    unsigned Sm() const {
        return (Bits(insn, 3, 0) << 1) | Bit(insn, 5);
    }
    unsigned Dd() const {
        return (Bit(insn, 22) << 4) | Bits(insn, 15, 12);
    }
    unsigned Dn() const {
        return (Bit(insn, 7) << 4) | Bits(insn, 19, 16);
    }
    unsigned Dm() const {
        return (Bit(insn, 5) << 4) | Bits(insn, 3, 0);
    }

    void LoadS(SReg r, unsigned s) {
        code.LDR(r, Xctx, kExt + 4 * s);
    }
    void StoreS(SReg r, unsigned s) {
        code.STR(r, Xctx, kExt + 4 * s);
    }
    void LoadD(DReg r, unsigned d) {
        code.LDR(r, Xctx, kExt + 8 * d);
    }
    void StoreD(DReg r, unsigned d) {
        code.STR(r, Xctx, kExt + 8 * d);
    }

    // ---------------- Contas ----------------
    template <typename R>
    void Arith(unsigned opc, R d, R n, R m, R t) {
        switch (opc) {
        case 0: // VMLA: FPAdd(d, FPMul(n,m)) (duas arredondagens, não é fundida)
            code.FMUL(t, n, m);
            code.FADD(d, d, t);
            break;
        case 1: // VMLS: FPAdd(d, FPNeg(FPMul(n,m))) (a negação também vira o sinal de um NaN)
            code.FMUL(t, n, m);
            code.FNEG(t, t);
            code.FADD(d, d, t);
            break;
        case 2: // VNMLS: FPAdd(FPNeg(d), FPMul(n,m))
            code.FMUL(t, n, m);
            code.FNEG(d, d);
            code.FADD(d, d, t);
            break;
        case 3: // VNMLA: FPAdd(FPNeg(d), FPNeg(FPMul(n,m)))
            code.FMUL(t, n, m);
            code.FNEG(t, t);
            code.FNEG(d, d);
            code.FADD(d, d, t);
            break;
        case 4:
            code.FMUL(d, n, m);
            break;
        case 5: // VNMUL
            code.FNMUL(d, n, m);
            break;
        case 6:
            code.FADD(d, n, m);
            break;
        case 7:
            code.FSUB(d, n, m);
            break;
        case 8:
            code.FDIV(d, n, m);
            break;
        }
    }

    Step DataProcessing() {
        const bool dbl = Bit(insn, 8);
        const bool p = Bit(insn, 23), q = Bit(insn, 21), r = Bit(insn, 20), s = Bit(insn, 6);
        const unsigned opc = (p << 3) | (q << 2) | (r << 1) | s;
        if (opc == 0xF || opc == 0xE) return Extension(dbl);
        if (opc > 8) return Unsupported("vfp op ?");
        if (dbl && (Dd() > 15 || Dn() > 15 || Dm() > 15)) return Unsupported("vfp d16-d31");
        BeginCond();
        if (dbl) {
            LoadD(Fd1, Dn());
            LoadD(Fd2, Dm());
            if (opc <= 3) LoadD(Fd0, Dd());
            Arith(opc, Fd0, Fd1, Fd2, Fd3);
            StoreD(Fd0, Dd());
        } else {
            LoadS(Fs1, Sn());
            LoadS(Fs2, Sm());
            if (opc <= 3) LoadS(Fs0, Sd());
            Arith(opc, Fs0, Fs1, Fs2, Fs3);
            StoreS(Fs0, Sd());
        }
        return EndCond();
    }

    Step Extension(bool dbl) {
        if (!Bit(insn, 23) || !Bit(insn, 21) || !Bit(insn, 20)) return Unsupported("vfp ext ?");
        const unsigned op = (Bits(insn, 19, 16) << 1) | Bit(insn, 7);
        switch (op) {
        case 0x00: // VMOV reg
        case 0x01: // VABS
        case 0x02: // VNEG
        case 0x03: { // VSQRT
            if (dbl && (Dd() > 15 || Dm() > 15)) return Unsupported("vfp d16-d31");
            BeginCond();
            if (dbl) {
                LoadD(Fd1, Dm());
                if (op == 0) code.FMOV(Fd0, Fd1);
                if (op == 1) code.FABS(Fd0, Fd1);
                if (op == 2) code.FNEG(Fd0, Fd1);
                if (op == 3) code.FSQRT(Fd0, Fd1);
                StoreD(Fd0, Dd());
            } else {
                LoadS(Fs1, Sm());
                if (op == 0) code.FMOV(Fs0, Fs1);
                if (op == 1) code.FABS(Fs0, Fs1);
                if (op == 2) code.FNEG(Fs0, Fs1);
                if (op == 3) code.FSQRT(Fs0, Fs1);
                StoreS(Fs0, Sd());
            }
            return EndCond();
        }
        case 0x08: // VCMP
        case 0x09: // VCMPE
        case 0x0A: // VCMP #0
        case 0x0B: { // VCMPE #0
            const bool with_zero = op >= 0x0A, signal = op & 1;
            if (dbl && (Dd() > 15 || Dm() > 15)) return Unsupported("vfp d16-d31");
            BeginCond();
            code.MRS(XS6, oaknut::SystemReg::NZCV);
            if (dbl) {
                LoadD(Fd0, Dd());
                if (with_zero) {
                    signal ? code.FCMPE(Fd0, 0.0) : code.FCMP(Fd0, 0.0);
                } else {
                    LoadD(Fd1, Dm());
                    signal ? code.FCMPE(Fd0, Fd1) : code.FCMP(Fd0, Fd1);
                }
            } else {
                LoadS(Fs0, Sd());
                if (with_zero) {
                    signal ? code.FCMPE(Fs0, 0.0) : code.FCMP(Fs0, 0.0);
                } else {
                    LoadS(Fs1, Sm());
                    signal ? code.FCMPE(Fs0, Fs1) : code.FCMP(Fs0, Fs1);
                }
            }
            code.MRS(XS7, oaknut::SystemReg::NZCV);
            code.MSR(oaknut::SystemReg::NZCV, XS6);
            code.LDR(S5, Xctx, kFpscr);
            code.AND(S5, S5, 0x0FFFFFFF);
            code.ORR(S5, S5, S7);
            code.STR(S5, Xctx, kFpscr);
            return EndCond();
        }
        case 0x0F: { // VCVT entre simples e duplo
            if (dbl ? Dm() > 15 : Dd() > 15) return Unsupported("vfp d16-d31");
            BeginCond();
            if (dbl) { // F32 <- F64
                LoadD(Fd1, Dm());
                code.FCVT(Fs0, Fd1);
                StoreS(Fs0, Sd());
            } else { // F64 <- F32
                LoadS(Fs1, Sm());
                code.FCVT(Fd0, Fs1);
                StoreD(Fd0, Dd());
            }
            return EndCond();
        }
        case 0x10: // VCVT.F.U32
        case 0x11: { // VCVT.F.S32
            const bool sign = op & 1;
            if (dbl && Dd() > 15) return Unsupported("vfp d16-d31");
            BeginCond();
            code.LDR(S5, Xctx, kExt + 4 * Sm());
            if (dbl) {
                sign ? code.SCVTF(Fd0, S5) : code.UCVTF(Fd0, S5);
                StoreD(Fd0, Dd());
            } else {
                sign ? code.SCVTF(Fs0, S5) : code.UCVTF(Fs0, S5);
                StoreS(Fs0, Sd());
            }
            return EndCond();
        }
        case 0x18: // VCVTR.U32 (arredondamento do FPSCR)
        case 0x19: // VCVT.U32 (para zero)
        case 0x1A: // VCVTR.S32
        case 0x1B: { // VCVT.S32
            const bool sign = op >= 0x1A, toward_zero = op & 1;
            if (dbl && Dm() > 15) return Unsupported("vfp d16-d31");
            BeginCond();
            if (dbl) {
                LoadD(Fd1, Dm());
                if (!toward_zero) code.FRINTX(Fd1, Fd1);
                sign ? code.FCVTZS(S5, Fd1) : code.FCVTZU(S5, Fd1);
            } else {
                LoadS(Fs1, Sm());
                if (!toward_zero) code.FRINTX(Fs1, Fs1);
                sign ? code.FCVTZS(S5, Fs1) : code.FCVTZU(S5, Fs1);
            }
            code.STR(S5, Xctx, kExt + 4 * Sd());
            return EndCond();
        }
        default:
            return Unsupported("vfp ext outro");
        }
    }

    // ---------------- Transferências ----------------
    Step RegisterTransfer() {
        // VMRS / VMSR
        if (Bits(insn, 23, 21) == 7 && Bits(insn, 11, 8) == 10 && Bits(insn, 7, 0) == 0x10) {
            const bool l = Bit(insn, 20);
            const unsigned reg = Bits(insn, 19, 16), rt = Bits(insn, 15, 12);
            if (reg != 1) return Unsupported("vfp vmrs fpexc/fpsid");
            if (!l && rt == 15) return Unsupported("vfp vmsr pc");
            BeginCond();
            if (l) {
                code.LDR(S5, Xctx, kFpscr);
                // as flags de exceção acumuladas estão no FPSR do host
                code.MRS(XS6, oaknut::SystemReg::FPSR);
                code.MOV(S7, 0x9Fu);
                code.AND(S6, S6, S7);
                code.BIC(S5, S5, S7);
                code.ORR(S5, S5, S6);
                if (rt == 15) { // APSR_nzcv
                    code.AND(S5, S5, 0xF0000000);
                    code.MSR(oaknut::SystemReg::NZCV, XS5);
                } else {
                    code.MOV(G(rt), S5);
                }
            } else {
                code.STR(G(rt), Xctx, kFpscr);
                code.AND(S5, G(rt), 0x03C00000);
                code.MSR(oaknut::SystemReg::FPCR, XS5);
                code.MOV(S7, 0x9Fu);
                code.AND(S5, G(rt), S7);
                code.MSR(oaknut::SystemReg::FPSR, XS5);
                // Modo vetor (LEN/STRIDE) não é traduzido: o dynarmic segue da próxima instrução
                Label scalar;
                code.AND(S5, G(rt), 0x003F0000);
                code.CBZ(S5, scalar);
                e.ExitTo(e.pc + 4);
                code.l(scalar);
            }
            return EndCond();
        }
        // VMOV entre núcleo e simples
        if (Bits(insn, 23, 21) == 0 && Bits(insn, 11, 8) == 10 && Bits(insn, 6, 0) == 0x10) {
            const bool l = Bit(insn, 20);
            const unsigned rt = Bits(insn, 15, 12);
            if (rt == 15) return Unsupported("vfp vmov pc");
            BeginCond();
            if (l)
                code.LDR(G(rt), Xctx, kExt + 4 * Sn());
            else
                code.STR(G(rt), Xctx, kExt + 4 * Sn());
            return EndCond();
        }
        // VMOV entre núcleo e metade de um duplo (Dd[x])
        if (Bits(insn, 11, 8) == 11 && Bits(insn, 6, 0) == 0x10 && Bit(insn, 22) == 0 && Bit(insn, 23) == 0) {
            const bool l = Bit(insn, 20), hi = Bit(insn, 21);
            const unsigned rt = Bits(insn, 15, 12), d = (Bit(insn, 7) << 4) | Bits(insn, 19, 16);
            if (rt == 15 || d > 15) return Unsupported("vfp vmov escalar");
            BeginCond();
            if (l)
                code.LDR(G(rt), Xctx, kExt + 8 * d + (hi ? 4 : 0));
            else
                code.STR(G(rt), Xctx, kExt + 8 * d + (hi ? 4 : 0));
            return EndCond();
        }
        return Unsupported("vfp transferência ?");
    }

    Step TwoRegisterTransfer() {
        // VMOV Rt, Rt2 <-> Dm / {Sm, Sm+1}
        const bool l = Bit(insn, 20), dbl = Bit(insn, 8);
        const unsigned rt2 = Bits(insn, 19, 16), rt = Bits(insn, 15, 12);
        if (rt == 15 || rt2 == 15 || (l && rt == rt2)) return Unsupported("vfp vmov2 pc");
        if (Bits(insn, 7, 6) != 0 || !Bit(insn, 4)) return Unsupported("vfp vmov2 ?");
        unsigned off;
        if (dbl) {
            const unsigned m = (Bit(insn, 5) << 4) | Bits(insn, 3, 0);
            if (m > 15) return Unsupported("vfp d16");
            off = kExt + 8 * m;
        } else {
            const unsigned m = (Bits(insn, 3, 0) << 1) | Bit(insn, 5);
            if (m == 31) return Unsupported("vfp vmov2 s31");
            off = kExt + 4 * m;
        }
        BeginCond();
        if (l) {
            code.LDR(G(rt), Xctx, off);
            code.LDR(G(rt2), Xctx, off + 4);
        } else {
            code.STR(G(rt), Xctx, off);
            code.STR(G(rt2), Xctx, off + 4);
        }
        return EndCond();
    }

    Step LoadStore() {
        const bool p = Bit(insn, 24), u = Bit(insn, 23), w = Bit(insn, 21), l = Bit(insn, 20), dbl = Bit(insn, 8);
        const unsigned rn = Bits(insn, 19, 16), imm8 = Bits(insn, 7, 0);
        // VLDR / VSTR
        if (p && !w) {
            const unsigned off = imm8 * 4;
            if (dbl && Dd() > 15) return Unsupported("vfp d16");
            const unsigned base_ext = dbl ? kExt + 8 * Dd() : kExt + 4 * Sd();
            if (Emitter::kFoldLiterals && l && rn == 15) { // literal no .text
                const std::uint32_t pcv = (e.pc + 8) & ~3u;
                const std::uint32_t addr = u ? pcv + off : pcv - off;
                std::uint32_t v0, v1 = 0;
                if (e.ReadCode32(addr, v0) && (!dbl || e.ReadCode32(addr + 4, v1))) {
                    BeginCond();
                    code.MOV(S5, v0);
                    code.STR(S5, Xctx, base_ext);
                    if (dbl) {
                        code.MOV(S5, v1);
                        code.STR(S5, Xctx, base_ext + 4);
                    }
                    return EndCond();
                }
            }
            BeginCond();
            if (rn == 15)
                code.MOV(S4, (e.pc + 8) & ~3u);
            else
                code.MOV(S4, G(rn));
            if (u)
                code.ADD(S4, S4, off);
            else
                code.SUB(S4, S4, off);
            Transfer(l, base_ext, dbl ? 2 : 1);
            return EndCond();
        }
        // VLDM / VSTM: IA (com ou sem writeback) ou DB com writeback
        const bool ia = !p && u, db = p && !u && w;
        if (!ia && !db) return Unsupported("vfp vldm modo ?");
        if (rn == 15) return Unsupported("vfp vldm pc");
        if (dbl && (imm8 & 1)) return Unsupported("vfp fldmx");
        const unsigned words = imm8;
        if (words == 0) return Unsupported("vfp vldm vazio");
        const unsigned first = dbl ? Dd() : Sd();
        if (dbl ? (first + words / 2 > 16) : (first + words > 32)) return Unsupported("vfp vldm fora");
        const unsigned base_ext = dbl ? kExt + 8 * first : kExt + 4 * first;
        BeginCond();
        if (ia) {
            code.MOV(S4, G(rn));
            if (w) code.ADD(G(rn), G(rn), words * 4);
        } else {
            code.SUB(S4, G(rn), words * 4);
            code.MOV(G(rn), S4);
        }
        Transfer(l, base_ext, words);
        return EndCond();
    }

    /// Copia `words` palavras entre a memória (a partir de S4) e Ctx::ext (a partir de base_ext)
    void Transfer(bool load, unsigned base_ext, unsigned words) {
        for (unsigned k = 0; k < words; k++) {
            code.ADD(T1, S4, 4 * k);
            if (load) {
                e.Load(Mem::R32, S5);
                code.STR(S5, Xctx, base_ext + 4 * k);
            } else {
                code.LDR(S5, Xctx, base_ext + 4 * k);
                e.Store(Mem::W32, S5);
            }
        }
    }

    Step Run() {
        if (cond == 15) return Unsupported("vfp incondicional");
        const unsigned top = Bits(insn, 27, 24);
        if (top == 0xE) {
            if (Bit(insn, 4)) return RegisterTransfer();
            return DataProcessing();
        }
        if (top == 0xC || top == 0xD) {
            if (Bits(insn, 27, 21) == 0x62) return TwoRegisterTransfer();
            return LoadStore();
        }
        return Unsupported("vfp ?");
    }
};

} // namespace

Step TranslateVfp(Emitter& e, std::uint32_t insn) {
    Vfp v{e, e.code, insn, insn >> 28};
    return v.Run();
}

} // namespace CashewRecomp::Native
