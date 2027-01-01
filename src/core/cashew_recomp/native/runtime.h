// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Recompilador do Cashew 3DS, etapa 4: o executor. Guarda a imagem ARM64 do jogo (traduzida antes de
// jogar e gravada em <pasta do usuário>/cashew/recomp/<title id>.a64), diz ao dynarmic onde há código
// nativo e roda esse código. O que não estiver na imagem fica com o dynarmic.
//
// Aprendizado: um salto indireto para um destino que não está na imagem sai do código nativo e o destino
// é anotado (<title id>.learned). Quando junta destinos novos, a imagem é refeita em segundo plano e
// trocada sem parar o jogo; na próxima vez ela já abre completa.

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "core/cashew_recomp/native/native_abi.h"
#include "core/cashew_recomp/recomp.h"

namespace CashewRecomp::Native {

/// Uma imagem carregada em memória executável
struct LoadedImage {
    std::uint64_t program_id = 0;
    std::uint64_t code_hash = 0;
    std::uint32_t code_addr = 0, code_size = 0;
    void* exec = nullptr;
    std::size_t exec_size = 0;
    std::unordered_map<std::uint32_t, std::uint32_t> entries; ///< chave (PC | Thumb) -> deslocamento
    std::set<std::uint32_t> learned_in;                       ///< destinos aprendidos que entraram nesta imagem
    std::uint64_t translated = 0, total = 0;
    ~LoadedImage();
};

/// O que fica salvo sobre a compilação de um jogo (para a página do jogo)
struct SavedInfo {
    bool exists = false;
    std::uint64_t file_bytes = 0;
    std::uint64_t translated = 0, total = 0; ///< instruções
    std::uint32_t entries = 0, learned = 0;
    std::uint64_t created_unix = 0;
    std::uint32_t version = 0;
    bool current_version = false;
};

struct CompileResult {
    bool ok = false;
    std::string error;
    std::uint64_t program_id = 0;
    std::uint64_t translated = 0, total = 0;
    std::uint32_t entries = 0, learned = 0;
    std::uint64_t file_bytes = 0;
    double ms = 0;
    std::string uncovered; ///< tipos de instrução que ficaram com o dynarmic (os mais comuns)
};

using Progress = std::function<void(float fraction, const char* step)>;

class Runtime {
public:
    static Runtime& Instance();

    /// O jogo foi carregado (thread do boot). Carrega a imagem salva se ela for deste código; se não houver,
    /// ou se houver destinos aprendidos novos, compila em segundo plano.
    void OnGameLoaded(const LoadedCode& code);

    /// Módulos CRO (o código da batalha, do mapa...): traduzidos em segundo plano quando o jogo os carrega, com a
    /// imagem guardada pelo conteúdo do código (da segunda vez, entra na hora). Chamados pela thread da emulação.
    void OnModuleLoaded(const std::string& name, std::uint32_t begin, std::vector<std::uint8_t> code);
    void OnModuleUnloaded(std::uint32_t begin);

    /// Há código nativo para esta chave (PC | Thumb)? Chamado pelo dynarmic ao montar um bloco (thread da CPU).
    bool HasEntry(std::uint64_t program_id, std::uint32_t key);

    /// Roda o código nativo a partir de ctx.regs[15]/thumb. Chamado pela thread da CPU.
    /// Devolve false se a chave não estiver na imagem (não deve acontecer: o dynarmic só chama quando HasEntry disse sim).
    enum class RunResult { NotRun, Ran, RanAndDemoted };
    /// Atende um SVC no meio do nativo: recebe o número, deixa o estado no Ctx com o PC depois do SVC (exit_pc) e
    /// os ciclos atualizados, e diz se o nativo pode seguir (falso: o sistema vai trocar de thread)
    using SvcHandler = std::function<bool(std::uint32_t imm)>;
    /// Roda o código nativo. RanAndDemoted: rodou, mas esta entrada só entra e sai (ponte com CROs ou SVC);
    /// daqui em diante ela fica com o dynarmic e quem chamou invalida o bloco-gancho dela.
    RunResult Run(Ctx& ctx, std::uint64_t program_id, std::uint32_t key, const SvcHandler& svc = {});

    /// Linha da medição pace (a cada 10 s)
    std::string PaceLine();

    /// Muda quando uma imagem entra em uso: o dynarmic limpa o cache para montar os blocos com o gancho novo
    /// Sobe quando um módulo entra ou sai: o nativo para de encadear (o código em volta mudou)
    std::uint64_t ModulesEpoch() const {
        return modules_epoch;
    }
    /// Faixas de código que o dynarmic deve refazer (módulo que acabou de ganhar imagem nativa)
    std::vector<std::pair<std::uint32_t, std::uint32_t>> TakeInvalidations();

    std::uint32_t Generation() const {
        return generation.load(std::memory_order_relaxed);
    }

    /// Compila um jogo a partir da ROM (botão Compilar); bloqueia até terminar
    static CompileResult CompileRom(const std::string& rom_path, const Progress& progress);
    static SavedInfo ReadSaved(std::uint64_t program_id);
    static bool DeleteSaved(std::uint64_t program_id);
    static std::string ImagePath(std::uint64_t program_id);
    /// Pasta privada do app (Android: filesDir). A imagem executável só é lida e gravada ali, nunca na pasta
    /// compartilhada do usuário: outro app poderia trocar o arquivo e rodar código dentro do emulador.
    static void SetPrivateDir(const std::string& dir);
    static std::string PrivateDir();
    /// Já há uma compilação rodando (botão ou segundo plano)
    static bool Busy();

    /// Compila a partir do código já carregado e grava o arquivo
    static CompileResult CompileCode(const LoadedCode& code, const std::vector<std::uint32_t>& learned,
                                     const Progress& progress);

private:
    Runtime() = default;
    void Learn(std::uint32_t key);
    void MaybeSwap();
    void Poll(); ///< thread da emulação: troca de imagem e recompilação pedida
    void StartBackgroundCompile();
    void SaveLearned();

    struct Module {
        std::string name;
        std::uint32_t begin = 0, size = 0;
        std::uint64_t id = 0, serial = 0;
        std::shared_ptr<LoadedImage> img; ///< nula enquanto compila
    };
    std::vector<Module> modules;                 ///< só a thread da emulação mexe
    std::vector<Module> pending_modules;         ///< prontos para entrar (protegida por mutex)
    std::atomic<bool> has_pending_modules{false};
    std::uint64_t module_serial = 0;
    std::uint64_t modules_epoch = 0;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> pending_invalidations;
    /// Módulos que pausam o nativo inteiro enquanto estão carregados (begin -> nome); só a thread da emulação mexe.
    /// Com algum aqui, nada entra no nativo (imagem principal e CROs) e tudo roda no dynarmic.
    std::map<std::uint32_t, std::string> pausing;
    void SetPaused(bool paused, const std::string& name);
    void PruneModuleFiles();
    static void BackgroundThread();
    std::chrono::steady_clock::time_point last_compile_start{};
    /// A imagem (principal ou de um módulo) que tem esta entrada
    LoadedImage* ImageFor(std::uint32_t key, std::shared_ptr<LoadedImage>& hold);
    void SwapModules();
    enum class ExitKind { Tick, Miss, Svc, Uncovered };
    ExitKind RunOnce(Ctx& ctx, const std::shared_ptr<LoadedImage>& main_img, const std::shared_ptr<LoadedImage>& img,
                     std::uint32_t key);
    std::uint64_t chained_jumps = 0, chained_svcs = 0;
    std::string ModulesText() const;

    std::shared_ptr<LoadedImage> active;  ///< só a thread da CPU troca
    std::shared_ptr<LoadedImage> pending; ///< pronta para entrar (protegida por mutex)
    std::mutex mutex;
    std::atomic<bool> compiling{false};
    std::atomic<bool> has_pending{false};
    std::atomic<std::uint32_t> generation{0};
    std::unique_ptr<LoadedCode> code_copy; ///< para recompilar em segundo plano
    std::uint64_t game_id = 0;
    std::uint64_t game_hash = 0;
    std::set<std::uint32_t> learned;      ///< todos os destinos aprendidos deste jogo
    std::set<std::uint32_t> unenterable;  ///< aprendidos que não viram entrada (primeira instrução não coberta)
    std::size_t learned_since_compile = 0;
    bool compile_requested = false; ///< pedida enquanto outra rodava (protegida por mutex)
    std::uint64_t session = 0;      ///< sobe a cada jogo aberto (protegida por mutex)
    std::atomic<bool> restart_requested{false};

    // Medição
    std::uint64_t entries_count = 0, tickouts = 0, misses = 0, svcs = 0, uncovered_exits = 0;
    std::uint64_t native_ticks = 0;
    std::unordered_map<std::uint32_t, std::uint32_t> uncovered_pcs;
    std::uint64_t outside_misses = 0; ///< saltos indiretos para fora do .text (CROs, heap)

    /// Entradas que trabalham pouco a cada vez: cada troca dynarmic <-> nativo copia o estado inteiro, e uma
    /// entrada que só faz a ponte com um CRO custa mais do que ganha. Medidas e devolvidas ao dynarmic.
    struct EntryStat {
        std::uint32_t runs = 0;
        std::uint64_t ticks = 0;
    };
    std::unordered_map<std::uint32_t, EntryStat> entry_stats;
    std::unordered_set<std::uint32_t> demoted;
    std::uint64_t demoted_now = 0;
};

/// Hash do .text, para saber se a imagem salva é deste código
std::uint64_t CodeHash(const LoadedCode& code);

} // namespace CashewRecomp::Native
