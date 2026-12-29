// Teste da etapa 2 no PC: o mesmo programa de ARM11 roda no dynarmic duas vezes.
// A: do jeito de hoje (cada bloco traduzido na hora em que o jogo chega nele).
// B: todos os blocos do mapa do analisador traduzidos antes, com Jit::PrecompileBlock.
// Os resultados precisam ser iguais, e em B quase nada pode ser traduzido durante a execução.
// uso: precompile_test <text.bin> <text_addr> <entry> <funções.txt> [<data.bin> <data_addr>]...
//   funções.txt: uma função por linha, "endereço_hex T|A" (as que o teste chama)
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/A32/config.h>
#include "core/cashew_recomp/analyzer.h"

namespace {

constexpr std::uint32_t MEM_SIZE = 16 * 1024 * 1024;
constexpr std::uint32_t RETURN_MAGIC = 0x00F80000; // endereço com SVC: a função voltou
constexpr std::uint32_t STACK_TOP = 0x00F00000;

std::vector<std::uint8_t> Load(const char* p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

struct Env final : Dynarmic::A32::UserCallbacks {
    std::vector<std::uint8_t> mem = std::vector<std::uint8_t>(MEM_SIZE);
    std::uint64_t ticks_left = 0;
    std::uint64_t code_reads = 0;
    bool returned = false;
    Dynarmic::A32::Jit* jit = nullptr;

    template <typename T>
    T Read(std::uint32_t a) {
        T v{};
        if (a + sizeof(T) <= MEM_SIZE) std::memcpy(&v, &mem[a], sizeof(T));
        return v;
    }
    template <typename T>
    void Write(std::uint32_t a, T v) {
        if (a + sizeof(T) <= MEM_SIZE) std::memcpy(&mem[a], &v, sizeof(T));
    }

    std::optional<std::uint32_t> MemoryReadCode(std::uint32_t a) override {
        ++code_reads;
        return Read<std::uint32_t>(a);
    }
    std::uint8_t MemoryRead8(std::uint32_t a) override { return Read<std::uint8_t>(a); }
    std::uint16_t MemoryRead16(std::uint32_t a) override { return Read<std::uint16_t>(a); }
    std::uint32_t MemoryRead32(std::uint32_t a) override { return Read<std::uint32_t>(a); }
    std::uint64_t MemoryRead64(std::uint32_t a) override { return Read<std::uint64_t>(a); }
    void MemoryWrite8(std::uint32_t a, std::uint8_t v) override { Write(a, v); }
    void MemoryWrite16(std::uint32_t a, std::uint16_t v) override { Write(a, v); }
    void MemoryWrite32(std::uint32_t a, std::uint32_t v) override { Write(a, v); }
    void MemoryWrite64(std::uint32_t a, std::uint64_t v) override { Write(a, v); }
    void InterpreterFallback(std::uint32_t pc, std::size_t) override {
        std::fprintf(stderr, "interpreter fallback em %08x\n", pc);
        std::exit(3);
    }
    void CallSVC(std::uint32_t) override {
        returned = true;
        jit->HaltExecution();
    }
    void ExceptionRaised(std::uint32_t pc, Dynarmic::A32::Exception e) override {
        std::fprintf(stderr, "exceção %d em %08x\n", int(e), pc);
        jit->HaltExecution();
    }
    void AddTicks(std::uint64_t t) override { ticks_left = t > ticks_left ? 0 : ticks_left - t; }
    std::uint64_t GetTicksRemaining() override { return ticks_left; }
};

struct Call {
    std::uint32_t fn;
    bool thumb;
    std::uint32_t a, b;
};

struct Outcome {
    std::vector<std::array<std::uint32_t, 3>> results; // r0, retornou, pc final
    std::uint64_t code_reads_during_run = 0;
    std::uint64_t precompiled = 0;
    double precompile_ms = 0, run_ms = 0;
};

Outcome RunAll(const std::vector<std::uint8_t>& image, const std::vector<Call>& calls,
               const CashewRecomp::Result* map, const CashewRecomp::Program* program) {
    Env env;
    env.mem = image;
    Dynarmic::A32::UserConfig conf;
    conf.callbacks = &env;
    conf.arch_version = Dynarmic::A32::ArchVersion::v6K;
    conf.define_unpredictable_behaviour = true;
    Dynarmic::A32::Jit jit{conf};
    env.jit = &jit;
    Outcome out;

    if (map) {
        const auto t0 = std::chrono::steady_clock::now();
        jit.SetCpsr(0x000001D0);
        jit.SetFpscr(0);
        const CashewRecomp::Program* prog = program;
        for (const auto& t : CashewRecomp::PrecompileTargets(*prog, *map)) {
            if (jit.PrecompileBlock(t.pc, t.thumb)) ++out.precompiled;
        }
        out.precompile_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }

    env.code_reads = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (const Call& c : calls) {
        jit.Regs().fill(0);
        jit.Regs()[0] = c.a;
        jit.Regs()[1] = c.b;
        jit.Regs()[13] = STACK_TOP;
        jit.Regs()[14] = RETURN_MAGIC;
        jit.Regs()[15] = c.fn;
        jit.SetCpsr(c.thumb ? 0x000001F0 : 0x000001D0);
        env.returned = false;
        env.ticks_left = 2'000'000;
        while (!env.returned && env.ticks_left > 0) {
            jit.Run();
        }
        out.results.push_back({jit.Regs()[0], env.returned ? 1u : 0u, jit.Regs()[15]});
    }
    out.run_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    out.code_reads_during_run = env.code_reads;
    return out;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 5) return 2;
    auto text = Load(argv[1]);
    const std::uint32_t text_addr = std::strtoul(argv[2], nullptr, 0);
    std::vector<std::uint8_t> image(MEM_SIZE);
    std::memcpy(&image[text_addr], text.data(), text.size());
    // SVC #0 no endereço de retorno, em ARM
    const std::uint32_t svc = 0xEF000000;
    std::memcpy(&image[RETURN_MAGIC], &svc, 4);

    CashewRecomp::Program prog;
    prog.code = {text_addr, text};
    prog.entry = std::strtoul(argv[3], nullptr, 0);
    std::vector<std::vector<std::uint8_t>> keep;
    keep.reserve(argc);
    for (int i = 5; i + 1 < argc; i += 2) {
        keep.push_back(Load(argv[i]));
        const std::uint32_t a = std::strtoul(argv[i + 1], nullptr, 0);
        std::memcpy(&image[a], keep.back().data(), keep.back().size());
        prog.data.push_back({a, keep.back()});
    }
    const auto map = CashewRecomp::Analyze(prog);

    std::vector<Call> calls;
    std::ifstream fl(argv[4]);
    std::string addr, mode;
    while (fl >> addr >> mode) {
        const std::uint32_t fn = std::strtoul(addr.c_str(), nullptr, 16);
        for (const std::uint32_t a : {0u, 1u, 2u, 3u, 5u, 7u, 9u, 13u, 31u, 64u}) {
            calls.push_back({fn | (mode == "T" ? 1u : 0u), mode == "T", a, 3u + a * 7u});
        }
    }
    for (Call& c : calls) c.fn &= ~1u;

    const Outcome a = RunAll(image, calls, nullptr, nullptr);
    const Outcome b = RunAll(image, calls, &map, &prog);
    std::size_t same = 0, done = 0;
    for (std::size_t i = 0; i < calls.size(); ++i) {
        same += a.results[i] == b.results[i];
        done += a.results[i][1];
    }
    std::printf("chamadas %zu (voltaram %zu): resultados iguais %zu\n", calls.size(), done, same);
    std::printf("A (JIT de hoje): instruções traduzidas durante a execução %llu, execução %.1f ms\n",
                (unsigned long long)a.code_reads_during_run, a.run_ms);
    std::printf("B (traduzido antes): %llu blocos em %.1f ms; traduzidas durante a execução %llu, execução %.1f ms\n",
                (unsigned long long)b.precompiled, b.precompile_ms, (unsigned long long)b.code_reads_during_run,
                b.run_ms);
    return same == calls.size() ? 0 : 1;
}
