// Teste do tradutor do Cashew 3DS (etapa 4), roda no ARM64 (no PC, pelo qemu-aarch64).
// Carrega um ELF do ARM11 (ARMv6K) feito para Linux, sem libc (só as chamadas write e exit por SVC),
// analisa, traduz para ARM64 e executa o código traduzido. O SVC e o que não foi traduzido saem do
// código nativo; aqui o SVC é atendido e qualquer outra saída é erro (cobertura incompleta).
// A saída padrão é a do programa: compare com a do qemu-arm.
//
// uso: runner <prog.elf> [ciclos por entrada] [--stats]

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <elf.h>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <sys/mman.h>
#include "core/cashew_recomp/analyzer.h"
#include "core/cashew_recomp/native/native_abi.h"
#include "core/cashew_recomp/native/image_format.h"
#include "core/cashew_recomp/native/translator.h"

using namespace CashewRecomp;
using namespace CashewRecomp::Native;

static std::uint8_t* g_pages[1u << 20];

static std::uint8_t* Ptr(std::uint32_t a) {
    std::uint8_t* p = g_pages[a >> 12];
    if (!p) {
        std::fprintf(stderr, "acesso fora da memória em %08x\n", a);
        std::exit(3);
    }
    return p + (a & 0xFFF);
}
static std::uint32_t R8(Ctx*, std::uint32_t a) {
    return *Ptr(a);
}
static std::uint32_t R16(Ctx* c, std::uint32_t a) {
    return R8(c, a) | (R8(c, a + 1) << 8);
}
static std::uint32_t R32(Ctx* c, std::uint32_t a) {
    return R16(c, a) | (R16(c, a + 2) << 16);
}
static std::uint64_t R64(Ctx* c, std::uint32_t a) {
    return R32(c, a) | (static_cast<std::uint64_t>(R32(c, a + 4)) << 32);
}
static void W8(Ctx*, std::uint32_t a, std::uint32_t v) {
    *Ptr(a) = static_cast<std::uint8_t>(v);
}
static void W16(Ctx* c, std::uint32_t a, std::uint32_t v) {
    W8(c, a, v);
    W8(c, a + 1, v >> 8);
}
static void W32(Ctx* c, std::uint32_t a, std::uint32_t v) {
    W16(c, a, v);
    W16(c, a + 2, v >> 16);
}
static void W64(Ctx* c, std::uint32_t a, std::uint64_t v) {
    W32(c, a, static_cast<std::uint32_t>(v));
    W32(c, a + 4, static_cast<std::uint32_t>(v >> 32));
}

static std::vector<std::uint8_t> g_elf;
static long g_budget = 100000;
static bool g_stats = false, g_trace = false;
static Program g_prog;
static std::vector<std::vector<std::uint8_t>> g_keep;

static void LoadElf() {
    const auto* eh = reinterpret_cast<const Elf32_Ehdr*>(g_elf.data());
    const auto* ph = reinterpret_cast<const Elf32_Phdr*>(g_elf.data() + eh->e_phoff);
    g_prog.entry = eh->e_entry;
    g_keep.reserve(16);
    for (int i = 0; i < eh->e_phnum; i++) {
        if (ph[i].p_type != PT_LOAD) continue;
        const std::uint32_t start = ph[i].p_vaddr & ~0xFFFu, end = (ph[i].p_vaddr + ph[i].p_memsz + 0xFFF) & ~0xFFFu;
        auto* mem = static_cast<std::uint8_t*>(std::calloc(1, end - start));
        std::memcpy(mem + (ph[i].p_vaddr - start), g_elf.data() + ph[i].p_offset, ph[i].p_filesz);
        for (std::uint32_t a = start; a < end; a += 0x1000) g_pages[a >> 12] = mem + (a - start);
        g_keep.emplace_back(g_elf.data() + ph[i].p_offset, g_elf.data() + ph[i].p_offset + ph[i].p_filesz);
        if (ph[i].p_flags & PF_X)
            g_prog.code = {ph[i].p_vaddr, g_keep.back()};
        else
            g_prog.data.push_back({ph[i].p_vaddr, g_keep.back()});
    }
}

struct Built {
    Image img;
    void* exec = nullptr;
};

static bool Build(const std::vector<std::uint32_t>& extra, Built& b, bool print) {
    Program prog = g_prog;
    prog.extra_entries = extra;
    const Result r = Analyze(prog);
    Input in;
    in.code_addr = prog.code.addr;
    in.code = prog.code.bytes;
    for (const Function& fn : r.functions)
        for (const Block& bl : fn.blocks) in.blocks.push_back({bl.start, bl.end, fn.thumb});
    std::sort(in.blocks.begin(), in.blocks.end(), [](auto& x, auto& y) { return x.start < y.start; });
    std::string err;
    if (b.exec) munmap(b.exec, b.img.code.size());
    if (!Translate(in, b.img, &err)) {
        std::fprintf(stderr, "tradução falhou: %s\n", err.c_str());
        return false;
    }
    {
        // Ida e volta pelo formato do arquivo: a mesma conferência que o app faz antes de carregar a imagem
        FileHeader h{};
        std::memcpy(h.magic, kImageMagic, 4);
        h.version = kTranslatorVersion;
        h.code_addr = in.code_addr;
        h.code_size = static_cast<std::uint32_t>(in.code.size());
        h.image_size = static_cast<std::uint32_t>(b.img.code.size());
        h.table_offset = b.img.table_offset;
        h.entry_count = static_cast<std::uint32_t>(b.img.entries.size());
        h.learned_count = static_cast<std::uint32_t>(extra.size());
        std::vector<std::uint32_t> ent;
        for (const Entry& e : b.img.entries) {
            ent.push_back(e.key);
            ent.push_back(e.offset);
        }
        const std::uint64_t file_size = sizeof(h) + b.img.code.size() + ent.size() * 4 + extra.size() * 4;
        std::string why;
        if (!CheckHeaderSizes(h, file_size, &why) || !CheckImageContent(h, b.img.code, ent, &why)) {
            std::fprintf(stderr, "imagem recusada pela conferência do app: %s\n", why.c_str());
            return false;
        }
        // Um arquivo estragado tem de ser recusado
        FileHeader bad = h;
        bad.table_offset += 4;
        if (CheckHeaderSizes(bad, file_size, nullptr)) {
            std::fprintf(stderr, "conferência aceitou tabela fora do lugar\n");
            return false;
        }
        bad = h;
        bad.entry_count = 0x80000001u;
        if (CheckHeaderSizes(bad, file_size, nullptr)) {
            std::fprintf(stderr, "conferência aceitou contagem estourada\n");
            return false;
        }
        if (!ent.empty()) {
            std::vector<std::uint32_t> ent_bad = ent;
            ent_bad[1] = h.image_size;
            if (CheckImageContent(h, b.img.code, ent_bad, nullptr)) {
                std::fprintf(stderr, "conferência aceitou entrada fora da imagem\n");
                return false;
            }
        }
    }
    if (print) {
        std::fprintf(stderr, "blocos %u, instruções %llu, traduzidas %llu (%.1f%%), imagem %zu KB, entradas %zu\n",
                     b.img.stats.blocks, (unsigned long long)b.img.stats.guest_instructions,
                     (unsigned long long)b.img.stats.translated,
                     100.0 * b.img.stats.translated / std::max<std::uint64_t>(1, b.img.stats.guest_instructions),
                     b.img.code.size() / 1024, b.img.entries.size());
        for (const auto& [k, v] : b.img.stats.uncovered) std::fprintf(stderr, "  não coberta: %s x%u\n", k.c_str(), v);
    }
    b.exec = mmap(nullptr, b.img.code.size(), PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    std::memcpy(b.exec, b.img.code.data(), b.img.code.size());
    __builtin___clear_cache(static_cast<char*>(b.exec), static_cast<char*>(b.exec) + b.img.code.size());
    return true;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    g_budget = argc > 2 ? std::strtol(argv[2], nullptr, 0) : 100000;
    g_stats = argc > 3 && std::string(argv[3]) == "--stats";
    g_trace = std::getenv("CW_TRACE") != nullptr;
    std::ifstream f(argv[1], std::ios::binary);
    g_elf.assign(std::istreambuf_iterator<char>(f), {});
    LoadElf();
    constexpr std::uint32_t kStack = 0x0F000000, kStackSize = 0x100000;
    auto* stack = static_cast<std::uint8_t*>(std::calloc(1, kStackSize));
    for (std::uint32_t a = 0; a < kStackSize; a += 0x1000) g_pages[(kStack + a) >> 12] = stack + a;

    // Aprende os destinos que faltaram (como o Cashew 3DS faz entre sessões): retraduz e continua do mesmo ponto
    std::vector<std::uint32_t> extra;
    Built b;
    if (!Build(extra, b, g_stats)) return 4;
    if (std::getenv("CW_TRANSLATE_ONLY")) return 0;

    static Ctx ctx{};
    ctx.page_table = g_pages;
    ctx.read8 = R8;
    ctx.read16 = R16;
    ctx.read32 = R32;
    ctx.read64 = R64;
    ctx.write8 = W8;
    ctx.write16 = W16;
    ctx.write32 = W32;
    ctx.write64 = W64;
    ctx.regs[13] = kStack + kStackSize - 64;
    std::uint32_t key = g_prog.entry;
    unsigned long long entries = 0;
    std::string out;
    for (;;) {
        auto find = [&](std::uint32_t k) {
            const auto it = std::lower_bound(b.img.entries.begin(), b.img.entries.end(), k,
                                             [](const Entry& e, std::uint32_t kk) { return e.key < kk; });
            return (it == b.img.entries.end() || it->key != k) ? nullptr : &*it;
        };
        const Entry* e = find(key);
        if (!e) {
            const std::uint32_t pc = key & ~1u;
            if (std::find(extra.begin(), extra.end(), key) != extra.end() || extra.size() > 2000) {
                std::fprintf(stderr, "saída não coberta em %08x (%s, instrução %08x)\n", pc, (key & 1) ? "thumb" : "arm",
                             (key & 1) ? R16(nullptr, pc) : R32(nullptr, pc));
                return 5;
            }
            extra.push_back(key);
            if (g_trace) std::fprintf(stderr, "aprendeu %08x\n", key);
            if (!Build(extra, b, false)) return 4;
            continue;
        }
        ctx.ticks = g_budget;
        const std::uint32_t entered = key;
        reinterpret_cast<EnterFn>(b.exec)(&ctx, e->offset);
        entries++;
        key = ctx.exit_pc;
        if (g_trace) std::fprintf(stderr, "entrou %08x saiu %08x ciclos %lld\n", entered, key, (long long)ctx.ticks);
        const std::uint32_t pc = key & ~1u;
        const bool thumb = key & 1;
        const bool is_svc = thumb ? (R16(&ctx, pc) & 0xFF00) == 0xDF00 : (R32(&ctx, pc) & 0x0F000000) == 0x0F000000;
        if (!is_svc) continue;
        const std::uint32_t nr = ctx.regs[7];
        if (nr == 4) {
            for (std::uint32_t i = 0; i < ctx.regs[2]; i++) out.push_back(static_cast<char>(R8(&ctx, ctx.regs[1] + i)));
            ctx.regs[0] = ctx.regs[2];
        } else if (nr == 1 || nr == 248) {
            std::fwrite(out.data(), 1, out.size(), stdout);
            std::fflush(stdout);
            if (g_stats) std::fprintf(stderr, "entradas no código nativo: %llu; destinos aprendidos: %zu\n", entries, extra.size());
            return static_cast<int>(ctx.regs[0]);
        } else {
            std::fprintf(stderr, "svc desconhecido r7=%u\n", nr);
            return 6;
        }
        key = (pc + (thumb ? 2 : 4)) | (thumb ? 1u : 0u);
    }
}
