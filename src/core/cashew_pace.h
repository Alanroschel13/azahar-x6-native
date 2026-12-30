// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

// Cashew 3DS: a medição do X6 / Cashew Native para o 3DS.
// A cada 10 s o log ganha linhas "[cashew] pace": fps, intervalo e trabalho do quadro (p50/p90/máx),
// quanto cada thread gastou de CPU e em que núcleo rodou, clock dos núcleos e temperatura da bateria.
// Também coloca as threads da emulação nos núcleos fortes (cpu_capacity), como nos apps X6.

#pragma once

#include <chrono>
#include <cstdint>

namespace Core::CashewPace {

/// Onde a thread da emulação gasta o tempo (somado por janela de 10 s; as partes se aninham:
/// Cpu contém Native e Svc; Svc contém Gpu e GpuWait quando o serviço desenha)
enum class Slot { Cpu, Native, Svc, Gpu, GpuWait, Count };
void AddTime(Slot slot, std::int64_t ns);

/// Mede um trecho e soma no slot (só conta na thread da emulação)
struct ScopedTime {
    explicit ScopedTime(Slot s) : slot(s), start(std::chrono::steady_clock::now()) {}
    ~ScopedTime() {
        AddTime(slot, std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start)
                          .count());
    }
    ScopedTime(const ScopedTime&) = delete;
    ScopedTime& operator=(const ScopedTime&) = delete;
    Slot slot;
    std::chrono::steady_clock::time_point start;
};

/// Fim de um quadro do sistema: trabalho (início ao fim) e intervalo desde o quadro anterior, em ms
void OnSystemFrame(double work_ms, double interval_ms);

/// Um quadro do jogo terminou
void OnGameFrame();

/// Chamado pela thread que roda a emulação: põe ela nos núcleos fortes (se ligado)
void PinCurrentThreadToFastCores();

/// Começo de uma sessão de jogo: zera as contas
void Reset();

} // namespace Core::CashewPace
