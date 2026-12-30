// Copyright 2016-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <csignal>
#include <cstring>
#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/optimization_flags.h>
#include "common/assert.h"
#include "common/microprofile.h"
#include "core/arm/dynarmic/arm_dynarmic.h"
#include "core/arm/dynarmic/arm_dynarmic_cp15.h"
#include "core/arm/dynarmic/arm_exclusive_monitor.h"
#include "core/arm/dynarmic/arm_tick_counts.h"
#include "core/arm/exception_handler.h"
#include "core/cashew_recomp/native/runtime.h"
#include "core/cashew_recomp/recomp.h"
#include "core/cashew_pace.h"
#include "core/core.h"
#include "core/core_timing.h"
#ifdef ENABLE_GDBSTUB
#include "core/gdbstub/gdbstub.h"
#endif
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/process.h"
#include "core/hle/kernel/svc.h"
#include "core/memory.h"

#ifndef SIGILL
constexpr u32 SIGILL = 4;
#endif

#ifndef SIGTRAP
constexpr u32 SIGTRAP = 5;
#endif

namespace Core {

class DynarmicUserCallbacks final : public Dynarmic::A32::UserCallbacks {
public:
    explicit DynarmicUserCallbacks(ARM_Dynarmic& parent)
        : parent(parent), svc_context(parent.system), memory(parent.memory) {}
    ~DynarmicUserCallbacks() = default;

    std::optional<std::uint32_t> MemoryReadCode(VAddr vaddr) override {
        return memory.Read32OrNullopt(vaddr);
    }

    std::uint8_t MemoryRead8(VAddr vaddr) override {
        return memory.Read8(vaddr);
    }
    std::uint16_t MemoryRead16(VAddr vaddr) override {
        return memory.Read16(vaddr);
    }
    std::uint32_t MemoryRead32(VAddr vaddr) override {
        return memory.Read32(vaddr);
    }
    std::uint64_t MemoryRead64(VAddr vaddr) override {
        return memory.Read64(vaddr);
    }

    void MemoryWrite8(VAddr vaddr, std::uint8_t value) override {
        memory.Write8(vaddr, value);
    }
    void MemoryWrite16(VAddr vaddr, std::uint16_t value) override {
        memory.Write16(vaddr, value);
    }
    void MemoryWrite32(VAddr vaddr, std::uint32_t value) override {
        memory.Write32(vaddr, value);
    }
    void MemoryWrite64(VAddr vaddr, std::uint64_t value) override {
        memory.Write64(vaddr, value);
    }

    bool MemoryWriteExclusive8(u32 vaddr, u8 value, u8 expected) override {
        return memory.WriteExclusive8(vaddr, value, expected);
    }
    bool MemoryWriteExclusive16(u32 vaddr, u16 value, u16 expected) override {
        return memory.WriteExclusive16(vaddr, value, expected);
    }
    bool MemoryWriteExclusive32(u32 vaddr, u32 value, u32 expected) override {
        return memory.WriteExclusive32(vaddr, value, expected);
    }
    bool MemoryWriteExclusive64(u32 vaddr, u64 value, u64 expected) override {
        return memory.WriteExclusive64(vaddr, value, expected);
    }

    void InterpreterFallback(VAddr pc, std::size_t num_instructions) override {
        // Should never happen.
        UNREACHABLE_MSG("InterpeterFallback reached with pc = 0x{:08x}, code = 0x{:08x}, num = {}",
                        pc, MemoryReadCode(pc).value(), num_instructions);
    }

    void CallSVC(std::uint32_t swi) override {
        if (swi == Dynarmic::A32::UserConfig::cashew_native_svc) [[likely]] {
            parent.RunNative();
            return;
        }
        Core::CashewPace::ScopedTime t{Core::CashewPace::Slot::Svc};
        svc_context.CallSVC(swi);
    }

    void ExceptionRaised(VAddr pc, Dynarmic::A32::Exception exception) override {
        switch (exception) {
        case Dynarmic::A32::Exception::UndefinedInstruction:
        case Dynarmic::A32::Exception::UnpredictableInstruction:
        case Dynarmic::A32::Exception::DecodeError:
        case Dynarmic::A32::Exception::NoExecuteFault:
            break;
        case Dynarmic::A32::Exception::Breakpoint:
#ifdef ENABLE_GDBSTUB
            if (GDBStub::IsConnected()) {
                parent.SetPC(pc);
                parent.ServeBreak(SIGTRAP);
                return;
            }
#endif
            break;
        case Dynarmic::A32::Exception::SendEvent:
        case Dynarmic::A32::Exception::SendEventLocal:
        case Dynarmic::A32::Exception::WaitForInterrupt:
        case Dynarmic::A32::Exception::WaitForEvent:
        case Dynarmic::A32::Exception::Yield:
        case Dynarmic::A32::Exception::PreloadData:
        case Dynarmic::A32::Exception::PreloadDataWithIntentToWrite:
        case Dynarmic::A32::Exception::PreloadInstruction:
            return;
        }

        static constexpr auto ExceptionToString = [](Dynarmic::A32::Exception e) -> std::string {
            switch (e) {
            case Dynarmic::A32::Exception::UndefinedInstruction:
                return "UndefinedInstruction";
            case Dynarmic::A32::Exception::UnpredictableInstruction:
                return "UnpredictableInstruction";
            case Dynarmic::A32::Exception::DecodeError:
                return "DecodeError";
            case Dynarmic::A32::Exception::NoExecuteFault:
                return "NoExecuteFault";
            case Dynarmic::A32::Exception::Breakpoint:
                return "Breakpoint";
            default:
                return fmt::format("Unknown({})", e);
            }
        };

        parent.SetPC(pc);
#ifdef ENABLE_GDBSTUB
        if (GDBStub::IsConnected()) {
            parent.ServeBreak(SIGILL);
        } else
#endif
        {
            Core::ExceptionType exc_type;
            switch (exception) {
            case Dynarmic::A32::Exception::UndefinedInstruction:
            case Dynarmic::A32::Exception::UnpredictableInstruction:
            case Dynarmic::A32::Exception::DecodeError:
            case Dynarmic::A32::Exception::NoExecuteFault:
                exc_type = Core::ExceptionType::UndefinedInstruction;
                break;
            case Dynarmic::A32::Exception::Breakpoint:
                exc_type = Core::ExceptionType::Break;
                break;
            default:
                exc_type = Core::ExceptionType::UndefinedInstruction;
                break;
            }
            Core::LogException(parent.system, exc_type);
        }
    }

    void AddTicks(std::uint64_t ticks) override {
        parent.GetTimer().AddTicks(ticks);
    }
    std::uint64_t GetTicksRemaining() override {
        s64 ticks = parent.GetTimer().GetDowncount();
        return static_cast<u64>(ticks <= 0 ? 0 : ticks);
    }
    std::uint64_t GetTicksForCode(bool is_thumb, VAddr, std::uint32_t instruction) override {
        return Core::TicksForInstruction(is_thumb, instruction);
    }

    ARM_Dynarmic& parent;
    Kernel::SVCContext svc_context;
    Memory::MemorySystem& memory;
};

ARM_Dynarmic::ARM_Dynarmic(Core::System& system_, Memory::MemorySystem& memory_, u32 core_id_,
                           std::shared_ptr<Core::Timing::Timer> timer_,
                           Core::ExclusiveMonitor& exclusive_monitor_)
    : ARM_Interface(core_id_, timer_), system(system_), memory(memory_),
      cb(std::make_unique<DynarmicUserCallbacks>(*this)),
      exclusive_monitor{dynamic_cast<Core::DynarmicExclusiveMonitor&>(exclusive_monitor_)} {
    SetPageTable(memory.GetCurrentPageTable());
}

ARM_Dynarmic::~ARM_Dynarmic() = default;

MICROPROFILE_DEFINE(ARM_Jit, "ARM JIT", "ARM JIT", MP_RGB(255, 64, 64));

void ARM_Dynarmic::Run() {
    ASSERT(memory.GetCurrentPageTable() == current_page_table);
    MICROPROFILE_SCOPE(ARM_Jit);
    if (break_flag) [[unlikely]] {
        return;
    }

    // Cashew 3DS, recompilador etapa 4: uma imagem nativa entrou em uso; os blocos são montados de novo com o gancho
    if (const u32 g = CashewRecomp::Native::Runtime::Instance().Generation(); g != native_generation) [[unlikely]] {
        native_generation = g;
        ClearInstructionCache(); // todos os JITs (um por tabela de páginas), não só o atual
    }
    // Módulo que acabou de ganhar imagem nativa: só a faixa dele é refeita, em todos os JITs
    for (const auto& [begin, size] : CashewRecomp::Native::Runtime::Instance().TakeInvalidations()) {
        for (const auto& j : jits) {
            j.second->InvalidateCacheRange(begin, size);
        }
    }

    // Cashew 3DS, recompilador etapa 2: o código do jogo é traduzido para ARM64 antes de ele chegar lá
    if (GetID() == 0 && CashewRecomp::PrecompilePending()) [[unlikely]] {
        const auto process = system.Kernel().GetCurrentProcess();
        if (process && process->codeset) {
            CashewRecomp::PrecompileSlice(process->codeset->program_id, 2000, [this](u32 pc, bool thumb) {
                return jit->PrecompileBlock(pc, thumb);
            });
        }
    }

    Core::CashewPace::ScopedTime t{Core::CashewPace::Slot::Cpu};
    jit->Run();
}

namespace {
// Caminho lento da memória do código nativo (página nula, MMIO, desalinhado entre páginas)
u32 NativeRead8(CashewRecomp::Native::Ctx* c, u32 a) {
    return static_cast<Memory::MemorySystem*>(c->user)->Read8(a);
}
u32 NativeRead16(CashewRecomp::Native::Ctx* c, u32 a) {
    return static_cast<Memory::MemorySystem*>(c->user)->Read16(a);
}
u32 NativeRead32(CashewRecomp::Native::Ctx* c, u32 a) {
    return static_cast<Memory::MemorySystem*>(c->user)->Read32(a);
}
u64 NativeRead64(CashewRecomp::Native::Ctx* c, u32 a) {
    return static_cast<Memory::MemorySystem*>(c->user)->Read64(a);
}
void NativeWrite8(CashewRecomp::Native::Ctx* c, u32 a, u32 v) {
    static_cast<Memory::MemorySystem*>(c->user)->Write8(a, static_cast<u8>(v));
}
void NativeWrite16(CashewRecomp::Native::Ctx* c, u32 a, u32 v) {
    static_cast<Memory::MemorySystem*>(c->user)->Write16(a, static_cast<u16>(v));
}
void NativeWrite32(CashewRecomp::Native::Ctx* c, u32 a, u32 v) {
    static_cast<Memory::MemorySystem*>(c->user)->Write32(a, v);
}
void NativeWrite64(CashewRecomp::Native::Ctx* c, u32 a, u64 v) {
    static_cast<Memory::MemorySystem*>(c->user)->Write64(a, v);
}
} // namespace

void ARM_Dynarmic::RunNative() {
    auto& ctx = native_ctx;
    auto& regs = jit->Regs();
    const u32 cpsr = jit->Cpsr();
    const bool thumb = (cpsr & 0x20) != 0;
    const u32 key = regs[15] | (thumb ? 1u : 0u);
    for (int i = 0; i < 16; i++) ctx.regs[i] = regs[i];
    ctx.nzcv = cpsr & 0xF0000000;
    ctx.q = (cpsr >> 27) & 1;
    ctx.ge = cpsr & 0x000F0000;
    ctx.fpscr = jit->Fpscr();
    std::memcpy(ctx.ext, jit->ExtRegs().data(), sizeof(ctx.ext));
    ctx.tls = cp15_state.cp15_thread_uro;
    ctx.page_table = current_page_table->GetPointerArray().data();
    ctx.user = &memory;
    ctx.read8 = NativeRead8;
    ctx.read16 = NativeRead16;
    ctx.read32 = NativeRead32;
    ctx.read64 = NativeRead64;
    ctx.write8 = NativeWrite8;
    ctx.write16 = NativeWrite16;
    ctx.write32 = NativeWrite32;
    ctx.write64 = NativeWrite64;
    const s64 budget = GetTimer().GetDowncount();
    ctx.ticks = budget > 0 ? budget : 1;
    s64 sync_start = ctx.ticks; // ciclos já passados para o timer até aqui

    // Estado do Ctx -> dynarmic (com o PC dado)
    const auto store = [&](u32 pc_key) {
        for (int i = 0; i < 15; i++) regs[i] = ctx.regs[i];
        const bool out_thumb = (pc_key & 1) != 0;
        regs[15] = pc_key & ~1u;
        const u32 now_cpsr = jit->Cpsr();
        const u32 new_cpsr = (now_cpsr & ~(0xF80F0000u | 0x20u | 0x0600FC00u)) | (ctx.nzcv & 0xF0000000) |
                             ((ctx.q & 1) << 27) | (ctx.ge & 0x000F0000) | (out_thumb ? 0x20u : 0u);
        jit->SetCpsr(new_cpsr);
        jit->SetFpscr(ctx.fpscr);
        std::memcpy(jit->ExtRegs().data(), ctx.ext, sizeof(ctx.ext));
    };

    // SVC no meio do nativo: o kernel do Azahar atende aqui e o nativo segue, sem voltar ao dynarmic.
    // Para quando o sistema pede troca de thread ou uma imagem nativa mudou (módulo carregado ou descarregado).
    const u32 generation_before = CashewRecomp::Native::Runtime::Instance().Generation();
    const u64 epoch_before = CashewRecomp::Native::Runtime::Instance().ModulesEpoch();
    const auto svc = [&](u32 imm) -> bool {
        const u32 at = ctx.exit_pc;
        const u32 next = ((at & ~1u) + ((at & 1) ? 2u : 4u)) | (at & 1);
        GetTimer().AddTicks(static_cast<u64>(std::max<s64>(0, sync_start - ctx.ticks)));
        store(next);
        native_reschedule = false;
        {
            Core::CashewPace::ScopedTime t{Core::CashewPace::Slot::Svc};
            cb->svc_context.CallSVC(imm);
        }
        // Estado de volta (os SVC respondem nos registradores)
        for (int i = 0; i < 15; i++) ctx.regs[i] = regs[i];
        const u32 back_cpsr = jit->Cpsr();
        ctx.nzcv = back_cpsr & 0xF0000000;
        ctx.q = (back_cpsr >> 27) & 1;
        ctx.ge = back_cpsr & 0x000F0000;
        ctx.fpscr = jit->Fpscr();
        std::memcpy(ctx.ext, jit->ExtRegs().data(), sizeof(ctx.ext));
        const u32 back_pc = regs[15] | ((back_cpsr & 0x20) ? 1u : 0u);
        ctx.exit_pc = back_pc;
        const s64 left = GetTimer().GetDowncount();
        ctx.ticks = left;
        sync_start = left;
        return !native_reschedule && back_pc == next && left > 0 &&
               CashewRecomp::Native::Runtime::Instance().Generation() == generation_before &&
               CashewRecomp::Native::Runtime::Instance().ModulesEpoch() == epoch_before;
    };

    const auto process = system.Kernel().GetCurrentProcess();
    const u64 program_id = process && process->codeset ? process->codeset->program_id : 0;
    using RunResult = CashewRecomp::Native::Runtime::RunResult;
    RunResult result;
    {
        Core::CashewPace::ScopedTime t{Core::CashewPace::Slot::Native};
        result = CashewRecomp::Native::Runtime::Instance().Run(ctx, program_id, key, svc);
    }
    if (result == RunResult::NotRun) {
        // A imagem não tem mais esta entrada: o dynarmic refaz o bloco sem o gancho
        jit->InvalidateCacheRange(regs[15] & ~1u, 4);
        return;
    }
    if (result == RunResult::RanAndDemoted) {
        // Esta entrada só fazia a ponte: na próxima vez o dynarmic roda o bloco dela por conta própria
        jit->InvalidateCacheRange(key & ~1u, 4);
    }

    GetTimer().AddTicks(static_cast<u64>(std::max<s64>(0, sync_start - ctx.ticks)));
    store(ctx.exit_pc);
}

void ARM_Dynarmic::Step() {
    if (break_flag) [[unlikely]] {
        return;
    }

    jit->Step();
}

void ARM_Dynarmic::SetPC(u32 pc) {
    jit->Regs()[15] = pc;
}

u32 ARM_Dynarmic::GetPC() const {
    return jit->Regs()[15];
}

u32 ARM_Dynarmic::GetReg(int index) const {
    return jit->Regs()[index];
}

void ARM_Dynarmic::SetReg(int index, u32 value) {
    jit->Regs()[index] = value;
}

u32 ARM_Dynarmic::GetVFPReg(int index) const {
    return jit->ExtRegs()[index];
}

void ARM_Dynarmic::SetVFPReg(int index, u32 value) {
    jit->ExtRegs()[index] = value;
}

u32 ARM_Dynarmic::GetVFPSystemReg(VFPSystemRegister reg) const {
    switch (reg) {
    case VFP_FPSCR:
        return jit->Fpscr();
    case VFP_FPEXC:
        return fpexc;
    default:
        UNREACHABLE_MSG("Unknown VFP system register: {}", reg);
    }

    return UINT_MAX;
}

void ARM_Dynarmic::SetVFPSystemReg(VFPSystemRegister reg, u32 value) {
    switch (reg) {
    case VFP_FPSCR:
        jit->SetFpscr(value);
        return;
    case VFP_FPEXC:
        fpexc = value;
        return;
    default:
        UNREACHABLE_MSG("Unknown VFP system register: {}", reg);
    }
}

u32 ARM_Dynarmic::GetCPSR() const {
    return jit->Cpsr();
}

void ARM_Dynarmic::SetCPSR(u32 cpsr) {
    jit->SetCpsr(cpsr);
}

u32 ARM_Dynarmic::GetCP15Register(CP15Register reg) const {
    switch (reg) {
    case CP15_THREAD_UPRW:
        return cp15_state.cp15_thread_uprw;
    case CP15_THREAD_URO:
        return cp15_state.cp15_thread_uro;
    default:
        UNREACHABLE_MSG("Unknown CP15 register: {}", reg);
    }

    return 0;
}

void ARM_Dynarmic::SetCP15Register(CP15Register reg, u32 value) {
    switch (reg) {
    case CP15_THREAD_UPRW:
        cp15_state.cp15_thread_uprw = value;
        return;
    case CP15_THREAD_URO:
        cp15_state.cp15_thread_uro = value;
        return;
    default:
        UNREACHABLE_MSG("Unknown CP15 register: {}", reg);
    }
}

void ARM_Dynarmic::SaveContext(ThreadContext& ctx) {
    ctx.cpu_registers = jit->Regs();
    ctx.cpsr = jit->Cpsr();
    ctx.fpu_registers = jit->ExtRegs();
    ctx.fpscr = jit->Fpscr();
    ctx.fpexc = fpexc;
}

void ARM_Dynarmic::LoadContext(const ThreadContext& ctx) {
    jit->Regs() = ctx.cpu_registers;
    jit->SetCpsr(ctx.cpsr);
    jit->ExtRegs() = ctx.fpu_registers;
    jit->SetFpscr(ctx.fpscr);
    fpexc = ctx.fpexc;
}

void ARM_Dynarmic::PrepareReschedule() {
    native_reschedule = true; // Cashew 3DS: o nativo para de encadear SVCs
    if (jit->IsExecuting()) {
        jit->HaltExecution();
    }
}

void ARM_Dynarmic::ClearInstructionCache() {
    for (const auto& j : jits) {
        j.second->ClearCache();
    }
}

void ARM_Dynarmic::InvalidateCacheRange(u32 start_address, std::size_t length) {
    jit->InvalidateCacheRange(start_address, length);
}

void ARM_Dynarmic::ClearExclusiveState() {
    jit->ClearExclusiveState();
}

std::shared_ptr<Memory::PageTable> ARM_Dynarmic::GetPageTable() const {
    return current_page_table;
}

void ARM_Dynarmic::SetPageTable(const std::shared_ptr<Memory::PageTable>& page_table) {
    if (jit && page_table == current_page_table) {
        return;
    }
    current_page_table = page_table;
    ThreadContext ctx{};
    if (jit) {
        SaveContext(ctx);
    }

    auto iter = jits.find(current_page_table);
    if (iter != jits.end()) {
        jit = iter->second.get();
        LoadContext(ctx);
        return;
    }

    auto new_jit = MakeJit();
    jit = new_jit.get();
    LoadContext(ctx);
    jits.emplace(current_page_table, std::move(new_jit));
}

void ARM_Dynarmic::ServeBreak([[maybe_unused]] int signal) {
#ifdef ENABLE_GDBSTUB
    GDBStub::Break(signal);
#endif
}

std::unique_ptr<Dynarmic::A32::Jit> ARM_Dynarmic::MakeJit() {
    Dynarmic::A32::UserConfig config;
    config.callbacks = cb.get();
    if (current_page_table) {
        config.page_table = &current_page_table->GetPointerArray();
    }
    config.coprocessors[15] = std::make_shared<DynarmicCP15>(cp15_state);
    config.define_unpredictable_behaviour = true;

    // Cashew 3DS, recompilador etapa 4: blocos com código nativo (só no processo do jogo da imagem)
    config.cashew_native_entry = [this](u32 pc, bool thumb) {
        const auto process = system.Kernel().GetCurrentProcess();
        return process && process->codeset &&
               CashewRecomp::Native::Runtime::Instance().HasEntry(process->codeset->program_id,
                                                                  pc | (thumb ? 1u : 0u));
    };

    // Multi-process state
    config.processor_id = GetID();
    config.global_monitor = &exclusive_monitor.monitor;

    return std::make_unique<Dynarmic::A32::Jit>(config);
}

} // namespace Core
