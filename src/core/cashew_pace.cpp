// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <fmt/format.h>
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/cashew_fps.h"
#include "core/cashew_pace.h"
#include "core/cashew_recomp/native/runtime.h"

#ifdef __linux__
#include <dirent.h>
#include <sched.h>
#include <unistd.h>
#include <sys/syscall.h>
#endif

namespace Core::CashewPace {

namespace {

using Clock = std::chrono::steady_clock;
constexpr auto Period = std::chrono::seconds(10);

struct ThreadTicks {
    std::string name;
    unsigned long long ticks = 0;
    int core = -1;
};

std::mutex mutex;
// Leitura do /proc e afinidade: fora da thread da emulação, com a sua própria trava
std::mutex proc_mutex;
Clock::time_point period_start = Clock::now();
std::vector<double> works, intervals;
unsigned long long game_frames = 0, total_frames = 0;
std::map<int, ThreadTicks> last_threads;
Clock::time_point last_threads_time = Clock::now();
std::set<int> pinned;

double Percentile(std::vector<double>& v, double p) {
    if (v.empty()) {
        return 0.0;
    }
    const std::size_t i =
        std::min(v.size() - 1, static_cast<std::size_t>(p * static_cast<double>(v.size() - 1) + 0.5));
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(i), v.end());
    return v[i];
}

#ifdef __linux__
std::string ReadLine(const std::string& path) {
    std::ifstream f(path);
    std::string s;
    std::getline(f, s);
    return s;
}

/// Núcleos fortes: os de cpu_capacity >= 60 % da maior (no MT6897, os A715 do 4 ao 7)
std::vector<int> FastCores() {
    std::vector<std::pair<int, int>> caps;
    int best = 0;
    for (int cpu = 0; cpu < 16; cpu++) {
        const std::string s =
            ReadLine(fmt::format("/sys/devices/system/cpu/cpu{}/cpu_capacity", cpu));
        if (s.empty()) {
            continue;
        }
        const int cap = std::atoi(s.c_str());
        caps.emplace_back(cpu, cap);
        best = std::max(best, cap);
    }
    std::vector<int> fast;
    for (const auto& [cpu, cap] : caps) {
        if (best > 0 && cap * 10 >= best * 6) {
            fast.push_back(cpu);
        }
    }
    // Sem cpu_capacity (ou todos iguais): não muda nada
    if (fast.size() == caps.size()) {
        fast.clear();
    }
    return fast;
}

/// Núcleos que o sistema deixa esta thread usar (cpuset do Android). O HyperOS reserva o núcleo 7 (o de 3,35 GHz)
/// e não o libera para apps comuns: pedir "só o 7" fazia o kernel ignorar o pedido e jogar a emulação em qualquer
/// núcleo, inclusive nos pequenos.
std::vector<int> AllowedCpus(int tid) {
    std::vector<int> out;
    std::ifstream f(fmt::format("/proc/self/task/{}/status", tid));
    std::string line;
    while (std::getline(f, line)) {
        if (line.rfind("Cpus_allowed_list:", 0) != 0) continue;
        std::string list = line.substr(18);
        std::size_t pos = 0;
        while (pos < list.size()) {
            std::size_t end = list.find(',', pos);
            if (end == std::string::npos) end = list.size();
            const std::string part = list.substr(pos, end - pos);
            const std::size_t dash = part.find('-');
            const int lo = std::atoi(part.c_str());
            const int hi = dash == std::string::npos ? lo : std::atoi(part.c_str() + dash + 1);
            for (int c = lo; c <= hi && c < 64; c++) out.push_back(c);
            pos = end + 1;
        }
    }
    return out;
}

/// Núcleos fortes que o sistema permite (no X6 Pro: 4, 5 e 6, que mudam de clock juntos)
std::vector<int> UsableFastCores() {
    static const std::vector<int> usable = [] {
        const auto fast = FastCores();
        const auto allowed = AllowedCpus(static_cast<int>(getpid()));
        std::vector<int> out;
        for (int c : fast) {
            if (allowed.empty() || std::find(allowed.begin(), allowed.end(), c) != allowed.end()) {
                out.push_back(c);
            }
        }
        return out.empty() ? fast : out;
    }();
    return usable;
}

int emulation_tid = 0;

bool Pin(int tid, const std::vector<int>& cores) {
    if (cores.empty()) {
        return false;
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int c : cores) {
        CPU_SET(c, &set);
    }
    return sched_setaffinity(tid, sizeof(set), &set) == 0;
}

/// Lê /proc/self/task/*/stat: nome, tempo de CPU (utime + stime) e o último núcleo
std::map<int, ThreadTicks> ReadThreads() {
    std::map<int, ThreadTicks> out;
    DIR* dir = opendir("/proc/self/task");
    if (!dir) {
        return out;
    }
    while (dirent* e = readdir(dir)) {
        const int tid = std::atoi(e->d_name);
        if (tid <= 0) {
            continue;
        }
        const std::string stat = ReadLine(fmt::format("/proc/self/task/{}/stat", tid));
        const auto open = stat.find('(');
        const auto close = stat.rfind(')');
        if (open == std::string::npos || close == std::string::npos || close < open) {
            continue;
        }
        ThreadTicks t;
        t.name = stat.substr(open + 1, close - open - 1);
        // Depois do ")": campos 3 em diante. utime = 14, stime = 15, processor = 39
        std::vector<std::string> fields;
        std::size_t pos = close + 2;
        while (pos < stat.size()) {
            const auto next = stat.find(' ', pos);
            fields.push_back(stat.substr(pos, next == std::string::npos ? std::string::npos : next - pos));
            if (next == std::string::npos) {
                break;
            }
            pos = next + 1;
        }
        if (fields.size() < 37) {
            continue;
        }
        t.ticks = std::strtoull(fields[11].c_str(), nullptr, 10) +
                  std::strtoull(fields[12].c_str(), nullptr, 10);
        t.core = std::atoi(fields[36].c_str());
        out.emplace(tid, std::move(t));
    }
    closedir(dir);
    return out;
}

void LogThreadsAndPin(bool log) {
    const auto now = Clock::now();
    auto threads = ReadThreads();
    const double secs = std::chrono::duration<double>(now - last_threads_time).count();
    const double tick_ms = 1000.0 / static_cast<double>(sysconf(_SC_CLK_TCK));

    // Threads da emulação que nascem depois (Vulkan) também vão para os núcleos fortes
    if (Settings::values.cashew_fast_cores.GetValue()) {
        const std::vector<int> fast = UsableFastCores();
        // A thread da emulação volta para os núcleos fortes se algo (o sistema, um driver) a tirou de lá
        if (emulation_tid != 0) {
            const auto now_allowed = AllowedCpus(emulation_tid);
            if (!now_allowed.empty() && now_allowed != fast) Pin(emulation_tid, fast);
        }
        for (const auto& [tid, t] : threads) {
            if ((t.name == "VulkanWorker" || t.name == "VulkanPresent" || t.name == "GLPresent") &&
                !pinned.contains(tid) && Pin(tid, fast)) {
                pinned.insert(tid);
            }
        }
    }

    if (!log) {
        return;
    }
    if (!last_threads.empty() && secs > 0.5) {
        std::vector<std::pair<double, std::string>> busy;
        for (const auto& [tid, t] : threads) {
            const auto it = last_threads.find(tid);
            const unsigned long long before = it == last_threads.end() ? 0 : it->second.ticks;
            const double ms_per_s = static_cast<double>(t.ticks - std::min(t.ticks, before)) *
                                    tick_ms / secs;
            if (ms_per_s >= 20.0) {
                busy.emplace_back(ms_per_s, fmt::format("{} {:.0f} @{}{}", t.name, ms_per_s, t.core,
                                                        pinned.contains(tid) ? "*" : ""));
            }
        }
        std::sort(busy.begin(), busy.end(), [](auto& a, auto& b) { return a.first > b.first; });
        std::string list;
        for (std::size_t i = 0; i < busy.size() && i < 8; i++) {
            list += (i ? ", " : "") + busy[i].second;
        }
        LOG_INFO(Core, "[cashew] pace threads (ms de CPU por segundo, @núcleo, * = fixada nos fortes): {}",
                 list.empty() ? "nenhuma acima de 20 ms/s" : list);
    }
    last_threads = std::move(threads);
    last_threads_time = now;

    std::string clocks;
    for (int cpu = 0; cpu < 8; cpu++) {
        const std::string f =
            ReadLine(fmt::format("/sys/devices/system/cpu/cpu{}/cpufreq/scaling_cur_freq", cpu));
        clocks += fmt::format("{}{}", cpu ? " " : "",
                              f.empty() ? std::string("?") : fmt::format("{}", std::atoi(f.c_str()) / 1000));
    }
    const std::string temp = ReadLine("/sys/class/power_supply/battery/temp");
    LOG_INFO(Core, "[cashew] pace aparelho: clock dos núcleos 0-7 {} MHz; bateria {} °C", clocks,
             temp.empty() ? std::string("?") : fmt::format("{:.1f}", std::atoi(temp.c_str()) / 10.0));
}
#else
void LogThreadsAndPin(bool) {}
#endif

std::atomic<std::int64_t> slot_ns[static_cast<int>(Slot::Count)] = {};
std::atomic<int> emu_tid{0};

void Flush(Clock::time_point now) {
    const double secs = std::chrono::duration<double>(now - period_start).count();
    if (!works.empty() && secs > 0) {
        const double fps = static_cast<double>(works.size()) / secs;
        const double game_fps = static_cast<double>(game_frames) / secs;
        const std::size_t slow = static_cast<std::size_t>(
            std::count_if(intervals.begin(), intervals.end(), [](double v) { return v > 20.0; }));
        const double max_interval = *std::max_element(intervals.begin(), intervals.end());
        LOG_INFO(Core,
                 "[cashew] pace até o quadro {} ({:.1f} s): {:.1f} fps do sistema, {:.1f} fps do jogo; "
                 "intervalo p50/p90/máx {:.1f}/{:.1f}/{:.1f} ms; trabalho da emulação p50/p90 {:.1f}/{:.1f} ms; "
                 "{:.0f} % dos quadros acima de 20 ms; resolução {}x; shaders 32 bits {}",
                 total_frames, secs, fps, game_fps, Percentile(intervals, 0.5),
                 Percentile(intervals, 0.9), max_interval, Percentile(works, 0.5),
                 Percentile(works, 0.9),
                 100.0 * static_cast<double>(slow) / static_cast<double>(intervals.size()),
                 Settings::values.resolution_factor.GetValue(),
                 Settings::values.shaders_fast_precision.GetValue() ? "não" : "sim");
    }
    // Onde foi o tempo da thread da emulação (ms por segundo de jogo)
    if (secs > 0) {
        double ms[static_cast<int>(Slot::Count)];
        for (int i = 0; i < static_cast<int>(Slot::Count); i++) {
            ms[i] = static_cast<double>(slot_ns[i].exchange(0)) / 1e6 / secs;
        }
        double work_total = 0;
        for (double w : works) work_total += w;
        work_total /= secs;
        LOG_INFO(Core,
                 "[cashew] pace tempo (ms por segundo): trabalho {:.0f}; CPU do 3DS {:.0f} (código nativo {:.0f}, "
                 "chamadas ao sistema {:.0f}); GPU do 3DS {:.0f}; espera pela GPU do celular {:.0f}; 60 fps {}",
                 work_total, ms[static_cast<int>(Slot::Cpu)], ms[static_cast<int>(Slot::Native)],
                 ms[static_cast<int>(Slot::Svc)], ms[static_cast<int>(Slot::Gpu)],
                 ms[static_cast<int>(Slot::GpuWait)],
                 CashewFps::Active() ? "ativo" : (Settings::values.cashew_60fps.GetValue() ? "ligado, jogo sem código" : "desligado"));
    }
    // Código nativo (recompilador etapa 4): os contadores são da thread da emulação, lidos aqui mesmo
    const std::string native = CashewRecomp::Native::Runtime::Instance().PaceLine();
    if (!native.empty()) LOG_INFO(Core, "[cashew] pace nativo: {}", native);
    // O /proc é lido numa thread à parte: a emulação não espera por ele
    std::thread([] {
        std::scoped_lock proc_lock{proc_mutex};
        LogThreadsAndPin(true);
    }).detach();
    works.clear();
    intervals.clear();
    game_frames = 0;
    period_start = now;
}

} // namespace

void AddTime(Slot slot, std::int64_t ns) {
#ifdef __linux__
    static thread_local const int tid = static_cast<int>(syscall(SYS_gettid));
    if (tid != emu_tid.load(std::memory_order_relaxed)) return;
#endif
    slot_ns[static_cast<int>(slot)].fetch_add(ns, std::memory_order_relaxed);
}

void OnSystemFrame(double work_ms, double interval_ms) {
    if (!Settings::values.cashew_pace_log.GetValue()) {
        // Sem a medição, as threads Vulkan ainda vão para os núcleos fortes a cada 10 s
        if (!Settings::values.cashew_fast_cores.GetValue()) {
            return;
        }
        std::scoped_lock lock{mutex};
        const auto now = Clock::now();
        if (now - period_start >= Period) {
            period_start = now;
            std::thread([] {
                std::scoped_lock proc_lock{proc_mutex};
                LogThreadsAndPin(false);
            }).detach();
        }
        return;
    }
    std::scoped_lock lock{mutex};
    works.push_back(work_ms);
    // O primeiro intervalo de uma sessão vem do nada: fica de fora
    if (interval_ms > 0.0 && interval_ms < 10000.0) {
        intervals.push_back(interval_ms);
    }
    total_frames++;
    const auto now = Clock::now();
    if (now - period_start >= Period) {
        if (intervals.empty()) {
            intervals.push_back(interval_ms);
        }
        Flush(now);
    }
}

void OnGameFrame() {
    if (!Settings::values.cashew_pace_log.GetValue()) {
        return;
    }
    std::scoped_lock lock{mutex};
    game_frames++;
}

void PinCurrentThreadToFastCores() {
#ifdef __linux__
    emu_tid.store(static_cast<int>(syscall(SYS_gettid))); // a medição de tempo só conta esta thread
    if (!Settings::values.cashew_fast_cores.GetValue()) {
        LOG_INFO(Core, "[cashew] núcleos fortes: desligado nas configurações");
        return;
    }
    const auto fast = UsableFastCores();
    const int tid = static_cast<int>(syscall(SYS_gettid));
    std::string list;
    for (int c : fast) {
        list += fmt::format("{}{}", list.empty() ? "" : ",", c);
    }
    const bool ok = Pin(tid, fast);
    // Confere o que valeu de fato (o cpuset do sistema pode cortar o pedido)
    std::string got;
    for (int c : AllowedCpus(tid)) got += fmt::format("{}{}", got.empty() ? "" : ",", c);
    list += fmt::format("; valendo {}", got.empty() ? std::string("?") : got);
    emulation_tid = ok ? tid : 0;
    {
        std::scoped_lock lock{proc_mutex};
        if (ok) {
            pinned.insert(tid);
        }
    }
    LOG_INFO(Core, "[cashew] núcleos fortes: {} (thread da emulação {})",
             fast.empty() ? std::string("não achados, nada mudou") : list, ok ? "fixada" : "não fixada");
#endif
}

void Reset() {
    std::scoped_lock lock{mutex, proc_mutex};
    works.clear();
    intervals.clear();
    game_frames = 0;
    total_frames = 0;
    period_start = Clock::now();
    last_threads.clear();
    pinned.clear();
    emulation_tid = 0;
}

} // namespace Core::CashewPace
