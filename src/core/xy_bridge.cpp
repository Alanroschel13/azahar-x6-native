// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include "core/xy_bridge.h"
#include "core/cashew_one_screen.h"
#include "core/core.h"
#include "core/hle/kernel/process.h"
#include "core/memory.h"
#include <algorithm>
#include <optional>

namespace Core::XYBridge {
namespace {
void ReadNativeParty(Kernel::Process& process, Memory::MemorySystem& memory) {
    static unsigned divider{};
    if (++divider % 20)
        return;
    std::array<std::optional<PartyMon>, 6> best{};
    unsigned best_count = 0;
    for (const auto layout : PartyLayouts) {
        std::array<std::optional<PartyMon>, 6> found{};
        unsigned count = 0;
        for (unsigned slot = 0; slot < 6; ++slot) {
            const u32 at = PartyBase + layout.stride * slot;
            const u32 end = at + std::max<u32>(kBoxSize, layout.stats + kStatsSize) - 1;
            if (!memory.IsValidVirtualAddress(process, at) || !memory.IsValidVirtualAddress(process, end))
                break;
            std::array<std::uint8_t, kBoxSize> box{};
            std::array<std::uint8_t, kStatsSize> stats{};
            memory.ReadBlock(process, at, box.data(), box.size());
            memory.ReadBlock(process, at + layout.stats, stats.data(), stats.size());
            found[slot] = DecodePK6(box, stats);
            if (!found[slot])
                break;
            ++count;
        }
        if (count > best_count) {
            best = found;
            best_count = count;
        }
    }
    CashewOneScreen::UpdateNativeParty(best);
}
} // namespace

void Update() {
    if (!Settings::values.cashew_one_screen.GetValue())
        return;
    if (CashewOneScreen::WantsNativeParty()) {
        auto& sys = System::GetInstance();
        const auto proc = sys.Kernel().GetCurrentProcess();
        if (proc && proc->codeset && Supported(proc->codeset->program_id))
            ReadNativeParty(*proc, sys.Memory());
    }
    if (!CashewOneScreen::NeedsSamples())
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
