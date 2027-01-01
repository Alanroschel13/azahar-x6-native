// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <new>
#include <span>
#include <string_view>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/hash.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/cashew_recomp/analyzer.h"
#include "core/cashew_recomp/native/image_format.h"
#include "core/cashew_recomp/native/runtime.h"
#include "core/cashew_recomp/native/translator.h"
#include "core/loader/loader.h"
#include "core/hle/service/am/am.h"
#include "core/loader/ncch.h"

#if defined(__aarch64__) && (defined(__linux__) || defined(__ANDROID__))
#include <sys/mman.h>
#include <sys/stat.h>
#include <dirent.h>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#define CASHEW_NATIVE_EXEC 1
#else
#define CASHEW_NATIVE_EXEC 0
#endif

namespace CashewRecomp::Native {

namespace {

std::mutex g_dir_mutex;
std::string g_private_dir;
std::mutex g_compile_mutex;      ///< uma compilação de cada vez (botão e segundo plano gravam o mesmo arquivo)
std::atomic<int> g_compiles{0};
std::atomic<std::uint32_t> g_tmp_counter{0};

/// Pasta das imagens: só a privada do app. Vazia se ainda não foi dada (nada é lido nem gravado).
std::string Dir() {
    std::scoped_lock lock(g_dir_mutex);
    return g_private_dir.empty() ? std::string() : g_private_dir + "/cashew_recomp/";
}
std::string LearnedPath(std::uint64_t id) {
    const std::string d = Dir();
    return d.empty() ? d : fmt::format("{}{:016X}.learned", d, id);
}

/// Arquivos crus (fora do FileUtil, que no Android passa pelo SAF da pasta do usuário)
struct RawFile {
    std::FILE* f = nullptr;
    RawFile(const std::string& path, const char* mode) : f(path.empty() ? nullptr : std::fopen(path.c_str(), mode)) {}
    ~RawFile() {
        if (f) std::fclose(f);
    }
    RawFile(const RawFile&) = delete;
    RawFile& operator=(const RawFile&) = delete;
    bool Read(void* p, std::size_t n) {
        return n == 0 || (f && std::fread(p, 1, n, f) == n);
    }
    bool Write(const void* p, std::size_t n) {
        return n == 0 || (f && std::fwrite(p, 1, n, f) == n);
    }
    std::uint64_t Size() {
        if (!f) return 0;
        struct stat st {};
        return fstat(fileno(f), &st) == 0 ? static_cast<std::uint64_t>(st.st_size) : 0;
    }
    bool Close() {
        if (!f) return false;
        const bool ok = std::fflush(f) == 0 && fsync(fileno(f)) == 0;
        const bool closed = std::fclose(f) == 0;
        f = nullptr;
        return ok && closed;
    }
};

bool MakeDir(const std::string& d) {
    if (d.empty()) return false;
    struct stat st {};
    if (stat(d.c_str(), &st) == 0) return S_ISDIR(st.st_mode);
    return mkdir(d.c_str(), 0700) == 0;
}

/// Grava num .tmp único e troca de uma vez (rename é atômico)
bool WriteAtomic(const std::string& path, const std::function<bool(RawFile&)>& body) {
    if (path.empty()) return false;
    const std::string tmp = fmt::format("{}.{}.{}.tmp", path, static_cast<long>(getpid()), g_tmp_counter.fetch_add(1));
    bool ok;
    {
        RawFile f(tmp, "wb");
        ok = f.f && body(f) && f.Close();
    }
    if (ok) ok = std::rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) std::remove(tmp.c_str());
    return ok;
}

std::vector<std::uint32_t> ReadLearned(std::uint64_t id) {
    std::vector<std::uint32_t> out;
    RawFile f(LearnedPath(id), "rb");
    if (!f.f) return out;
    const std::uint64_t n = f.Size() / 4;
    if (n == 0 || n > kMaxLearned) return out;
    out.resize(static_cast<std::size_t>(n));
    if (!f.Read(out.data(), out.size() * 4)) out.clear();
    return out;
}

/// Carrega o arquivo da imagem em memória executável. Confere versão, jogo e hash do código.
std::shared_ptr<LoadedImage> LoadFileImpl(std::uint64_t id, std::uint64_t hash, std::uint32_t code_addr,
                                          std::uint32_t code_size) {
#if CASHEW_NATIVE_EXEC
    RawFile f(Runtime::ImagePath(id), "rb");
    if (!f.f) return nullptr;
    FileHeader h{};
    if (!f.Read(&h, sizeof(h))) return nullptr;
    if (std::memcmp(h.magic, kImageMagic, 4) != 0 || h.version != kTranslatorVersion || h.program_id != id ||
        h.code_hash != hash || h.code_addr != code_addr || h.code_size != code_size) {
        LOG_INFO(Core, "[cashew] nativo: imagem salva de {:016X} não serve (versão {}, hash diferente: {}); vai ser refeita",
                 id, h.version, h.code_hash != hash);
        return nullptr;
    }
    // Tudo conferido em 64 bits antes de alocar: um arquivo estragado só é recusado
    std::string why;
    if (!CheckHeaderSizes(h, f.Size(), &why)) {
        LOG_WARNING(Core, "[cashew] nativo: imagem salva de {:016X} está estragada ({}); vai ser refeita", id, why);
        return nullptr;
    }
    std::vector<std::uint8_t> bytes(h.image_size);
    std::vector<std::uint32_t> entries(std::size_t{h.entry_count} * 2);
    std::vector<std::uint32_t> learned(h.learned_count);
    if (!f.Read(bytes.data(), bytes.size()) || !f.Read(entries.data(), entries.size() * 4) ||
        !f.Read(learned.data(), learned.size() * 4))
        return nullptr;
    if (!CheckImageContent(h, bytes, entries, &why)) {
        LOG_WARNING(Core, "[cashew] nativo: imagem salva de {:016X} está estragada ({}); vai ser refeita", id, why);
        return nullptr;
    }
    auto img = std::make_shared<LoadedImage>();
    img->program_id = id;
    img->code_hash = hash;
    img->code_addr = h.code_addr;
    img->code_size = h.code_size;
    img->translated = h.translated;
    img->total = h.total;
    img->exec_size = (bytes.size() + 0xFFFF) & ~std::size_t{0xFFFF};
    void* mem = mmap(nullptr, img->exec_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) return nullptr;
    std::memcpy(mem, bytes.data(), bytes.size());
    if (mprotect(mem, img->exec_size, PROT_READ | PROT_EXEC) != 0) {
        munmap(mem, img->exec_size);
        return nullptr;
    }
    __builtin___clear_cache(static_cast<char*>(mem), static_cast<char*>(mem) + bytes.size());
    img->exec = mem;
    img->entries.reserve(entries.size() / 2);
    for (std::size_t i = 0; i < entries.size(); i += 2) img->entries.emplace(entries[i], entries[i + 1]);
    img->learned_in.insert(learned.begin(), learned.end());
    return img;
#else
    (void)id;
    (void)hash;
    (void)code_addr;
    (void)code_size;
    return nullptr;
#endif
}

/// Carrega o arquivo da imagem em memória executável. Confere versão, jogo, hash e todos os tamanhos.
std::shared_ptr<LoadedImage> LoadFile(std::uint64_t id, std::uint64_t hash, std::uint32_t code_addr,
                                      std::uint32_t code_size) {
    try {
        return LoadFileImpl(id, hash, code_addr, code_size);
    } catch (const std::exception& e) {
        LOG_WARNING(Core, "[cashew] nativo: não deu para carregar a imagem: {}", e.what());
        return nullptr;
    }
}

std::string TopUncovered(const Stats& s) {
    std::vector<std::pair<std::uint32_t, std::string>> v;
    for (const auto& [k, n] : s.uncovered) v.emplace_back(n, k);
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first > b.first; });
    std::string out;
    for (std::size_t i = 0; i < v.size() && i < 6; i++) out += fmt::format("{}{} x{}", i ? ", " : "", v[i].second, v[i].first);
    return out.empty() ? "nenhuma" : out;
}

} // namespace

LoadedImage::~LoadedImage() {
#if CASHEW_NATIVE_EXEC
    if (exec) munmap(exec, exec_size);
#endif
}

std::uint64_t CodeHash(const LoadedCode& code) {
    const std::size_t n = std::min<std::size_t>(code.code_size, code.image.size());
    return Common::ComputeHash64(code.image.data(), n);
}

Runtime& Runtime::Instance() {
    static Runtime r;
    return r;
}

std::string Runtime::ImagePath(std::uint64_t program_id) {
    const std::string d = Dir();
    return d.empty() ? d : fmt::format("{}{:016X}.a64", d, program_id);
}

void Runtime::SetPrivateDir(const std::string& dir) {
    std::scoped_lock lock(g_dir_mutex);
    g_private_dir = dir;
    while (!g_private_dir.empty() && g_private_dir.back() == '/') g_private_dir.pop_back();
}

std::string Runtime::PrivateDir() {
    std::scoped_lock lock(g_dir_mutex);
    return g_private_dir;
}

bool Runtime::Busy() {
    return g_compiles.load() > 0;
}

namespace {
CompileResult CompileCodeImpl(const LoadedCode& code, const std::vector<std::uint32_t>& learned_keys,
                              const Progress& progress) {
    CompileResult r;
    r.program_id = code.program_id;
    const auto t0 = std::chrono::steady_clock::now();
    auto step = [&](float f, const char* what) {
        if (progress) progress(f, what);
    };
    step(0.02f, "analisando o código do jogo");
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
    for (std::uint32_t k : learned_keys) {
        const std::uint32_t pc = k & ~1u;
        if (pc >= code.code_addr && pc - code.code_addr < code.code_size) prog.extra_entries.push_back(k);
    }
    const Result a = Analyze(prog);
    step(0.30f, "traduzindo para ARM64");

    Input in;
    in.code_addr = code.code_addr;
    in.code = prog.code.bytes;
    for (const Function& fn : a.functions)
        for (const Block& b : fn.blocks) in.blocks.push_back({b.start, b.end, fn.thumb});
    std::sort(in.blocks.begin(), in.blocks.end(), [](auto& x, auto& y) { return x.start < y.start; });
    in.progress = [&](float f) { step(0.30f + 0.62f * f, "traduzindo para ARM64"); };
    Image img;
#ifdef CASHEW_NATIVE_TRANSLATOR
    if (!Translate(in, img, &r.error)) return r;
#else
    r.error = "o tradutor só existe na versão ARM64";
    return r;
#endif

    step(0.94f, "gravando");
    const std::string dir = Dir();
    if (!MakeDir(dir)) {
        r.error = "não deu para criar a pasta privada do recompilador";
        return r;
    }
    FileHeader h{};
    std::memcpy(h.magic, kImageMagic, 4);
    h.version = kTranslatorVersion;
    h.program_id = code.program_id;
    h.code_hash = CodeHash(code);
    h.code_addr = code.code_addr;
    h.code_size = code.code_size;
    h.image_size = static_cast<std::uint32_t>(img.code.size());
    h.table_offset = img.table_offset;
    h.entry_count = static_cast<std::uint32_t>(img.entries.size());
    h.learned_count = static_cast<std::uint32_t>(prog.extra_entries.size());
    h.translated = img.stats.translated;
    h.total = img.stats.guest_instructions;
    h.created_unix = static_cast<std::uint64_t>(std::time(nullptr));
    std::vector<std::uint32_t> entries;
    entries.reserve(img.entries.size() * 2);
    for (const Entry& e : img.entries) {
        entries.push_back(e.key);
        entries.push_back(e.offset);
    }
    const bool written = WriteAtomic(Runtime::ImagePath(code.program_id), [&](RawFile& f) {
        return f.Write(&h, sizeof(h)) && f.Write(img.code.data(), img.code.size()) &&
               f.Write(entries.data(), entries.size() * 4) &&
               f.Write(prog.extra_entries.data(), prog.extra_entries.size() * 4);
    });
    if (!written) {
        r.error = "não deu para gravar a imagem";
        return r;
    }
    r.ok = true;
    r.translated = img.stats.translated;
    r.total = img.stats.guest_instructions;
    r.entries = h.entry_count;
    r.learned = h.learned_count;
    r.file_bytes = sizeof(h) + img.code.size() + entries.size() * 4 + prog.extra_entries.size() * 4;
    r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    r.uncovered = TopUncovered(img.stats);
    step(1.0f, "pronto");
    LOG_INFO(Core,
             "[cashew] nativo: compilado {:016X}: {} de {} instruções em ARM64 ({:.1f} %), {} entradas, {} destinos "
             "aprendidos, imagem {} KB em {:.0f} ms; ficaram com o dynarmic: {}",
             code.program_id, r.translated, r.total, r.total ? 100.0 * r.translated / r.total : 0.0, r.entries, r.learned,
             img.code.size() / 1024, r.ms, r.uncovered);
    return r;
}
} // namespace

CompileResult Runtime::CompileCode(const LoadedCode& code, const std::vector<std::uint32_t>& learned_keys,
                                   const Progress& progress) {
    g_compiles.fetch_add(1);
    std::scoped_lock lock(g_compile_mutex);
    CompileResult r;
    try {
        r = CompileCodeImpl(code, learned_keys, progress);
    } catch (const std::exception& e) {
        r = CompileResult{};
        r.program_id = code.program_id;
        r.error = fmt::format("erro interno do tradutor: {}", e.what());
    } catch (...) {
        r = CompileResult{};
        r.program_id = code.program_id;
        r.error = "erro interno do tradutor";
    }
    g_compiles.fetch_sub(1);
    return r;
}

CompileResult Runtime::CompileRom(const std::string& rom_path, const Progress& progress) {
    CompileResult r;
    if (progress) progress(0.0f, "lendo o jogo");
    if (Dir().empty()) {
        r.error = "a pasta privada do recompilador não foi definida";
        return r;
    }
    LoadedCode code;
    try {
    auto loader = Loader::GetLoader(rom_path);
    auto* ncch = dynamic_cast<Loader::AppLoader_NCCH*>(loader.get());
    if (!ncch) {
        r.error = "este formato de jogo não pode ser compilado";
        return r;
    }
    if (ncch->ReadCashewCode(code) != Loader::ResultStatus::Success) {
        r.error = "não deu para ler o código do jogo (ele precisa estar descriptografado)";
        return r;
    }
    } catch (const std::exception& e) {
        r.error = fmt::format("não deu para ler o jogo: {}", e.what());
        return r;
    }
    return CompileCode(code, ReadLearned(code.program_id), progress);
}

SavedInfo Runtime::ReadSaved(std::uint64_t program_id) {
    SavedInfo s;
    RawFile f(ImagePath(program_id), "rb");
    if (!f.f) return s;
    FileHeader h{};
    if (!f.Read(&h, sizeof(h)) || std::memcmp(h.magic, kImageMagic, 4) != 0) return s;
    s.exists = true;
    s.file_bytes = f.Size();
    s.translated = h.translated;
    s.total = h.total;
    s.entries = h.entry_count;
    s.learned = h.learned_count;
    s.created_unix = h.created_unix;
    s.version = h.version;
    s.current_version = h.version == kTranslatorVersion;
    return s;
}

bool Runtime::DeleteSaved(std::uint64_t program_id) {
    const std::string img = ImagePath(program_id), learned = LearnedPath(program_id);
    const bool a = !img.empty() && std::remove(img.c_str()) == 0;
    if (!learned.empty()) std::remove(learned.c_str());
    return a;
}

// ---------------------------------------------------------------------------------------------
// Durante o jogo

void Runtime::OnGameLoaded(const LoadedCode& code) {
    std::scoped_lock lock(mutex);
    session++; // o que uma compilação de antes entregar daqui para frente é descartado
    compile_requested = false;
    restart_requested.store(false);
    active.reset();
    pending.reset();
    has_pending.store(false);
    learned.clear();
    unenterable.clear();
    learned_since_compile = 0;
    entries_count = tickouts = misses = svcs = uncovered_exits = native_ticks = 0;
    outside_misses = demoted_now = 0;
    uncovered_pcs.clear();
    entry_stats.clear();
    demoted.clear();
    modules.clear();
    pending_modules.clear();
    has_pending_modules.store(false);
    pausing.clear(); // jogo novo: nada pausa o nativo
    game_id = code.program_id;
    game_hash = CodeHash(code);
    code_copy = std::make_unique<LoadedCode>(code);
    if (!CASHEW_NATIVE_EXEC || !Settings::values.cashew_recomp_native.GetValue()) return;
    for (std::uint32_t k : ReadLearned(game_id)) learned.insert(k);
    active = LoadFile(game_id, game_hash, code.code_addr, code.code_size);
    generation.fetch_add(1);
    if (active) {
        std::size_t fresh = 0;
        for (std::uint32_t k : learned)
            if (!active->learned_in.count(k)) fresh++;
        LOG_INFO(Core, "[cashew] nativo: imagem de {:016X} carregada: {} entradas, {:.1f} % das instruções em ARM64, {} "
                       "destinos aprendidos ({} novos)",
                 game_id, active->entries.size(), active->total ? 100.0 * active->translated / active->total : 0.0,
                 learned.size(), fresh);
        learned_since_compile = fresh;
        if (fresh == 0) return;
    } else {
        LOG_INFO(Core, "[cashew] nativo: sem imagem de {:016X}; compilando em segundo plano (o jogo segue no dynarmic até lá)",
                 game_id);
    }
    StartBackgroundCompile();
}

void Runtime::StartBackgroundCompile() {
    // Chamado com `mutex` travado, só pela thread da emulação (é ela que mexe em `learned`)
    if (!code_copy || !Settings::values.cashew_recomp_native.GetValue()) return;
    if (compiling.exchange(true)) {
        compile_requested = true; // quando a que está rodando terminar, a thread da emulação dispara esta
        return;
    }
    compile_requested = false;
    auto copy = std::make_shared<LoadedCode>(*code_copy);
    std::vector<std::uint32_t> keys(learned.begin(), learned.end());
    const std::uint64_t id = game_id, hash = game_hash, my_session = session;
    learned_since_compile = 0;
    std::thread([this, copy, keys, id, hash, my_session]() {
        BackgroundThread();
        const CompileResult r = CompileCode(*copy, keys, nullptr);
        std::shared_ptr<LoadedImage> img = r.ok ? LoadFile(id, hash, copy->code_addr, copy->code_size) : nullptr;
        if (!r.ok) LOG_WARNING(Core, "[cashew] nativo: a compilação falhou: {}", r.error);
        std::scoped_lock lock(mutex);
        // Só entra na mesma sessão de jogo que pediu (não numa reabertura, nem com o ajuste desligado)
        if (img && session == my_session && game_id == id && game_hash == hash &&
            Settings::values.cashew_recomp_native.GetValue()) {
            pending = img;
            has_pending.store(true);
        }
        compiling.store(false);
        if (compile_requested && session == my_session) restart_requested.store(true);
    }).detach();
}

void Runtime::MaybeSwap() {
    std::scoped_lock lock(mutex);
    if (!pending || pending->program_id != game_id || !Settings::values.cashew_recomp_native.GetValue()) {
        pending.reset();
        has_pending.store(false);
        return;
    }
    // A imagem nova contém todas as entradas da anterior (mesmo código, mais destinos): o que o dynarmic já
    // ligou ao nativo continua valendo
    // Só as entradas que a imagem nova ganhou precisam do gancho no dynarmic: refazer o cache inteiro a cada
    // recompilação travava o jogo por um instante
    if (active) {
        for (const auto& [k, off] : pending->entries) {
            if (!active->entries.count(k)) pending_invalidations.emplace_back(k & ~1u, 4u);
        }
        active = std::move(pending);
    } else {
        active = std::move(pending);
        generation.fetch_add(1);
    }
    pending.reset();
    has_pending.store(false);
    modules_epoch++;
    for (std::uint32_t k : learned)
        if (!active->entries.count(k)) unenterable.insert(k);
    LOG_INFO(Core, "[cashew] nativo: imagem nova em uso: {} entradas, {:.1f} % das instruções em ARM64",
             active->entries.size(), active->total ? 100.0 * active->translated / active->total : 0.0);
}

void Runtime::Poll() {
    if (has_pending.load()) MaybeSwap();
    if (has_pending_modules.load()) SwapModules();
    if (restart_requested.load() && !compiling.load()) {
        std::scoped_lock lock(mutex);
        restart_requested.store(false);
        StartBackgroundCompile();
    }
}

bool Runtime::HasEntry(std::uint64_t program_id, std::uint32_t key) {
    Poll();
    const auto img = active;
    if (!img || img->program_id != program_id || demoted.count(key) || !pausing.empty()) return false;
    if (img->entries.count(key)) return true;
    std::shared_ptr<LoadedImage> hold;
    return ImageFor(key, hold) != nullptr;
}

LoadedImage* Runtime::ImageFor(std::uint32_t key, std::shared_ptr<LoadedImage>& hold) {
    if (!pausing.empty()) return nullptr; // nativo pausado: nem entrada, nem salto encadeado
    const std::uint32_t pc = key & ~1u;
    if (active && pc - active->code_addr < active->code_size) {
        if (!active->entries.count(key)) return nullptr;
        hold = active;
        return hold.get();
    }
    for (const Module& m : modules) {
        if (m.img && pc - m.begin < m.size) {
            if (!m.img->entries.count(key)) return nullptr;
            hold = m.img;
            return hold.get();
        }
    }
    return nullptr;
}

namespace {
/// Threads de compilação e leitura: nos núcleos pequenos e com prioridade baixa, para não disputar com a emulação
void BackgroundThreadImpl() {
#if CASHEW_NATIVE_EXEC
    std::vector<std::pair<int, long>> caps;
    long best = 0;
    for (int cpu = 0; cpu < 16; cpu++) {
        RawFile f(fmt::format("/sys/devices/system/cpu/cpu{}/cpu_capacity", cpu), "r");
        if (!f.f) continue;
        long cap = 0;
        if (std::fscanf(f.f, "%ld", &cap) != 1) continue;
        caps.emplace_back(cpu, cap);
        best = std::max(best, cap);
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    int n = 0;
    for (const auto& [cpu, cap] : caps) {
        if (best > 0 && cap * 10 < best * 6) {
            CPU_SET(cpu, &set);
            n++;
        }
    }
    if (n > 0) sched_setaffinity(0, sizeof(set), &set);
    setpriority(PRIO_PROCESS, 0, 10);
#endif
}

/// Identificador de um módulo: o hash do código com o bit 63 ligado (title ids nunca o têm)
std::uint64_t ModuleId(const std::vector<std::uint8_t>& code) {
    return Common::ComputeHash64(code.data(), code.size()) | (1ull << 63);
}
} // namespace

void Runtime::BackgroundThread() {
    BackgroundThreadImpl();
}

void Runtime::SetPaused(bool paused, const std::string& name) {
    // Vale de imediato: a geração nova limpa o cache do dynarmic inteiro (os blocos são refeitos com ou sem o gancho,
    // conforme HasEntry) e a época nova faz o nativo em andamento parar de encadear depois do SVC que carregou o módulo.
    generation.fetch_add(1);
    modules_epoch++;
    if (paused)
        LOG_INFO(Core, "[cashew] nativo: pausado ({} carregado), tudo no dynarmic", name);
    else
        LOG_INFO(Core, "[cashew] nativo: retomado");
}

void Runtime::OnModuleLoaded(const std::string& name, std::uint32_t begin, std::vector<std::uint8_t> code) {
    if (!CASHEW_NATIVE_EXEC || !Settings::values.cashew_recomp_native.GetValue()) return;
    // Módulos que pausam o nativo inteiro enquanto carregados. DllUSC02 (Lumiose): os direcionais saem girados 180°
    // e rodar só ele no dynarmic não resolveu (build 56), então a imagem principal e os outros CROs (DllField) também
    // ficam no dynarmic até ele descarregar.
    static constexpr std::array<std::string_view, 1> kPauseNative{"DllUSC02"};
    if (std::find(kPauseNative.begin(), kPauseNative.end(), name) != kPauseNative.end()) {
        const auto before = modules.size();
        std::erase_if(modules, [&](const Module& m) { return m.begin == begin; });
        if (modules.size() != before) modules_epoch++;
        const bool was = !pausing.empty();
        pausing[begin] = name;
        if (!was)
            SetPaused(true, name);
        return;
    }
    if (!active || code.empty()) return;
    OnModuleUnloaded(begin); // o mesmo endereço não pode ter dois módulos
    LoadedCode lc;
    lc.program_id = ModuleId(code);
    lc.entry = begin;
    lc.code_addr = begin;
    lc.code_size = static_cast<std::uint32_t>(code.size());
    lc.image = std::move(code);
    const std::uint64_t hash = CodeHash(lc);
    Module m;
    m.name = name;
    m.begin = begin;
    m.size = lc.code_size;
    m.id = lc.program_id;
    m.serial = ++module_serial;
    // Nada de disco na thread da emulação: a imagem salva (vários MB) é lida, ou o módulo é traduzido, em outra
    // thread, nos núcleos pequenos; o jogo segue no dynarmic por um instante e o nativo entra quando ficar pronto
    const std::uint64_t serial = m.serial, my_session = session;
    modules.push_back(std::move(m));
    modules_epoch++;
    auto copy = std::make_shared<LoadedCode>(std::move(lc));
    std::thread([this, copy, hash, serial, my_session, name]() {
        BackgroundThread();
        auto img = LoadFile(copy->program_id, hash, copy->code_addr, copy->code_size);
        if (img) {
            LOG_INFO(Core, "[cashew] nativo: módulo {} em 0x{:08X} ({} KB de código) carregado da imagem salva: {} entradas",
                     name, copy->code_addr, copy->code_size / 1024, img->entries.size());
        } else {
            LOG_INFO(Core, "[cashew] nativo: módulo {} em 0x{:08X} ({} KB de código): traduzindo em segundo plano", name,
                     copy->code_addr, copy->code_size / 1024);
            PruneModuleFiles();
            const CompileResult r = CompileCode(*copy, {}, nullptr);
            img = r.ok ? LoadFile(copy->program_id, hash, copy->code_addr, copy->code_size) : nullptr;
            if (!r.ok) LOG_WARNING(Core, "[cashew] nativo: a tradução do módulo {} falhou: {}", name, r.error);
        }
        std::scoped_lock lock(mutex);
        if (img && session == my_session) {
            Module done;
            done.name = name;
            done.begin = copy->code_addr;
            done.size = copy->code_size;
            done.id = copy->program_id;
            done.serial = serial;
            done.img = img;
            pending_modules.push_back(std::move(done));
            has_pending_modules.store(true);
        }
    }).detach();
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> Runtime::TakeInvalidations() {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
    out.swap(pending_invalidations);
    return out;
}

void Runtime::PruneModuleFiles() {
#if CASHEW_NATIVE_EXEC
    // Imagens de módulos (id com o bit 63: nome começando por 8-F) guardadas além das 32 mais novas saem
    const std::string dir = Dir();
    if (dir.empty()) return;
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    std::vector<std::pair<long long, std::string>> files;
    while (dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name.size() != 20 || name.substr(16) != ".a64" || name[0] < '8' || name[0] > 'F') continue;
        struct stat st {};
        if (stat((dir + name).c_str(), &st) == 0) files.emplace_back(static_cast<long long>(st.st_mtime), name);
    }
    closedir(d);
    if (files.size() <= 32) return;
    std::sort(files.begin(), files.end());
    for (std::size_t i = 0; i + 32 < files.size(); i++) std::remove((dir + files[i].second).c_str());
#endif
}

void Runtime::OnModuleUnloaded(std::uint32_t begin) {
    const auto before = modules.size();
    std::erase_if(modules, [&](const Module& m) { return m.begin == begin; });
    if (modules.size() != before) modules_epoch++; // a faixa é invalidada pelo próprio UnloadCRO
    if (pausing.erase(begin) && pausing.empty())
        SetPaused(false, {});
}

void Runtime::SwapModules() {
    std::vector<Module> ready;
    {
        std::scoped_lock lock(mutex);
        ready.swap(pending_modules);
        has_pending_modules.store(false);
    }
    for (Module& done : ready) {
        // Só entra se o módulo ainda está lá (não foi descarregado nem trocado por outro no mesmo endereço)
        for (Module& m : modules) {
            if (m.serial == done.serial && !m.img) {
                m.img = done.img;
                modules_epoch++;
                // Só os blocos do módulo são refeitos (com o gancho), não o cache inteiro
                pending_invalidations.emplace_back(m.begin, m.size);
                LOG_INFO(Core, "[cashew] nativo: módulo {} traduzido e em uso: {} entradas, {:.1f} % das instruções em ARM64",
                         m.name, m.img->entries.size(),
                         m.img->total ? 100.0 * m.img->translated / m.img->total : 0.0);
            }
        }
    }
}

void Runtime::Learn(std::uint32_t key) {
    const auto img = active;
    if (!img) return;
    const std::uint32_t pc = key & ~1u;
    if (pc < img->code_addr || pc - img->code_addr >= img->code_size) return; // fora do .text (CRO, heap)
    if (unenterable.count(key) || !learned.insert(key).second) return;
    learned_since_compile++;
    // Gravado em lotes (a cada 8 destinos), numa thread à parte
    if ((learned.size() & 7) == 0) SaveLearned();
    // Recompilar custa ~2 s de CPU e grava dezenas de MB: no máximo uma vez a cada 2 min, juntando os destinos
    const auto now = std::chrono::steady_clock::now();
    if (learned_since_compile >= 32 && !compiling.load() && now - last_compile_start >= std::chrono::minutes(2)) {
        last_compile_start = now;
        std::scoped_lock lock(mutex);
        StartBackgroundCompile();
    }
}

void Runtime::SaveLearned() {
    // Cópia feita aqui (thread da emulação); a gravação vai para outra thread
    auto keys = std::make_shared<std::vector<std::uint32_t>>(learned.begin(), learned.end());
    const std::string path = LearnedPath(game_id);
    if (path.empty()) return;
    std::thread([keys, path]() {
        static std::mutex save_mutex;
        std::scoped_lock lock(save_mutex);
        if (!MakeDir(Dir())) return;
        WriteAtomic(path, [&](RawFile& f) { return f.Write(keys->data(), keys->size() * 4); });
    }).detach();
}

Runtime::ExitKind Runtime::RunOnce(Ctx& ctx, const std::shared_ptr<LoadedImage>& main_img,
                                   const std::shared_ptr<LoadedImage>& img, std::uint32_t key) {
#if CASHEW_NATIVE_EXEC
    const auto it = img->entries.find(key);
    const std::int64_t start = ctx.ticks;
    reinterpret_cast<EnterFn>(img->exec)(&ctx, it->second);
    native_ticks += static_cast<std::uint64_t>(std::max<std::int64_t>(0, start - ctx.ticks));
    const std::uint32_t out = ctx.exit_pc;
    if (ctx.exit_reason == 1) {
        const std::uint32_t pc = out & ~1u;
        if (pc - main_img->code_addr >= main_img->code_size) {
            outside_misses++;
        } else {
            misses++;
            Learn(out);
        }
        return ExitKind::Miss;
    }
    if (img->entries.count(out)) {
        tickouts++;
        return ExitKind::Tick;
    }
    // SVC ou instrução não coberta
    const std::uint32_t pc = out & ~1u;
    std::uint8_t* page = ctx.page_table[pc >> 12];
    std::uint32_t insn = 0;
    if (page) std::memcpy(&insn, page + (pc & 0xFFF), (out & 1) ? 2 : 4);
    // Só o SVC incondicional (o condicional fica com o dynarmic, que avalia a condição)
    const bool svc = (out & 1) ? (insn & 0xFF00) == 0xDF00 : (insn & 0xFF000000) == 0xEF000000;
    if (svc) {
        svcs++;
        ctx.exit_reason = (out & 1) ? (insn & 0xFF) : (insn & 0xFFFFFF); // o número do SVC para quem atende
        return ExitKind::Svc;
    }
    uncovered_exits++;
    if (uncovered_pcs.size() < 4096 || uncovered_pcs.count(out)) uncovered_pcs[out]++;
    return ExitKind::Uncovered;
#else
    (void)ctx;
    (void)main_img;
    (void)img;
    (void)key;
    return ExitKind::Uncovered;
#endif
}

Runtime::RunResult Runtime::Run(Ctx& ctx, std::uint64_t program_id, std::uint32_t key, const SvcHandler& svc) {
#if CASHEW_NATIVE_EXEC
    Poll();
    const auto main_img = active;
    if (!main_img || main_img->program_id != program_id || demoted.count(key)) return RunResult::NotRun;
    std::shared_ptr<LoadedImage> img;
    if (!ImageFor(key, img)) return RunResult::NotRun;
    entries_count++;
    // O nativo segue sozinho: um salto para outro módulo continua no nativo, e um SVC é atendido aqui mesmo.
    // Só volta para o dynarmic quando os ciclos acabam, o sistema troca de thread ou falta tradução.
    std::uint64_t used = 0;
    std::int64_t seg_start = ctx.ticks;
    std::uint32_t current = key;
    for (int hops = 0; hops < 4096; hops++) {
        const ExitKind kind = RunOnce(ctx, main_img, img, current);
        used += static_cast<std::uint64_t>(std::max<std::int64_t>(0, seg_start - ctx.ticks));
        if (ctx.ticks <= 0 || kind == ExitKind::Tick || kind == ExitKind::Uncovered) break;
        if (kind == ExitKind::Svc) {
            if (!svc) break;
            const std::uint32_t imm = ctx.exit_reason;
            ctx.exit_reason = 0;
            if (!svc(imm)) break; // quem atende já deixou o estado e o PC depois do SVC
            chained_svcs++;
            seg_start = ctx.ticks;
            if (ctx.ticks <= 0) break;
        } else {
            chained_jumps++;
        }
        // Próximo trecho: outra entrada nativa (o principal ou um módulo)?
        std::shared_ptr<LoadedImage> next;
        if (!ImageFor(ctx.exit_pc, next)) break;
        img = std::move(next);
        current = ctx.exit_pc;
        seg_start = ctx.ticks;
    }
    // Medida da entrada: depois de kSample entradas, se a média de trabalho é menor que kMinAvgTicks ciclos,
    // a troca custa mais do que o nativo ganha e a entrada volta para o dynarmic (até o jogo fechar).
    constexpr std::uint32_t kSample = 256;
    constexpr std::uint64_t kMinAvgTicks = 1024;
    auto& st = entry_stats[key];
    if (st.runs != UINT32_MAX) {
        st.runs++;
        st.ticks += used;
        if (st.runs >= kSample) {
            if (st.ticks < kMinAvgTicks * st.runs) {
                demoted.insert(key);
                demoted_now++;
                entry_stats.erase(key);
                return RunResult::RanAndDemoted;
            }
            st.runs = UINT32_MAX; // fica no nativo
        }
    }
    return RunResult::Ran;
#else
    (void)ctx;
    (void)program_id;
    (void)key;
    (void)svc;
    return RunResult::NotRun;
#endif
}

std::string Runtime::ModulesText() const {
    std::string out;
    for (const Module& m : modules) out += fmt::format("{}{}{}", out.empty() ? "" : ", ", m.name, m.img ? "" : " (traduzindo)");
    return out.empty() ? std::string("nenhum") : out;
}

std::string Runtime::PaceLine() {
    const auto img = active;
    if (!img) {
        return compiling.load() ? std::string("compilando a imagem ARM64 em segundo plano") : std::string();
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> top(uncovered_pcs.begin(), uncovered_pcs.end());
    std::sort(top.begin(), top.end(), [](auto& a, auto& b) { return a.second > b.second; });
    std::string tops;
    for (std::size_t i = 0; i < top.size() && i < 5; i++) {
        tops += fmt::format("{}{:08x}{} x{}", i ? ", " : "", top[i].first & ~1u, (top[i].first & 1) ? "T" : "", top[i].second);
    }
    const std::string line = fmt::format(
        "imagem com {} entradas ({:.1f} % das instruções em ARM64); {} entradas no nativo, {} ciclos nativos; saídas: "
        "{} por ciclo, {} SVC, {} não cobertas, {} para fora do .text (CROs), {} destinos novos (aprendidos {}{}); "
        "entradas devolvidas ao dynarmic por trabalharem pouco: {} agora, {} no total; módulos CRO nativos: {}; sem voltar "
        "ao dynarmic: {} saltos entre módulos e {} SVC atendidos; mais saídas não cobertas: {}",
        img->entries.size(), img->total ? 100.0 * img->translated / img->total : 0.0, entries_count, native_ticks,
        tickouts, svcs, uncovered_exits, outside_misses, misses, learned.size(),
        compiling.load() ? ", recompilando" : "", demoted_now, demoted.size(), ModulesText(), chained_jumps, chained_svcs,
        tops.empty() ? "nenhuma" : tops);
    entries_count = tickouts = misses = svcs = uncovered_exits = native_ticks = 0;
    outside_misses = demoted_now = chained_jumps = chained_svcs = 0;
    uncovered_pcs.clear();
    if (!pausing.empty()) return line + fmt::format("; nativo pausado ({} carregado)", pausing.begin()->second);
    return line;
}

} // namespace CashewRecomp::Native
