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
// Constante de criptografia de cada Pokémon da equipe (ordem original), para casar com a cópia da batalha.
std::array<std::optional<u32>, 6> party_ec{};
// Últimos estados registrados no log (uma linha por mudança).
int logged_base = -3;
std::array<int, 6> logged_order{-2, -2, -2, -2, -2, -2};
std::array<unsigned, 6> logged_species{};
u32 logged_copy{};

// Sonda do widescreen: busca única, aos poucos, do float 400/240 (0x3FD55555) no heap do jogo.
u32 aspect_cursor = 0x08000000u;
bool aspect_done{};
std::vector<u32> aspect_hits;
std::vector<std::uint8_t> aspect_buf; // reaproveitado a cada pedaço de 1 MB

u32 LoadU32(const std::uint8_t* p) {
    return p[0] | p[1] << 8 | p[2] << 16 | static_cast<u32>(p[3]) << 24;
}

// Lê a cópia PK6 da equipe na batalha em base: constantes de criptografia e espécies, na ordem da batalha.
// Cada entrada passa pela soma de verificação e pelos limites do DecodePK6 (espécie 1..721).
unsigned ReadBattleCopy(Kernel::Process& process, Memory::MemorySystem& memory, u32 base,
                        std::array<std::optional<u32>, 6>& ec, std::array<unsigned, 6>& species) {
    ec = {};
    species = {};
    unsigned count = 0;
    for (unsigned p = 0; p < 6; ++p) {
        const u32 at = base + BattleCopyStride * p;
        if (!memory.IsValidVirtualAddress(process, at) ||
            !memory.IsValidVirtualAddress(process, at + BattleCopyStride - 1))
            break;
        std::array<std::uint8_t, kBoxSize> box{};
        memory.ReadBlock(process, at, box.data(), box.size());
        std::optional<PartyMon> mon;
        for (const auto layout : PartyLayouts) {
            if (layout.stride != BattleCopyStride)
                continue;
            std::array<std::uint8_t, kStatsSize> stats{};
            memory.ReadBlock(process, at + layout.stats, stats.data(), stats.size());
            if ((mon = DecodePK6(box, stats)))
                break;
        }
        if (!mon)
            break;
        ec[p] = LoadU32(box.data());
        species[p] = mon->species;
        ++count;
    }
    return count;
}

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
    std::array<std::optional<u32>, 6> best_ec{};
    unsigned best_count = 0, best_stride = 0;
    for (const auto layout : PartyLayouts) {
        std::array<std::optional<PartyMon>, 6> found{};
        std::array<std::optional<u32>, 6> found_ec{};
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
            found_ec[slot] = LoadU32(box.data());
            ++count;
        }
        if (count > best_count) {
            best = found;
            best_ec = found_ec;
            best_count = count;
            best_stride = layout.stride;
            memory.ReadBlock(process, PartyBase, lead_box.data(), lead_box.size());
        }
    }
    have_lead = best_count > 0;
    if (best_count)
        party_ec = best_ec;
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
                party_ec = {};
                aspect_cursor = 0x08000000u;
                aspect_done = false;
                aspect_hits.clear();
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
    if (Settings::values.cashew_widescreen.GetValue() && !aspect_done) {
        // Widescreen (diagnóstico): onde o jogo guarda a proporção 400/240 da tela de cima. 1 MB a cada 4 quadros,
        // uma vez por jogo; registra até 32 endereços.
        static unsigned tick3{};
        auto& sys = System::GetInstance();
        const auto proc = sys.Kernel().GetCurrentProcess();
        if (++tick3 % 4 == 1 && proc && proc->codeset && Supported(proc->codeset->program_id)) {
            constexpr u32 chunk = 1u << 20, end = 0x10000000u;
            auto& buf = aspect_buf;
            if (ReadRange(*proc, sys.Memory(), aspect_cursor, buf, chunk)) {
                for (std::size_t i = 0; i + 4 <= buf.size() && aspect_hits.size() < 32; i += 4)
                    if (LoadU32(buf.data() + i) == 0x3FD55555u)
                        aspect_hits.push_back(aspect_cursor + static_cast<u32>(i));
            }
            aspect_cursor += chunk;
            if (aspect_cursor >= end || aspect_hits.size() >= 32) {
                aspect_done = true;
                aspect_buf = {};
                std::string list;
                for (const u32 at : aspect_hits)
                    list += fmt::format(" {:#010x}", at);
                LOG_INFO(Core, "[cashew] widescreen: float 400/240 (0x3FD55555) no heap: {} endereço(s){}",
                         aspect_hits.size(), list);
            }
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
    int chosen = -1;
    bool ambiguous = false;
    for (unsigned b = 0; b < Bases.size(); ++b) {
        const auto base = Bases[b];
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
        if (result[0].level) {
            ambiguous = true; // Ambiguous battle layout: do not guess which side belongs to the player.
            break;
        }
        result = candidate;
        chosen = static_cast<int>(b);
    }
    const int state = ambiguous ? -2 : chosen;
    if (state != logged_base) {
        logged_base = state;
        if (ambiguous)
            LOG_INFO(Core, "[cashew] batalha: structs de 580 ambíguas (mais de uma base válida); dados não usados");
        else if (chosen >= 0)
            LOG_INFO(Core, "[cashew] batalha: structs de 580 aceitas na base {:#010x}", Bases[chosen]);
        else
            LOG_INFO(Core, "[cashew] batalha: nenhuma base das structs de 580 válida");
    }
    if (!ambiguous && result[0].level)
        CashewOneScreen::UpdateParty(result, stamp);

    // Quem está em campo: a cópia PK6 da equipe do tipo de batalha (BattleCopiesFor), casada com a equipe original
    // pela constante de criptografia (nada de nível ou HP).
    std::array<int, 6> order{-1, -1, -1, -1, -1, -1};
    std::array<unsigned, 6> species{};
    u32 copy_base = 0;
    const auto copies = BattleCopiesFor(ambiguous ? -1 : chosen);
    std::vector<std::array<std::optional<u32>, 6>> read(copies.size());
    std::vector<std::array<unsigned, 6>> read_species(copies.size());
    for (std::size_t i = 0; i < copies.size(); ++i)
        ReadBattleCopy(*process, memory, copies[i], read[i], read_species[i]);
    const int which = PickBattleOrder(read, party_ec, order);
    const bool copy_ambiguous = which == -2;
    if (which >= 0) {
        species = read_species[static_cast<std::size_t>(which)];
        copy_base = copies[static_cast<std::size_t>(which)];
    }
    CashewOneScreen::UpdateBattleOrder(order);
    if (order != logged_order || species != logged_species || copy_base != logged_copy) {
        logged_order = order;
        logged_species = species;
        logged_copy = copy_base;
        if (copy_ambiguous)
            LOG_INFO(Core, "[cashew] batalha: cópias PK6 da equipe discordam; quem está em campo fica desconhecido");
        else if (order[0] < 0)
            LOG_INFO(Core, "[cashew] batalha: cópia PK6 da equipe não achada ou não casa com a equipe");
        else
            LOG_INFO(Core,
                     "[cashew] batalha: cópia PK6 em {:#010x}, espécies na ordem da batalha {} {} {} {} {} {}; "
                     "em campo = índice {} da equipe; ordem {} {} {} {} {} {}",
                     copy_base, species[0], species[1], species[2], species[3], species[4], species[5], order[0],
                     order[0], order[1], order[2], order[3], order[4], order[5]);
    }
}
} // namespace Core::XYBridge
