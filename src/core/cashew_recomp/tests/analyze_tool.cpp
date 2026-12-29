// Ferramenta de teste do analisador: lê segmentos crus e imprime as funções achadas.
// uso: analyze_tool <code.bin> <code_addr> <entry> [<data.bin> <data_addr>]...
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include "core/cashew_recomp/analyzer.h"

static std::vector<std::uint8_t> Load(const char* p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    auto code = Load(argv[1]);
    CashewRecomp::Program prog;
    prog.code = {static_cast<std::uint32_t>(std::strtoul(argv[2], nullptr, 0)), code};
    prog.entry = static_cast<std::uint32_t>(std::strtoul(argv[3], nullptr, 0));
    std::vector<std::vector<std::uint8_t>> keep;
    keep.reserve(argc);
    for (int i = 4; i + 1 < argc; i += 2) {
        keep.push_back(Load(argv[i]));
        prog.data.push_back({static_cast<std::uint32_t>(std::strtoul(argv[i + 1], nullptr, 0)), keep.back()});
    }
    const auto r = CashewRecomp::Analyze(prog);
    for (const auto& f : r.functions)
    {
        std::printf("F %08x %c %u %zu %d\n", f.start, f.thumb ? 'T' : 'A', f.size, f.blocks.size(), int(f.origin));
        for (const auto& b : f.blocks) std::printf("B %08x %08x %c\n", b.start, b.end, f.thumb ? 'T' : 'A');
    }
    for (const auto& t : r.jump_tables) std::printf("J %08x %08x %u\n", t.at, t.table, t.count);
    std::printf("S %s\n", CashewRecomp::Summary(r).c_str());
}
