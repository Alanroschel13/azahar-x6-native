// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include "core/xy_bridge.h"
#include "core/xy_icons.h"
#include "core/cashew_one_screen.h"
#include "core/core.h"
#include "core/hle/kernel/process.h"
#include "core/memory.h"
#include <algorithm>
#include <cstring>
#include <optional>
#include <vector>
#include "common/logging/log.h"
#include "xy/save6.h"

namespace Core::XYBridge {
namespace {
// Cópia do save que o jogo mantém na memória. A posição é achada pelo primeiro Pokémon do time,
// que fica nela com os mesmos bytes cifrados, e conferida pela Bolsa.
std::optional<u32> save_base;
std::array<std::uint8_t, kBoxSize> lead_box{};
bool have_lead{};
unsigned scan_wait{}, save_misses{}, scans{};
u64 title{};
bool logged_save{}, logged_party{};

bool ReadRange(Kernel::Process& process, Memory::MemorySystem& memory, u32 at, std::vector<std::uint8_t>& out,
               std::size_t size) {
    if (!memory.IsValidVirtualAddress(process, at) || !memory.IsValidVirtualAddress(process, at + size - 1))
        return false;
    out.resize(size);
    memory.ReadBlock(process, at, out.data(), size);
    return true;
}

bool LooksLikeSave(Kernel::Process& process, Memory::MemorySystem& memory, u32 base) {
    std::vector<std::uint8_t> box, item;
    if (!ReadRange(process, memory, base + kParty, box, kBoxSize) ||
        !std::equal(box.begin(), box.end(), lead_box.begin()))
        return false;
    return ReadRange(process, memory, base + kMyItem, item, kMyItemSize) && ParseBag(item).has_value();
}

void FindSave(Kernel::Process& process, Memory::MemorySystem& memory) {
    if (!have_lead || scan_wait) {
        if (scan_wait) --scan_wait;
        return;
    }
    scan_wait = 90; // ~30 s entre tentativas (Update roda a cada 20 quadros)
    if (PartyBase >= kParty && LooksLikeSave(process, memory, PartyBase - kParty)) {
        save_base = PartyBase - kParty;
    } else if (scans < 3) {
        ++scans; // a varredura custa alguns milissegundos: no máximo 3 por jogo
        // Procura nos 6 MB em volta da equipe, em pedaços de 64 KB que se sobrepõem.
        constexpr u32 span = 6u << 20, chunk = 64u << 10;
        std::vector<std::uint8_t> buf;
        for (u32 at = PartyBase - span; at < PartyBase + span && !save_base; at += chunk - kBoxSize) {
            if (!ReadRange(process, memory, at, buf, chunk))
                continue;
            for (std::size_t i = 0; i + kBoxSize <= buf.size(); i += 4) {
                if (std::memcmp(buf.data() + i, lead_box.data(), 8) != 0)
                    continue;
                const u32 found = at + static_cast<u32>(i);
                if (found >= kParty && LooksLikeSave(process, memory, found - kParty)) {
                    save_base = found - kParty;
                    break;
                }
            }
        }
    }
    if (save_base) {
        LOG_INFO(Core, "[cashew] tela única: save do jogo achado na memória em {:#010x}", *save_base);
        logged_save = false;
    } else if (!logged_save) {
        LOG_INFO(Core, "[cashew] tela única: save do jogo não achado na memória (Bolsa e Pokédex nativas indisponíveis)");
        logged_save = true;
    }
}

void ReadSave(Kernel::Process& process, Memory::MemorySystem& memory) {
    if (!save_base) {
        FindSave(process, memory);
        return;
    }
    std::vector<std::uint8_t> item, zukan, status;
    std::optional<Bag> bag;
    std::optional<std::array<std::uint8_t, 722>> dex;
    if (ReadRange(process, memory, *save_base + kMyItem, item, kMyItemSize))
        bag = ParseBag(item);
    if (ReadRange(process, memory, *save_base + kZukan, zukan, kZukanSize))
        dex = ParseDex(zukan);
    std::string name;
    if (ReadRange(process, memory, *save_base + kMyStatus, status, kMyStatusSize))
        name = TrainerName(status);
    if (!bag) {
        if (++save_misses >= 3) {
            save_base.reset(); // o jogo mudou a memória de lugar: procura de novo
            save_misses = 0;
        }
        return;
    }
    save_misses = 0;
    std::optional<u32> config;
    std::vector<std::uint8_t> cfg;
    if (ReadRange(process, memory, *save_base + kConfig, cfg, 4))
        config = cfg[0] | cfg[1] << 8 | cfg[2] << 16 | static_cast<u32>(cfg[3]) << 24;
    CashewOneScreen::UpdateSave(*bag, dex, name, config);
}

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
            memory.ReadBlock(process, PartyBase, lead_box.data(), lead_box.size());
        }
    }
    have_lead = best_count > 0;
    if (have_lead && !logged_party) {
        LOG_INFO(Core, "[cashew] tela única: equipe lida da memória ({} Pokémon)", best_count);
        logged_party = true;
    }
    CashewOneScreen::UpdateNativeParty(best);
    ReadSave(process, memory);
}
} // namespace

void Update() {
    if (!Settings::values.cashew_one_screen.GetValue())
        return;
    if (CashewOneScreen::WantsNativeParty()) {
        auto& sys = System::GetInstance();
        const auto proc = sys.Kernel().GetCurrentProcess();
        if (proc && proc->codeset && Supported(proc->codeset->program_id)) {
            if (title != proc->codeset->program_id) {
                title = proc->codeset->program_id;
                XYIcons::Reset();
                save_base.reset();
                have_lead = logged_save = logged_party = false;
                scan_wait = save_misses = scans = 0;
            }
            XYIcons::Start(); // uma vez por jogo; lê os ícones numa thread própria
            ReadNativeParty(*proc, sys.Memory());
        }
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
