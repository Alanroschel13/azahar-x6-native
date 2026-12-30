// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include "core/xy_bridge.h"
#include "core/cashew_one_screen.h"
#include "core/core.h"
#include "core/hle/kernel/process.h"
#include "core/memory.h"

namespace Core::XYBridge {
void Update() {
    if (!CashewOneScreen::NeedsSamples() || !Settings::values.cashew_one_screen.GetValue())
        return;
    static unsigned divider{};
    if (++divider % 6)
        return;
    auto& system = System::GetInstance();
    const auto process = system.Kernel().GetCurrentProcess();
    if (!process || !process->codeset || !Supported(process->codeset->program_id))
        return;
    const auto stamp = CashewOneScreen::Version();
    auto& memory = system.Memory();
    Party result{};
    for (const auto base : Bases) {
        Party candidate{};
        for (unsigned slot = 0; slot < candidate.size(); ++slot) {
            const auto start = base + Stride * slot - Prefix;
            Record record{};
            if (!memory.IsValidVirtualAddress(*process, start) ||
                !memory.IsValidVirtualAddress(*process, start + record.size() - 1))
                break;
            memory.ReadBlock(*process, start, record.data(), record.size());
            candidate[slot] = Decode(record);
            if (!candidate[slot].level)
                break;
        }
        if (!candidate[0].level)
            continue;
        if (result[0].level)
            return; // Ambiguous battle layout: do not guess which side belongs to the player.
        result = candidate;
    }
    if (result[0].level)
        CashewOneScreen::UpdateParty(result, stamp);
}
} // namespace Core::XYBridge
