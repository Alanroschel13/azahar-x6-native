// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include <algorithm>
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

/// O núcleo mais forte (maior cpu_capacity; empate: maior clock máximo). No MT6897, o A715 de 3,35 GHz.
/// A thread da emulação fica só nele: trocando de núcleo, ela caía num que o Android tinha deixado a 500 MHz.
int BestCore(const std::vector<int>& fast) {
    int best = -1;
    long best_cap = -1, best_freq = -1;
    for (int cpu : fast) {
        const long cap = std::atol(ReadLine(fmt::format("/sys/devices/system/cpu/cpu{}/cpu_capacity", cpu)).c_str());
        const long freq =
            std::atol(ReadLine(fmt::format("/sys/devices/system/cpu/cpu{}/cpufreq/cpuinfo_max_freq", cpu)).c_str());
        if (cap > best_cap || (cap == best_cap && freq >= best_freq)) {
            best = cpu;
            best_cap = cap;
            best_freq = freq;
        }
    }
    return best;
}

/// Os outros núcleos fortes (para as threads do Vulkan, longe da emulação)
std::vector<int> OtherFastCores(const std::vector<int>& fast) {
    const int best = BestCore(fast);
    std::vector<int> out;
    for (int c : fast) {
        if (c != best) out.push_back(c);
    }
    return out.empty() ? fast : out;
}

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
        static const std::vector<int> fast = OtherFastCores(FastCores());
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
    if (!Settings::values.cashew_fast_cores.GetValue()) {
        LOG_INFO(Core, "[cashew] núcleos fortes: desligado nas configurações");
        return;
    }
    const auto all_fast = FastCores();
    const int best = BestCore(all_fast);
    const std::vector<int> fast = best >= 0 ? std::vector<int>{best} : all_fast;
    const int tid = static_cast<int>(syscall(SYS_gettid));
    std::string list;
    for (int c : all_fast) {
        list += fmt::format("{}{}", list.empty() ? "" : ",", c);
    }
    if (best >= 0) list += fmt::format("; emulação só no {}", best);
    const bool ok = Pin(tid, fast);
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
}

} // namespace Core::CashewPace
