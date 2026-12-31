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
void ScanStep(Kernel::Process& process, Memory::MemorySystem& memory);
u64 title{};
bool logged_save{}, logged_party{};
u32 icon_cursor = 0x00100000; // busca da tabela de ícones; volta ao início a cada jogo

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
    // Só os 8 primeiros bytes (constante de criptografia, controle e soma): eles não são cifrados, e na cópia
    // do save o Pokémon pode estar decifrado. A Bolsa logo antes confirma.
    if (!ReadRange(process, memory, base + kParty, box, 8) || !std::equal(box.begin(), box.end(), lead_box.begin()))
        return false;
    return ReadRange(process, memory, base + kMyItem, item, kMyItemSize) && ParseBag(item).has_value();
}

// Regiões de memória onde o jogo pode manter a cópia do save: heap do processo e FCRAM linear.
constexpr std::array<std::pair<u32, u32>, 2> kScanRegions{{{0x08000000u, 0x10000000u}, {0x14000000u, 0x1C000000u}}};
u32 scan_cursor{};
std::size_t scan_region{};
bool scan_done{};

void ScanFinished() {
    if (save_base) {
        LOG_INFO(Core, "[cashew] tela única: save do jogo achado na memória em {:#010x}", *save_base);
    } else if (!logged_save) {
        LOG_INFO(Core, "[cashew] tela única: save do jogo não achado na memória (Bolsa e Pokédex nativas indisponíveis)");
        logged_save = true;
    }
}

// Procura a cópia do save aos poucos: 1 MB por chamada, para não travar o jogo.
void ScanStep(Kernel::Process& process, Memory::MemorySystem& memory) {
    if (!have_lead || save_base || scan_done)
        return;
    if (scan_cursor == 0) {
        // Primeiro a posição mais provável: o time na memória já é o do save.
        if (PartyBase >= kParty && LooksLikeSave(process, memory, PartyBase - kParty)) {
            save_base = PartyBase - kParty;
            ScanFinished();
            return;
        }
        scan_cursor = kScanRegions[0].first;
    }
    constexpr u32 chunk = 1u << 20;
    std::vector<std::uint8_t> buf;
    const auto [begin, end] = kScanRegions[scan_region];
    if (ReadRange(process, memory, scan_cursor, buf, chunk + kBoxSize)) {
        for (std::size_t i = 0; i + kBoxSize <= buf.size(); i += 4) {
            if (std::memcmp(buf.data() + i, lead_box.data(), 8) != 0)
                continue;
            const u32 found = scan_cursor + static_cast<u32>(i);
            if (found != PartyBase && found >= kParty && LooksLikeSave(process, memory, found - kParty)) {
                save_base = found - kParty;
                ScanFinished();
                return;
            }
        }
    }
    scan_cursor += chunk;
    if (scan_cursor >= end) {
        if (++scan_region >= kScanRegions.size()) {
            scan_done = true;
            ScanFinished();
            return;
        }
        scan_cursor = kScanRegions[scan_region].first;
    }
}

void FindSave(Kernel::Process& process, Memory::MemorySystem& memory) {
    ScanStep(process, memory);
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
    unsigned best_count = 0, best_stride = 0;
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
            best_stride = layout.stride;
            memory.ReadBlock(process, PartyBase, lead_box.data(), lead_box.size());
        }
    }
    have_lead = best_count > 0;
    if (have_lead && !logged_party) {
        LOG_INFO(Core, "[cashew] tela única: equipe lida da memória ({} Pokémon, espaçamento {})", best_count, best_stride);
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
                scan_cursor = 0;
                scan_region = 0;
                scan_done = false;
                icon_cursor = 0x00100000;
            }
            XYIcons::Start(); // uma vez por jogo; lê os ícones numa thread própria
            ReadNativeParty(*proc, sys.Memory());
        }
    }
    {
        // A tabela espécie -> ícone fica no código do jogo: procura 1 MB a cada 4 quadros até achar.
        static unsigned tick2{};
        auto& sys = System::GetInstance();
        const auto proc = sys.Kernel().GetCurrentProcess();
        if (++tick2 % 4 == 2 && proc && proc->codeset && Supported(proc->codeset->program_id) &&
            XYIcons::IconCount() && !XYIcons::HasTable() && icon_cursor < 0x06000000u) {
            // Lê só a parte válida do pedaço (de página em página), para a tabela perto do fim do código
            // não ser pulada junto com o pedaço inteiro.
            std::vector<std::uint8_t> buf;
            const u32 want = (1u << 20) + (16u << 10);
            u32 valid = 0;
            while (valid < want && sys.Memory().IsValidVirtualAddress(*proc, icon_cursor + valid))
                valid += 0x1000;
            if (valid && ReadRange(*proc, sys.Memory(), icon_cursor, buf, std::min(valid, want)))
                XYIcons::OfferMemory(buf.data(), buf.size(), icon_cursor);
            icon_cursor += 1u << 20;
            if (icon_cursor >= 0x06000000u && !XYIcons::HasTable())
                LOG_INFO(Core, "[cashew] tela única: tabela de ícones não achada na memória");
        }
        if (XYIcons::HasTable() && proc && proc->codeset && Supported(proc->codeset->program_id))
            XYIcons::ReadForms([&](u32 at, u32 size, std::vector<std::uint8_t>& out) {
                return ReadRange(*proc, sys.Memory(), at, out, size);
            });
    }
    {
        // A busca do save anda mesmo com o menu fechado (1 MB a cada 4 quadros), depois que o time foi lido uma vez.
        static unsigned tick{};
        auto& sys = System::GetInstance();
        const auto proc = sys.Kernel().GetCurrentProcess();
        if (++tick % 4 == 0 && proc && proc->codeset && Supported(proc->codeset->program_id) && !save_base)
            ScanStep(*proc, sys.Memory());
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
