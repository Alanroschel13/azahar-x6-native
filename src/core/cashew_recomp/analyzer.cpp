// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <algorithm>
#include <array>
#include <cstdio>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include "core/cashew_recomp/analyzer.h"

namespace CashewRecomp {
namespace {

// Marca de cada meia-palavra (2 bytes) do .text
enum Mark : std::uint8_t {
    Unknown = 0,
    ArmInsn,   ///< primeira metade de uma instrução ARM
    ThumbInsn, ///< instrução Thumb (ou primeira metade do BL)
    Cont,      ///< segunda metade de uma instrução de 4 bytes
    Data,      ///< literal lido pelo código
};

/// O que uma instrução faz com o fluxo
struct Flow {
    bool valid = true;
    bool ends = false;         ///< nada depois dela neste caminho (sem condição)
    bool conditional = false;  ///< ends, mas só se a condição passar: o caminho seguinte continua
    bool is_return = false;
    bool indirect = false;     ///< salto por registrador que não é retorno
    std::int64_t branch = -1;  ///< alvo de B dentro da função
    bool branch_thumb = false;
    std::int64_t call = -1;    ///< alvo de BL / BLX
    bool call_thumb = false;
    bool link = false;         ///< chamada (BL, BLX): a instrução seguinte é um ponto de retorno
    std::int64_t literal = -1; ///< endereço de um literal lido
    std::uint32_t literal_size = 0;
    bool literal_to_pc = false; ///< LDR PC, =endereço
    std::uint32_t size = 4;
};

std::int32_t SignExtend(std::uint32_t value, int bits) {
    const std::uint32_t m = 1u << (bits - 1);
    return static_cast<std::int32_t>((value ^ m) - m);
}

std::uint32_t ArmImm(std::uint32_t ins) {
    const std::uint32_t imm = ins & 0xFF;
    const std::uint32_t rot = ((ins >> 8) & 0xF) * 2;
    return rot ? (imm >> rot) | (imm << (32 - rot)) : imm;
}

Flow DecodeArm(std::uint32_t pc, std::uint32_t ins, std::uint32_t prev) {
    Flow f;
    f.size = 4;
    const std::uint32_t cond = ins >> 28;
    const bool always = cond == 0xE;

    if (cond == 0xF) {
        if ((ins & 0x0E000000) == 0x0A000000) { // BLX imediato: chama Thumb
            const std::int32_t off = SignExtend(ins & 0xFFFFFF, 24) * 4 + ((ins >> 23) & 2);
            f.call = static_cast<std::int64_t>(pc) + 8 + off;
            f.call_thumb = true;
            f.link = true;
            return f;
        }
        if ((ins & 0x0D70F000) == 0x0550F000) return f;           // PLD
        if ((ins & 0x0FF10020) == 0x01000000) return f;           // CPS
        if ((ins & 0x0FFFFDFF) == 0x01010000) return f;           // SETEND
        if (ins == 0xF57FF01F) return f;                          // CLREX
        if ((ins & 0x0E5FFFE0) == 0x084D0500) return f;           // SRS
        if ((ins & 0x0E50FFFF) == 0x08100A00) {                   // RFE: volta de exceção
            f.ends = true;
            f.is_return = true;
            return f;
        }
        f.valid = false;
        return f;
    }

    const auto end_here = [&](bool is_return) {
        f.ends = true;
        f.conditional = !always;
        f.is_return = is_return;
        f.indirect = !is_return;
        // MOV LR, PC logo antes: é uma chamada à moda antiga, o caminho continua
        if (!is_return && prev == 0xE1A0E00F) {
            f.ends = false;
            f.indirect = false;
            f.link = true;
        }
    };

    // Permanentemente indefinida (UDF): o compilador usa como armadilha; nada depois dela
    if ((ins & 0x0FF000F0) == 0x07F000F0) {
        f.ends = true;
        return f;
    }

    switch ((ins >> 25) & 7) {
    case 0b101: { // B / BL
        const std::int64_t target = static_cast<std::int64_t>(pc) + 8 + SignExtend(ins & 0xFFFFFF, 24) * 4;
        if (ins & (1u << 24)) {
            f.call = target;
            f.link = true;
        } else {
            f.branch = target;
            f.ends = true;
            f.conditional = !always;
        }
        return f;
    }
    case 0b100: { // LDM / STM
        const bool load = ins & (1u << 20);
        if (load && (ins & (1u << 15))) end_here(true);
        return f;
    }
    case 0b110:
    case 0b111: {
        if ((ins & 0x0F000000) == 0x0F000000) return f; // SVC
        const std::uint32_t cp = (ins >> 8) & 0xF;
        if (cp != 10 && cp != 11 && cp != 15) { // só VFP e CP15 existem no ARM11 do 3DS
            f.valid = false;
            return f;
        }
        if ((ins & 0x0F3F0E00) == 0x0D1F0A00) { // VLDR literal
            const std::uint32_t off = (ins & 0xFF) * 4;
            const std::int64_t base = static_cast<std::int64_t>(pc) + 8;
            f.literal = (ins & (1u << 23)) ? base + off : base - off;
            f.literal_size = (ins & (1u << 8)) ? 8 : 4;
        }
        return f;
    }
    case 0b010:
    case 0b011: { // LDR / STR
        if (((ins >> 25) & 7) == 0b011 && (ins & 0x10)) return f; // mídia (UXTB, REV...)
        const bool load = ins & (1u << 20);
        const std::uint32_t rn = (ins >> 16) & 0xF;
        const std::uint32_t rd = (ins >> 12) & 0xF;
        const bool reg_offset = ins & (1u << 25);
        if (load && rn == 15 && !reg_offset) {
            const std::uint32_t off = ins & 0xFFF;
            const std::int64_t base = static_cast<std::int64_t>(pc) + 8;
            f.literal = (ins & (1u << 23)) ? base + off : base - off;
            f.literal_size = (ins & (1u << 22)) ? 1 : 4;
            if (rd == 15) {
                f.literal_to_pc = true;
                f.ends = true;
                f.conditional = !always;
            }
            return f;
        }
        if (load && rd == 15) {
            // LDR PC, [SP], #4 é o retorno de função com um registrador só
            const bool pop = rn == 13 && (ins & 0x0FFF0FFF) == 0x049D0004;
            end_here(pop);
        }
        return f;
    }
    default: { // 000 / 001: processamento de dados e afins
        if ((ins & 0x0FFFFFD0) == 0x012FFF10) { // BX / BLX registrador
            const std::uint32_t rm = ins & 0xF;
            if (ins & 0x20) { // BLX: chamada indireta, continua
                f.link = true;
                return f;
            }
            end_here(rm == 14);
            return f;
        }
        const bool imm = ins & (1u << 25);
        if (!imm && (ins & 0x90) == 0x90) { // carga/armazenamento "misc" (LDRH, LDRD...)
            const std::uint32_t rn = (ins >> 16) & 0xF;
            const bool load = ins & (1u << 20);
            const std::uint32_t op = (ins >> 5) & 3;
            if (op != 0 && rn == 15 && (ins & (1u << 22))) {
                const std::uint32_t off = ((ins >> 4) & 0xF0) | (ins & 0xF);
                const std::int64_t base = static_cast<std::int64_t>(pc) + 8;
                f.literal = (ins & (1u << 23)) ? base + off : base - off;
                f.literal_size = (!load && op == 2) ? 8 : (op == 2 && load ? 1 : 2);
            }
            return f;
        }
        const std::uint32_t opcode = (ins >> 21) & 0xF;
        const std::uint32_t rd = (ins >> 12) & 0xF;
        const bool test = opcode >= 8 && opcode <= 11;
        if (rd == 15 && !test) {
            const std::uint32_t rn = (ins >> 16) & 0xF;
            const bool mov_lr = opcode == 0xD && !imm && (ins & 0xFFF) == 14; // MOV PC, LR
            (void)rn;
            end_here(mov_lr);
        }
        return f;
    }
    }
}

Flow DecodeThumb(std::uint32_t pc, std::uint16_t ins, std::uint16_t next) {
    Flow f;
    f.size = 2;
    const std::uint32_t top5 = ins >> 11;

    if (top5 == 0b11110) { // BL / BLX: duas metades
        const std::uint32_t h = next >> 11;
        if (h != 0b11111 && h != 0b11101) {
            f.valid = false;
            return f;
        }
        const std::int32_t off = SignExtend(((ins & 0x7FFu) << 12) | ((next & 0x7FFu) << 1), 23);
        f.size = 4;
        f.link = true;
        if (h == 0b11111) {
            f.call = static_cast<std::int64_t>(pc) + 4 + off;
            f.call_thumb = true;
        } else {
            if (next & 1) {
                f.valid = false;
                return f;
            }
            f.call = (static_cast<std::int64_t>(pc + 4) & ~3LL) + off;
            f.call_thumb = false;
        }
        return f;
    }
    if (top5 == 0b11111 || top5 == 0b11101) { // segunda metade sozinha ou Thumb-2 (não existe no ARMv6K)
        f.valid = false;
        return f;
    }
    if (top5 == 0b11100) { // B incondicional
        f.branch = static_cast<std::int64_t>(pc) + 4 + SignExtend(ins & 0x7FF, 11) * 2;
        f.branch_thumb = true;
        f.ends = true;
        return f;
    }
    if ((ins >> 12) == 0b1101) {
        const std::uint32_t cond = (ins >> 8) & 0xF;
        if (cond == 0xF) return f; // SVC
        if (cond == 0xE) {         // UDF
            f.ends = true;
            return f;
        }
        f.branch = static_cast<std::int64_t>(pc) + 4 + SignExtend(ins & 0xFF, 8) * 2;
        f.branch_thumb = true;
        f.ends = true;
        f.conditional = true;
        return f;
    }
    if ((ins >> 12) == 0b1011) { // diversas do ARMv6
        const std::uint32_t op = ins >> 8;
        switch (op) {
        case 0xB0: case 0xB2: case 0xB4: case 0xB5: case 0xB6: case 0xBA: case 0xBC:
            return f;
        case 0xBD: // POP {..., PC}
            f.ends = true;
            f.is_return = true;
            return f;
        case 0xBE: // BKPT
            f.ends = true;
            return f;
        default:
            f.valid = false;
            return f;
        }
    }
    if ((ins & 0xFF00) == 0x4700) { // BX / BLX registrador
        if (ins & 0x80) { // BLX: chamada indireta
            f.link = true;
            return f;
        }
        const std::uint32_t rm = (ins >> 3) & 0xF;
        f.ends = true;
        f.is_return = rm == 14;
        f.indirect = rm != 14;
        return f;
    }
    if ((ins & 0xFC00) == 0x4400) { // ADD / MOV com registradores altos
        const std::uint32_t rd = (ins & 7) | ((ins >> 4) & 8);
        const std::uint32_t op = (ins >> 8) & 3;
        if (rd == 15 && op != 1) { // CMP não escreve
            const std::uint32_t rm = (ins >> 3) & 0xF;
            f.ends = true;
            f.is_return = op == 2 && rm == 14;
            f.indirect = !f.is_return;
        }
        return f;
    }
    if ((ins >> 11) == 0b01001) { // LDR Rd, [PC, #imm]
        f.literal = (static_cast<std::int64_t>(pc + 4) & ~3LL) + (ins & 0xFF) * 4;
        f.literal_size = 4;
        return f;
    }
    return f;
}

class Analyzer {
public:
    explicit Analyzer(const Program& p) : prog(p) {
        base = p.code.addr;
        size = static_cast<std::uint32_t>(p.code.bytes.size());
        marks.assign(size / 2 + 1, Unknown);
    }

    Result Run() {
        Seed(prog.entry & ~1u, prog.entry & 1, Origin::Entry);
        for (const std::uint32_t e : prog.extra_entries) Seed(e & ~1u, e & 1, Origin::Extra);
        Drain();

        // Ponteiros de função guardados nos dados (vtables, tabelas de callbacks)
        for (const Segment& seg : prog.data) {
            for (std::size_t i = 0; i + 4 <= seg.bytes.size(); i += 4) {
                const std::uint32_t v = Word(seg.bytes, i);
                if (InCode(v & ~1u)) Seed(v & ~1u, v & 1, Origin::DataPointer);
            }
        }
        Drain();

        // Funções que ninguém chama: primeiro do começo de cada buraco, depois pelos começos típicos (PUSH {.., LR})
        ScanGaps();
        for (std::uint32_t off = 0; off + 4 <= size; off += 2) {
            if (marks[off / 2] != Unknown) continue;
            const std::uint32_t a = base + off;
            if ((off & 3) == 0) {
                const std::uint32_t w = Word(prog.code.bytes, off);
                if ((w & 0xFFFF4000) == 0xE92D4000) Seed(a, false, Origin::Prologue);
            }
            const std::uint16_t h = Half(off);
            if ((h & 0xFF00) == 0xB500) Seed(a, true, Origin::Prologue);
        }
        Drain();
        ScanGaps();
        SharedTails();
        return Finish();
    }

    /// Funções que ninguém chama ficam nos buracos entre as outras: tenta decodificar a partir do começo de cada buraco
    void ScanGaps() {
        for (int round = 0; round < 64; ++round) {
            const std::size_t before = functions.size();
            std::uint32_t off = 0;
            while (off + 4 <= size) {
                if (marks[off / 2] != Unknown) {
                    off += 2;
                    continue;
                }
                std::uint32_t end = off;
                while (end < size && marks[end / 2] == Unknown) end += 2;
                // Modo do vizinho de antes: o código de um mesmo arquivo costuma ser todo ARM ou todo Thumb
                bool thumb = false;
                for (std::int64_t k = static_cast<std::int64_t>(off) / 2 - 1; k >= 0; --k) {
                    if (marks[k] == ThumbInsn) { thumb = true; break; }
                    if (marks[k] == ArmInsn) break;
                }
                for (const bool mode : {thumb, !thumb}) {
                    std::uint32_t a = off;
                    if (!mode) a = (a + 3) & ~3u;
                    if (a + 4 > end) continue;
                    // Preenchimento de zeros entre funções
                    while (a + 4 <= end && Half(a) == 0 && Half(a + 2) == 0) a += 4;
                    // Alinhamento do Thumb: MOV R8, R8 (ou zero) solto antes de uma função alinhada em 4
                    if (mode && (a & 2) && a + 4 <= end && (Half(a) == 0x46C0 || Half(a) == 0)) a += 2;
                    if (a + 4 > end) continue;
                    const std::size_t had = functions.size();
                    queue.push_back({base + a, mode, Origin::Gap});
                    Drain();
                    if (functions.size() > had) break;
                }
                off = end;
            }
            if (functions.size() == before) break;
        }
    }

private:
    struct Candidate {
        std::uint32_t addr;
        bool thumb;
        Origin origin;
    };

    const Program& prog;
    std::uint32_t base = 0;
    std::uint32_t size = 0;
    std::vector<std::uint8_t> marks;
    std::deque<Candidate> queue;
    std::unordered_map<std::uint32_t, std::size_t> entries; // endereço -> índice em functions
    std::unordered_set<std::uint64_t> tried;
    std::vector<Function> functions;
    std::vector<JumpTable> tables;
    std::uint32_t rejected = 0;
    std::uint32_t indirect = 0;
    std::unordered_map<std::uint32_t, std::unordered_set<std::uint32_t>> tail_refs; // alvo de B -> funções que saltam

    bool IsPrologue(std::uint32_t a, bool thumb) const {
        if (!InCode(a, 4)) return false;
        if (thumb) return (Half(a - base) & 0xFF00) == 0xB500;
        const std::uint32_t w = Word(prog.code.bytes, a - base);
        // PUSH {.., LR}, ou o veneer do ligador (LDR PC, [PC, #-4] seguido do endereço)
        return (w & 0xFFFF4000) == 0xE92D4000 || w == 0xE51FF004;
    }

    /// Um alvo de B incondicional saltado por duas ou mais funções é uma função (thunks, código comum de saída)
    void SharedTails() {
        for (int round = 0; round < 8; ++round) {
            std::vector<std::uint32_t> found;
            for (const auto& [t, from] : tail_refs) {
                if (from.size() >= 2 && !entries.count(t)) found.push_back(t);
            }
            if (found.empty()) return;
            std::sort(found.begin(), found.end());
            for (const std::uint32_t t : found) {
                const std::uint8_t m = marks[(t - base) / 2];
                if (m == ArmInsn || m == ThumbInsn) queue.push_back({t, m == ThumbInsn, Origin::Tail});
            }
            Drain();
        }
    }

    static std::uint32_t Word(std::span<const std::uint8_t> b, std::size_t i) {
        return b[i] | (b[i + 1] << 8) | (b[i + 2] << 16) | (static_cast<std::uint32_t>(b[i + 3]) << 24);
    }
    std::uint16_t Half(std::uint32_t off) const {
        return static_cast<std::uint16_t>(prog.code.bytes[off] | (prog.code.bytes[off + 1] << 8));
    }
    bool InCode(std::int64_t a, std::uint32_t len = 2) const {
        return a >= base && a + len <= static_cast<std::int64_t>(base) + size;
    }

    void Seed(std::uint32_t addr, bool thumb, Origin origin) {
        if (!thumb && (addr & 3)) return;
        if (!InCode(addr, thumb ? 2 : 4)) return;
        queue.push_back({addr, thumb, origin});
    }

    void Drain() {
        while (!queue.empty()) {
            const Candidate c = queue.front();
            queue.pop_front();
            if (entries.count(c.addr)) continue;
            const std::uint64_t key = (static_cast<std::uint64_t>(c.addr) << 1) | c.thumb;
            const bool sure = c.origin == Origin::Entry || c.origin == Origin::Extra || c.origin == Origin::Call ||
                              c.origin == Origin::Tail;
            // Um candidato incerto que cai no meio de código já conhecido não é começo de função
            const std::uint8_t m = marks[(c.addr - base) / 2];
            if (!sure && m != Unknown) {
                ++rejected;
                continue;
            }
            if (!sure && !tried.insert(key).second) continue;
            Explore(c, sure);
        }
    }

    /// Percorre uma função. Candidatos incertos são testados num rascunho e só entram se forem código limpo.
    void Explore(const Candidate& c, bool sure) {
        std::unordered_map<std::uint32_t, std::uint8_t> draft; // índice de meia-palavra -> marca
        std::vector<std::uint32_t> insns;
        std::unordered_set<std::uint32_t> leaders{c.addr};
        std::unordered_set<std::uint32_t> enders; // instruções que fecham bloco
        std::vector<std::uint32_t> calls_arm, calls_thumb, pointers;
        std::vector<JumpTable> found_tables;
        std::uint32_t local_indirect = 0;
        std::vector<std::uint32_t> tails;
        bool closed = false;
        bool returned = false; // algum caminho termina num retorno ou salto (e não caindo em outro código)
        std::uint32_t hist_pc[8] = {};
        std::uint32_t hist_ins[8] = {};
        int hist_n = 0;
        // Procura para trás, no mesmo caminho, a última instrução que casa com (máscara, valor)
        const auto look_back = [&](std::uint32_t mask, std::uint32_t value, std::uint32_t& at) -> std::int64_t {
            for (int k = 1; k <= std::min(hist_n, 8); ++k) {
                const int i = (hist_n - k) & 7;
                if ((hist_ins[i] & mask) == value) {
                    at = hist_pc[i];
                    return hist_ins[i];
                }
            }
            return -1;
        };
        // Cada caminho leva as últimas instruções de quem saltou para ele (para achar o CMP de uma tabela)
        struct Path {
            std::uint32_t pc;
            std::array<std::uint32_t, 8> hpc;
            std::array<std::uint32_t, 8> hins;
            int hn;
        };
        std::deque<Path> work{Path{c.addr, {}, {}, 0}};
        const auto push_path = [&](std::uint32_t target) {
            Path p{target, {}, {}, hist_n};
            std::copy(std::begin(hist_pc), std::end(hist_pc), p.hpc.begin());
            std::copy(std::begin(hist_ins), std::end(hist_ins), p.hins.begin());
            work.push_back(p);
        };
        std::unordered_set<std::uint32_t> seen;
        const std::uint8_t want = c.thumb ? ThumbInsn : ArmInsn;
        bool bad = false;

        const auto mark_at = [&](std::uint32_t idx) -> std::uint8_t {
            auto it = draft.find(idx);
            return it != draft.end() ? it->second : marks[idx];
        };

        while (!work.empty() && !bad) {
            const Path path = work.front();
            work.pop_front();
            std::uint32_t pc = path.pc;
            std::copy(path.hpc.begin(), path.hpc.end(), hist_pc);
            std::copy(path.hins.begin(), path.hins.end(), hist_ins);
            std::uint32_t prev = 0;
            hist_n = path.hn;
            while (true) {
                const std::uint32_t len = c.thumb ? 2 : 4;
                if (!InCode(pc, len)) {
                    bad = true;
                    break;
                }
                const std::uint32_t idx = (pc - base) / 2;
                const std::uint8_t m = mark_at(idx);
                if (!seen.insert(pc).second) break; // já visitado por esta função
                // Código já de outra função: um candidato incerto para aí; uma chamada certa percorre de novo,
                // porque o código pode ser compartilhado (chamada de cauda que caiu dentro de outra função)
                if (m == want && !sure) break;
                if (m != Unknown && m != want) { // literal, metade de instrução ou modo trocado
                    bad = true;
                    break;
                }
                Flow f;
                if (c.thumb) {
                    const std::uint32_t off = pc - base;
                    const std::uint16_t next = off + 4 <= size ? Half(off + 2) : 0;
                    f = DecodeThumb(pc, Half(off), next);
                } else {
                    f = DecodeArm(pc, Word(prog.code.bytes, pc - base), prev);
                }
                if (!f.valid) {
                    bad = true;
                    break;
                }
                draft[idx] = want;
                if (f.size == 4 && c.thumb) {
                    if (mark_at(idx + 1) != Unknown && mark_at(idx + 1) != Cont) {
                        bad = true;
                        break;
                    }
                    draft[idx + 1] = Cont;
                } else if (!c.thumb) {
                    if (mark_at(idx + 1) != Unknown && mark_at(idx + 1) != Cont) {
                        bad = true;
                        break;
                    }
                    draft[idx + 1] = Cont;
                }
                insns.push_back(pc);
                {
                    const std::uint32_t raw = c.thumb ? Half(pc - base) : Word(prog.code.bytes, pc - base);
                    hist_pc[hist_n & 7] = pc;
                    hist_ins[hist_n & 7] = raw;
                    ++hist_n;
                }

                if (f.literal >= 0 && InCode(f.literal, f.literal_size)) {
                    const std::uint32_t lit = static_cast<std::uint32_t>(f.literal);
                    for (std::uint32_t k = 0; k < f.literal_size; k += 2) {
                        const std::uint32_t li = (lit - base + k) / 2;
                        const std::uint8_t lm = mark_at(li);
                        if (lm != Unknown && lm != Data) {
                            bad = true;
                            break;
                        }
                        draft[li] = Data;
                    }
                    if (bad) break;
                    if (f.literal_size == 4 && (lit & 3) == 0) {
                        const std::uint32_t v = Word(prog.code.bytes, lit - base);
                        if (InCode(v & ~1u)) pointers.push_back(v);
                    }
                }
                if (f.link) { // o retorno da chamada começa um bloco
                    enders.insert(pc);
                    leaders.insert(pc + f.size);
                }
                if (f.call >= 0) {
                    if (!InCode(f.call)) {
                        bad = true;
                        break;
                    }
                    (f.call_thumb ? calls_thumb : calls_arm).push_back(static_cast<std::uint32_t>(f.call));
                }

                // Tabelas de salto do ARM: LDRcc PC, [PC, Rm, LSL #2] e ADDcc PC, PC, Rm, LSL #2
                if (!c.thumb) {
                    const std::uint32_t ins = Word(prog.code.bytes, pc - base);
                    // LDRcc PC, [Rn, Rm, LSL #2] (Rn = PC, ou Rn vindo de ADD Rn, PC, #imm) e ADDcc PC, PC, Rm, LSL #2
                    const bool ldr_table = (ins & 0x0FF0FFF0) == 0x0790F100;
                    const bool add_table = (ins & 0x0FFFFFF0) == 0x008FF100;
                    std::int64_t table_at = -1;
                    std::uint32_t found_at = 0;
                    if (add_table) table_at = pc + 8;
                    if (ldr_table) {
                        const std::uint32_t rn = (ins >> 16) & 0xF;
                        if (rn == 15) {
                            table_at = pc + 8;
                        } else {
                            const std::int64_t adr = look_back(0x0FFFF000, 0x028F0000 | (rn << 12), found_at);
                            if (adr >= 0) table_at = static_cast<std::int64_t>(found_at) + 8 + ArmImm(static_cast<std::uint32_t>(adr));
                        }
                    }
                    if (table_at >= 0) {
                        JumpTable t{pc, static_cast<std::uint32_t>(table_at), 0};
                        const std::uint32_t rm = ins & 0xF;
                        const std::int64_t cmp = look_back(0x0FFFF000, 0x03500000 | (rm << 16), found_at);
                        if (cmp >= 0) t.count = ArmImm(static_cast<std::uint32_t>(cmp)) + 1;
                        if (t.count == 0 || t.count > 4096) t.count = 0;
                        for (std::uint32_t i = 0; i < (t.count ? t.count : 512); ++i) {
                            const std::uint32_t slot = t.table + i * 4;
                            if (!InCode(slot, 4)) break;
                            if (add_table) {
                                if (t.count == 0) {
                                    const std::uint32_t e = Word(prog.code.bytes, slot - base);
                                    if ((e & 0x0F000000) != 0x0A000000) break; // só B
                                }
                                leaders.insert(slot);
                                push_path(slot);
                            } else {
                                const std::uint32_t v = Word(prog.code.bytes, slot - base);
                                if (!InCode(v & ~1u, 4) || (v & 3)) break;
                                for (std::uint32_t k = 0; k < 4; k += 2) {
                                    const std::uint32_t li = (slot - base + k) / 2;
                                    if (mark_at(li) == Unknown) draft[li] = Data;
                                }
                                leaders.insert(v);
                                push_path(v);
                            }
                            if (t.count == 0) ++t.count;
                        }
                        found_tables.push_back(t);
                        enders.insert(pc);
                        if (ldr_table && t.count == 0) ++local_indirect;
                        closed = true;
                        if ((ins >> 28) == 0xE) break;
                        pc += 4;
                        leaders.insert(pc);
                        prev = ins;
                        continue;
                    }
                    prev = ins;
                }

                // Tabela do Thumb (clang, ARMv6): ADD Rx, PC; LDRB/LDRH Rx, [Rx, #i]; LSLS Rx, Rx, #1; ADD PC, Rx
                if (c.thumb && f.ends && f.indirect) {
                    const std::uint16_t ins = Half(pc - base);
                    if ((ins & 0xFF87) == 0x4487) {
                        const std::uint32_t rx = (ins >> 3) & 0xF;
                        std::uint32_t at_add = 0, at_ld = 0, at_cmp = 0;
                        const std::int64_t addpc = look_back(0xFFFF, 0x4478 | rx, at_add);
                        std::int64_t ld = look_back(0xF83F, 0x7800 | (rx << 3) | rx, at_ld); // LDRB
                        std::uint32_t width = 1;
                        if (ld < 0) {
                            ld = look_back(0xF83F, 0x8800 | (rx << 3) | rx, at_ld); // LDRH
                            width = 2;
                        }
                        const std::int64_t cmp = look_back(0xFF00, 0x2800 | (rx << 8), at_cmp);
                        if (addpc >= 0 && ld >= 0 && cmp >= 0 && rx < 8) {
                            const std::uint32_t imm = ((static_cast<std::uint32_t>(ld) >> 6) & 0x1F) * width;
                            JumpTable t{pc, at_add + 4 + imm, (static_cast<std::uint32_t>(cmp) & 0xFF) + 1};
                            bool ok = InCode(t.table, t.count * width);
                            for (std::uint32_t i = 0; ok && i < t.count; ++i) {
                                const std::uint32_t slot = t.table + i * width;
                                const std::uint32_t v = width == 1 ? prog.code.bytes[slot - base] : Half(slot - base);
                                const std::uint32_t target = pc + 4 + v * 2;
                                if (!InCode(target)) {
                                    ok = false;
                                    break;
                                }
                                leaders.insert(target);
                                push_path(target);
                            }
                            if (ok) {
                                for (std::uint32_t k = t.table & ~1u; k < t.table + t.count * width; k += 2) {
                                    if (mark_at((k - base) / 2) == Unknown) draft[(k - base) / 2] = Data;
                                }
                                found_tables.push_back(t);
                                enders.insert(pc);
                                closed = true;
                                break;
                            }
                        }
                    }
                }

                if (f.ends) {
                    enders.insert(pc);
                    if (f.is_return || f.branch >= 0 || f.literal_to_pc) closed = true;
                    if (f.is_return) returned = true;
                    if (f.indirect && !f.literal_to_pc) ++local_indirect;
                    if (f.literal_to_pc && f.literal >= 0 && InCode(f.literal, 4)) {
                        const std::uint32_t v = Word(prog.code.bytes, static_cast<std::uint32_t>(f.literal) - base);
                        if (InCode(v & ~1u)) pointers.push_back(v);
                    }
                    if (f.branch >= 0) {
                        if (!InCode(f.branch)) {
                            bad = true;
                            break;
                        }
                        const std::uint32_t t = static_cast<std::uint32_t>(f.branch);
                        auto known = entries.find(t);
                        // B para o começo de outra função é chamada de cauda: não entra nesta
                        if (!f.conditional && t != c.addr) tail_refs[t].insert(c.addr);
                        if (known == entries.end() && !f.conditional && t != c.addr && IsPrologue(t, c.thumb)) {
                            tails.push_back(t);
                        } else if (known == entries.end() || t == c.addr) {
                            leaders.insert(t);
                            push_path(t);
                        }
                    }
                    if (!f.conditional) break;
                    pc += f.size;
                    leaders.insert(pc);
                    continue;
                }
                pc += f.size;
            }
        }

        // Uma chamada certa que leva a lixo fica com o que deu para decodificar; um candidato incerto sai inteiro
        const bool gap = c.origin == Origin::Gap;
        if (gap && !c.thumb && (Word(prog.code.bytes, c.addr - base) >> 28) != 0xE) bad = true; // literal, não instrução
        // Funções de uma ou duas instruções (BX LR, MOV R0, #0; BX LR) só entram se terminarem num retorno
        if (gap && (!closed || (insns.size() < 3 && !returned))) bad = true;
        if (insns.empty() || (!sure && (bad || (insns.size() < 2 && !returned)))) {
            if (!sure) ++rejected;
            return;
        }

        for (const auto& [idx, m] : draft) {
            if (marks[idx] == Unknown) marks[idx] = m;
        }
        indirect += local_indirect;
        for (auto& t : found_tables) tables.push_back(t);

        // Blocos: cortes nos líderes, depois de saltos e onde o endereço pula
        std::sort(insns.begin(), insns.end());
        insns.erase(std::unique(insns.begin(), insns.end()), insns.end());
        Function fn;
        fn.start = c.addr;
        fn.thumb = c.thumb;
        fn.origin = c.origin;
        Block cur{insns.front(), insns.front()};
        const auto insn_size = [&](std::uint32_t a) -> std::uint32_t {
            if (!c.thumb) return 4;
            return marks[(a - base) / 2 + 1] == Cont ? 4 : 2;
        };
        for (std::size_t i = 0; i < insns.size(); ++i) {
            const std::uint32_t a = insns[i];
            if (a != cur.start && (a != cur.end || leaders.count(a))) {
                fn.blocks.push_back(cur);
                cur = {a, a};
            }
            cur.end = a + insn_size(a);
            if (enders.count(a) && i + 1 < insns.size()) {
                fn.blocks.push_back(cur);
                cur = {insns[i + 1], insns[i + 1]};
            }
        }
        if (cur.end > cur.start) fn.blocks.push_back(cur);
        for (const Block& b : fn.blocks) fn.size += b.end - b.start;
        entries[c.addr] = functions.size();
        functions.push_back(std::move(fn));

        for (const std::uint32_t t : calls_arm) Seed(t, false, Origin::Call);
        for (const std::uint32_t t : calls_thumb) Seed(t, true, Origin::Call);
        for (const std::uint32_t v : pointers) Seed(v & ~1u, v & 1, Origin::Pointer);
        for (const std::uint32_t t : tails) queue.push_back({t, c.thumb, Origin::Tail});
    }

    Result Finish() {
        Result r;
        std::sort(functions.begin(), functions.end(),
                  [](const Function& a, const Function& b) { return a.start < b.start; });
        r.functions = std::move(functions);
        r.jump_tables = std::move(tables);
        r.code_bytes = size;
        for (const std::uint8_t m : marks) {
            if (m == ArmInsn || m == ThumbInsn || m == Cont) r.covered_bytes += 2;
            if (m == Data) r.data_bytes += 2;
        }
        r.covered_bytes = std::min(r.covered_bytes, size);
        r.rejected = rejected;
        r.indirect_jumps = indirect;
        return r;
    }
};

} // namespace

double Result::Coverage() const {
    return code_bytes ? static_cast<double>(covered_bytes + data_bytes) / code_bytes : 0.0;
}

Result Analyze(const Program& program) {
    return Analyzer(program).Run();
}

std::vector<BlockStart> PrecompileTargets(const Program& prog, const Result& r) {
    std::vector<BlockStart> out;
    const auto word = [&](std::uint32_t a) -> std::uint32_t {
        const std::uint32_t off = a - prog.code.addr;
        if (a < prog.code.addr || off + 4 > prog.code.bytes.size()) return 0;
        const auto* b = prog.code.bytes.data() + off;
        return b[0] | (b[1] << 8) | (b[2] << 16) | (static_cast<std::uint32_t>(b[3]) << 24);
    };
    for (const Function& f : r.functions) {
        for (const Block& b : f.blocks) {
            out.push_back({b.start, f.thumb});
            if (f.thumb) continue; // sem IT no ARMv6K: o Thumb só muda de condição em saltos
            std::uint32_t last = word(b.start) >> 28;
            for (std::uint32_t pc = b.start + 4; pc < b.end; pc += 4) {
                const std::uint32_t cond = word(pc) >> 28;
                if (cond != last) out.push_back({pc, false});
                last = cond;
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const BlockStart& a, const BlockStart& b) {
        return a.pc != b.pc ? a.pc < b.pc : a.thumb < b.thumb;
    });
    out.erase(std::unique(out.begin(), out.end(),
                          [](const BlockStart& a, const BlockStart& b) { return a.pc == b.pc && a.thumb == b.thumb; }),
              out.end());
    return out;
}

std::string Summary(const Result& r) {
    std::size_t thumb = 0;
    std::size_t blocks = 0;
    for (const Function& f : r.functions) {
        thumb += f.thumb;
        blocks += f.blocks.size();
    }
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "%zu funções (%zu Thumb), %zu blocos, %zu tabelas de salto, %.1f%% do código explicado, "
                  "%u saltos indiretos, %u candidatos descartados",
                  r.functions.size(), thumb, blocks, r.jump_tables.size(), r.Coverage() * 100.0,
                  r.indirect_jumps, r.rejected);
    return buf;
}

} // namespace CashewRecomp
