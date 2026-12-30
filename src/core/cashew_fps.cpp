// Copyright Cashew 3DS Project
// Licensed under GPLv2 or any later version
// Refer to the license.txt file included.

#include "common/logging/log.h"
#include "common/settings.h"
#include "core/cashew_fps.h"
#include "core/core.h"
#include "core/hle/kernel/process.h"
#include "core/memory.h"

namespace Core::CashewFps {

namespace {
struct Patch {
    u64 program_id;
    VAddr address; ///< byte do limitador: 0 = 60 fps, 1 = 30 fps (o padrão do jogo)
};

// Códigos de 60 fps de Reshiban (github.com/Reshiban/60FPS-AR-CHEATS-3DS), só os de endereço único em todas as versões
constexpr Patch kPatches[] = {
    {0x0004000000055D00, 0x08C61A85}, // Pokémon X (1.0 e 1.5)
    {0x0004000000055E00, 0x08C61A85}, // Pokémon Y (1.0 e 1.5)
    {0x00040000001B5000, 0x33F67FE9}, // Pokémon Ultra Sun (1.0 e 1.2)
};

const Patch* current = nullptr;
u64 current_id = 0;
bool logged = false;
bool logged_invalid = false;
} // namespace

bool Active() {
    return Settings::values.cashew_60fps.GetValue() && current != nullptr;
}

void OnGameFrame() {
    if (!Settings::values.cashew_60fps.GetValue()) {
        current = nullptr;
        return;
    }
    auto& system = Core::System::GetInstance();
    const auto process = system.Kernel().GetCurrentProcess();
    if (!process || !process->codeset) return;
    const u64 id = process->codeset->program_id;
    if (id != current_id) {
        current_id = id;
        current = nullptr;
        logged = false;
        logged_invalid = false;
        for (const Patch& p : kPatches) {
            if (p.program_id == id) current = &p;
        }
    }
    if (!current) return;
    // Como num código de trapaça: o byte é escrito a cada quadro (o jogo o repõe ao trocar de cena)
    auto& memory = system.Memory();
    if (!memory.IsValidVirtualAddress(*process, current->address)) {
        if (!logged_invalid) {
            logged_invalid = true;
            LOG_WARNING(Core, "[cashew] 60 fps: o endereço 0x{:08X} ainda não existe na memória do jogo; tentando a cada quadro",
                        current->address);
        }
        return;
    }
    if (memory.Read8(current->address) != 0) memory.Write8(current->address, 0);
    if (!logged) {
        logged = true;
        LOG_INFO(Core, "[cashew] 60 fps: limitador do jogo {:016X} destravado em 0x{:08X}", id, current->address);
    }
}

} // namespace Core::CashewFps
