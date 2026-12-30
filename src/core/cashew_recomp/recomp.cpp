// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <algorithm>
#include <chrono>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/cashew_recomp/analyzer.h"
#include "core/cashew_recomp/native/runtime.h"
#include "core/cashew_recomp/recomp.h"

namespace CashewRecomp {
namespace {

/// Blocos esperando a tradução (etapa 2)
struct Pending {
    std::uint64_t program_id = 0;
    std::vector<Detail::Target> targets;
    std::size_t next = 0;
    std::size_t done = 0;
    double ms = 0;
    bool reported = false;
};
std::mutex pending_mutex;
Pending pending;
std::atomic<bool> pending_flag{false};



/// Mapa de blocos para a etapa de tradução. Formato (little-endian):
///   "CWRB" u32 versão=1, u64 title id, u32 endereço do código, u32 tamanho, u32 entrada,
///   u32 funções, u32 blocos; depois cada função: u32 início | (thumb << 0), u32 primeiro bloco, u32 nº de blocos;
///   depois cada bloco: u32 início, u32 fim.
bool WriteBlockMap(const std::string& path, const LoadedCode& code, const Result& r) {
    std::vector<std::uint32_t> out;
    std::size_t blocks = 0;
    for (const Function& f : r.functions) blocks += f.blocks.size();
    out.reserve(8 + r.functions.size() * 3 + blocks * 2);
    out.push_back(0x42525743); // "CWRB"
    out.push_back(1);
    out.push_back(static_cast<std::uint32_t>(code.program_id));
    out.push_back(static_cast<std::uint32_t>(code.program_id >> 32));
    out.push_back(code.code_addr);
    out.push_back(code.code_size);
    out.push_back(code.entry);
    out.push_back(static_cast<std::uint32_t>(r.functions.size()));
    out.push_back(static_cast<std::uint32_t>(blocks));
    std::uint32_t first = 0;
    for (const Function& f : r.functions) {
        out.push_back(f.start | (f.thumb ? 1u : 0u));
        out.push_back(first);
        out.push_back(static_cast<std::uint32_t>(f.blocks.size()));
        first += static_cast<std::uint32_t>(f.blocks.size());
    }
    for (const Function& f : r.functions) {
        for (const Block& b : f.blocks) {
            out.push_back(b.start);
            out.push_back(b.end);
        }
    }
    FileUtil::IOFile file(path, "wb");
    if (!file.IsOpen()) return false;
    return file.WriteArray(out.data(), out.size()) == out.size();
}

void Run(LoadedCode code) {
    const auto t0 = std::chrono::steady_clock::now();
    Program prog;
    prog.entry = code.entry;
    const std::span<const std::uint8_t> image(code.image);
    const auto piece = [&](std::uint32_t off, std::uint32_t size) {
        if (off >= image.size()) return std::span<const std::uint8_t>{};
        return image.subspan(off, std::min<std::size_t>(size, image.size() - off));
    };
    prog.code = {code.code_addr, piece(0, code.code_size)};
    prog.data.push_back({code.rodata_addr, piece(code.rodata_offset, code.rodata_size)});
    prog.data.push_back({code.data_addr, piece(code.data_offset, code.data_size)});

    const Result r = Analyze(prog);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

    std::size_t queued = 0;
    if (Settings::values.cashew_recomp_precompile.GetValue()) {
        std::vector<Detail::Target> targets;
        for (const BlockStart& t : PrecompileTargets(prog, r)) targets.push_back({t.pc, t.thumb});
        queued = targets.size();
        std::scoped_lock lock(pending_mutex);
        pending = Pending{};
        pending.program_id = code.program_id;
        pending.targets = std::move(targets);
        pending_flag.store(!pending.targets.empty(), std::memory_order_release);
    }

    const std::string dir = FileUtil::GetUserPath(FileUtil::UserPath::UserDir) + "cashew/recomp/";
    const std::string path = fmt::format("{}{:016X}.blocks", dir, code.program_id);
    const bool saved = FileUtil::CreateFullPath(dir) && WriteBlockMap(path, code, r);

    LOG_INFO(Core, "[cashew] recomp análise {:016X}: código {} KB em 0x{:08X}; {} em {:.0f} ms; mapa {}; {} blocos na fila da tradução",
             code.program_id, code.code_size / 1024, code.code_addr, Summary(r), ms,
             saved ? path : std::string("não gravado"), queued);
}

} // namespace

bool PrecompilePending() {
    return pending_flag.load(std::memory_order_acquire);
}

namespace Detail {

bool NextTargets(std::uint64_t program_id, std::vector<Target>& out, std::size_t max) {
    out.clear();
    std::scoped_lock lock(pending_mutex);
    if (pending.program_id != program_id || pending.next >= pending.targets.size()) return false;
    const std::size_t end = std::min(pending.targets.size(), pending.next + max);
    out.assign(pending.targets.begin() + pending.next, pending.targets.begin() + end);
    pending.next = end;
    return true;
}

void Report(std::size_t done, double ms, bool full) {
    std::scoped_lock lock(pending_mutex);
    pending.done += done;
    pending.ms += ms;
    const bool finished = full || pending.next >= pending.targets.size();
    if (!finished || pending.reported) return;
    pending.reported = true;
    pending_flag.store(false, std::memory_order_release);
    LOG_INFO(Core, "[cashew] recomp tradução {:016X}: {} de {} blocos traduzidos para ARM64 antes do jogo chegar neles, "
                   "{:.0f} ms de CPU no total{}",
             pending.program_id, pending.done, pending.targets.size(), pending.ms,
             full ? "; parou na metade do cache de código, o resto fica para o JIT" : "");
}

} // namespace Detail

void OnGameLoaded(LoadedCode code) {
    {
        // Um jogo novo: o que sobrou do anterior não vale mais
        std::scoped_lock lock(pending_mutex);
        pending = Pending{};
        pending_flag.store(false, std::memory_order_release);
    }
    // Etapa 4: a imagem ARM64 salva (ou a compilação em segundo plano)
    Native::Runtime::Instance().OnGameLoaded(code);
    // Com o nativo ligado, as etapas 1 e 2 são trabalho repetido: a imagem ARM64 já tem a própria análise, e os
    // blocos que o dynarmic pré-traduziria (centenas de milhares) quase não são usados. Elas só rodam com ele
    // desligado, e assim o começo do jogo fica com a CPU e a memória livres.
    if (Settings::values.cashew_recomp_native.GetValue()) return;
    if (!Settings::values.cashew_recomp_analyze.GetValue() && !Settings::values.cashew_recomp_precompile.GetValue())
        return;
    if (code.code_size == 0 || code.image.empty()) return;
    // A thread leva a própria cópia do código: sair do jogo não espera nem trava por ela
    std::thread([c = std::move(code)]() mutable { Run(std::move(c)); }).detach();
}

} // namespace CashewRecomp
