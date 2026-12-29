// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// O operando deslocado do ARM (shifter operand), com o carry exatamente como no ARM11.

#pragma once

#include <bit>
#include "core/cashew_recomp/native/emitter.h"

namespace CashewRecomp::Native {

struct Op2Spec {
    bool imm = false;
    std::uint32_t value = 0; ///< imediato já girado
    bool rotated = false;    ///< o imediato tem rotação (carry = bit 31)
    unsigned rm = 0, type = 0, amount = 0;
    bool reg_shift = false;
    unsigned rs = 0;
};

inline bool DecodeOp2(std::uint32_t insn, bool imm, Op2Spec& s) {
    s = {};
    if (imm) {
        const unsigned rot = ((insn >> 8) & 0xF) * 2;
        s.imm = true;
        s.value = std::rotr(insn & 0xFF, rot);
        s.rotated = rot != 0;
        return true;
    }
    s.rm = insn & 0xF;
    s.type = (insn >> 5) & 3;
    if ((insn >> 4) & 1) {
        s.reg_shift = true;
        s.rs = (insn >> 8) & 0xF;
        return s.rm != 15 && s.rs != 15;
    }
    s.amount = (insn >> 7) & 0x1F;
    return true;
}

/// Calcula o operando. Com `want_carry`, o carry vai para T2 (0/1), ou `carry_unchanged` fica true.
/// Devolve o registrador com o valor (T0, um registrador do ARM11 ou WZR).
inline WReg EmitOp2(Emitter& e, const Op2Spec& s, std::uint32_t pc_value, bool want_carry, bool& carry_unchanged) {
    auto& code = e.code;
    carry_unchanged = true;
    if (s.imm) {
        if (want_carry && s.rotated) {
            code.MOV(T2, s.value >> 31);
            carry_unchanged = false;
        }
        if (s.value == 0) return WZR;
        code.MOV(T0, s.value);
        return T0;
    }
    if (s.reg_shift) {
        const WReg rm = G(s.rm);
        code.AND(S4, G(s.rs), 0xFF);
        if (s.type == 3) { // ROR
            code.ROR(T0, rm, S4);
            if (want_carry) {
                Label has;
                code.LSR(T2, T0, 31);
                code.CBNZ(S4, has);
                code.CSET(T2, CS);
                code.l(has);
                carry_unchanged = false;
            }
            return T0;
        }
        // LSL / LSR / ASR em 64 bits com a quantidade limitada a 63
        Label ok;
        code.LSR(S5, S4, 6);
        code.CBZ(S5, ok);
        code.MOV(S4, 63);
        code.l(ok);
        if (s.type == 2)
            code.SXTW(XS5, rm);
        else
            code.MOV(S5, rm); // estende com zeros
        switch (s.type) {
        case 0:
            code.LSL(XS6, XS5, XS4);
            break;
        case 1:
            code.LSR(XS6, XS5, XS4);
            break;
        case 2:
            code.ASR(XS6, XS5, XS4);
            break;
        }
        if (want_carry) {
            if (s.type == 0) {
                code.UBFX(XT2, XS6, 32, 1);
            } else {
                code.LSL(XS7, XS5, 1);
                if (s.type == 1)
                    code.LSR(XS7, XS7, XS4);
                else
                    code.ASR(XS7, XS7, XS4);
                code.AND(T2, S7, 1);
            }
            Label has;
            code.CBNZ(S4, has);
            code.CSET(T2, CS);
            code.l(has);
            carry_unchanged = false;
        }
        code.MOV(T0, S6);
        return T0;
    }
    // Deslocamento por imediato
    WReg src = G(s.rm);
    if (s.rm == 15) {
        code.MOV(T0, pc_value);
        src = T0;
    }
    const unsigned n = s.amount;
    switch (s.type) {
    case 0: // LSL
        if (n == 0) return src;
        if (want_carry) {
            code.UBFX(T2, src, 32 - n, 1);
            carry_unchanged = false;
        }
        code.LSL(T0, src, n);
        return T0;
    case 1: // LSR (#0 = #32)
        if (want_carry) {
            code.UBFX(T2, src, n == 0 ? 31 : n - 1, 1);
            carry_unchanged = false;
        }
        if (n == 0) return WZR;
        code.LSR(T0, src, n);
        return T0;
    case 2: // ASR (#0 = #32)
        if (want_carry) {
            code.UBFX(T2, src, n == 0 ? 31 : n - 1, 1);
            carry_unchanged = false;
        }
        code.ASR(T0, src, n == 0 ? 31 : n);
        return T0;
    default: // ROR (#0 = RRX)
        if (n == 0) {
            code.CSET(S6, CS);
            if (want_carry) {
                code.AND(T2, src, 1);
                carry_unchanged = false;
            }
            code.EXTR(T0, S6, src, 1);
            return T0;
        }
        if (want_carry) {
            code.UBFX(T2, src, n - 1, 1);
            carry_unchanged = false;
        }
        code.ROR(T0, src, n);
        return T0;
    }
}

/// Deslocamento por imediato sem carry (endereços de LDR/STR)
inline void EmitShiftImmNoCarry(Emitter& e, WReg dst, unsigned rm, unsigned type, unsigned n, std::uint32_t pc_value) {
    auto& code = e.code;
    WReg src = G(rm);
    if (rm == 15) {
        code.MOV(dst, pc_value);
        src = dst;
    }
    switch (type) {
    case 0:
        if (n == 0)
            code.MOV(dst, src);
        else
            code.LSL(dst, src, n);
        break;
    case 1:
        if (n == 0)
            code.MOV(dst, WZR);
        else
            code.LSR(dst, src, n);
        break;
    case 2:
        code.ASR(dst, src, n == 0 ? 31 : n);
        break;
    default:
        if (n == 0) {
            code.CSET(S6, CS);
            code.EXTR(dst, S6, src, 1);
        } else {
            code.ROR(dst, src, n);
        }
        break;
    }
}

} // namespace CashewRecomp::Native
