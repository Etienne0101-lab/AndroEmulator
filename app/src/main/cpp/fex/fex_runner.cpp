// FEXCore frontend for AndroEmulator.
//
// Embedding model (following FEX's own TestHarnessRunner shape):
//   Config::Initialize -> HostFeatures -> Context::CreateNewContext ->
//   our SignalDelegator + SyscallHandler (libkernel HLE) -> InitCore ->
//   CreateThread, set RIP/RSP -> ExecuteThread.
// Guest exit longjmps out of the syscall handler, as in FEX's harness.
#include "fex_runner.h"

#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sys/mman.h>
#include <unistd.h>

#if defined(__aarch64__)
#include <sys/auxv.h>
#endif

#include <FEXCore/Config/Config.h>
#include <FEXCore/Core/Context.h>
#include <FEXCore/Core/CoreState.h>
#include <FEXCore/Core/HostFeatures.h>
#include <FEXCore/Core/SignalDelegator.h>
#include <FEXCore/Core/X86Enums.h>
#include <FEXCore/Debug/InternalThreadState.h>
#include <FEXCore/HLE/SyscallHandler.h>
#include <FEXCore/Utils/Allocator.h>
#include <FEXCore/Utils/LogManager.h>
#include <FEXCore/fextl/memory.h>

#include "core/elf_loader.h"
#include "core/guest_loader.h"
#include "core/hle_syscalls.h"
#include "homebrew_elf.h"

namespace andro {
namespace {

void MsgHandler(LogMan::DebugLevels level, const char* message) {
    std::fprintf(stderr, "[FEX %s] %s\n", LogMan::DebugLevelStr(level), message);
}
void AssertHandler(const char* message) {
    std::fprintf(stderr, "[FEX assert] %s\n", message);
    std::fflush(nullptr);
}

void InitFexOnce() {
    static std::once_flag flag;
    std::call_once(flag, [] {
        LogMan::Throw::InstallHandler(AssertHandler);
        LogMan::Msg::InstallHandler(MsgHandler);
        FEXCore::Config::Initialize();
        FEXCore::Config::Load();
        FEXCore::Config::ReloadMetaLayer();
        // Set after Load/Reload: both rebuild the meta layer's option map
        // from config layers and would clobber these back to defaults
        // (32-bit mode). No reload after this point.
        FEXCore::Config::Set(FEXCore::Config::CONFIG_IS64BIT_MODE, "1");
        if (std::getenv("ANDRO_FEX_DUMPIR"))
            FEXCore::Config::Set(FEXCore::Config::CONFIG_PASSMANAGERDUMPIR, "3");
        if (std::getenv("ANDRO_FEX_DISASM"))
            FEXCore::Config::Set(FEXCore::Config::CONFIG_DISASSEMBLE, "3");
#ifdef VIXL_SIMULATOR
        // Runtime calls (syscall handler, compile block) must go through
        // the VIXL indirect-call wrappers, not direct branches to host code.
        FEXCore::Config::Set(FEXCore::Config::CONFIG_DISABLE_VIXL_INDIRECT_RUNTIME_CALLS, "0");
#endif
    });
}

FEXCore::HostFeatures MakeHostFeatures() {
    FEXCore::HostFeatures f{};
    f.DCacheLineLog2 = 4;  // 64-byte lines (4 << 4)
    f.SupportsCacheMaintenanceOps = true;
    f.Supports3DNow = true;
    // FEX implements AVX via SVE256; advertising AVX without the SVE
    // thread-state setup faults. Enable only with real SVE256 (below).
    f.ProcessFeatures.HostType = FEXCore::HostFeatures::HostTypeEnum::Linux;
    f.ProcessFeatures.Is64BitMode = 1;
    f.ProcessPID = uint32_t(getpid());
    const long cores = sysconf(_SC_NPROCESSORS_ONLN);
    for (long i = 0; i < (cores > 0 ? cores : 1); ++i) f.CPUMIDRs.push_back(0);

#if defined(VIXL_SIMULATOR) || !defined(__aarch64__)
    // VIXL simulator feature set (mirrors FEX's own simulator defaults).
    f.ProcessFeatures.SupportsSVE128 = 0;
    f.ProcessFeatures.SupportsSVE256 = 0;
    f.SupportsMOPS = true;
    f.SupportsCLZERO = true;
    f.SupportsAES = true;
    f.SupportsCRC = true;
    f.SupportsSHA = true;
    f.SupportsPMULL_128Bit = true;
    f.SupportsAtomics = true;
    f.SupportsRCPC = false;
    f.SupportsTSOImm9 = false;
    f.SupportsFCMA = true;
    f.SupportsFlagM = true;
    f.SupportsDotProd = true;
#else
    const unsigned long hwcap = getauxval(AT_HWCAP);
    auto has = [&](int bit) { return (hwcap >> bit) & 1ul; };
    f.SupportsAES = has(3);
    f.SupportsPMULL_128Bit = has(4);
    f.SupportsSHA = has(5) && has(6);
    f.SupportsCRC = has(7);
    f.SupportsAtomics = has(8);
    f.SupportsFCMA = has(14);
    f.SupportsRCPC = has(15);
    f.SupportsTSOImm9 = has(26);  // LRCPC2
    f.SupportsFlagM = has(27);
    f.SupportsDotProd = has(20);
    f.ProcessFeatures.SupportsSVE128 = has(22) ? 1 : 0;  // SVE present; width unknown
    uint64_t ctr = 0;
    __asm volatile("mrs %[ctr], ctr_el0" : [ctr] "=r"(ctr));
    if (ctr) f.DCacheLineLog2 = (ctr >> 16) & 0xF;
#endif
    f.SupportsAVXInst = f.ProcessFeatures.SupportsSVE256 != 0;
    f.SupportsAES256 = f.SupportsAVX() && f.SupportsAES;
    return f;
}

class SignalDelegator final : public FEXCore::SignalDelegator {};

struct RunnerState {
    HleState hle;
    GuestImage image;
    jmp_buf exit_jump;
    int exit_code = -1;
    bool faulted = false;
    uint64_t fault_rip = 0;
    FEXCore::Core::CPUState::gdt_segment gdt[32] {};
    void* callret_alloc = nullptr;
    size_t callret_alloc_size = 0;
};

thread_local RunnerState* g_current = nullptr;

// Guest synchronous fault (bad memory access, hlt, ...): record and stop
// the guest instead of crashing the host process.
[[noreturn]] void SynchronousExceptionHandler(FEXCore::Context::Context*,
                                              FEXCore::Core::CpuStateFrame* frame) {
    if (g_current) {
        g_current->faulted = true;
        g_current->fault_rip = frame->State.rip;
        std::longjmp(g_current->exit_jump, 2);
    }
    std::abort();
}

class SyscallHandler final : public FEXCore::HLE::SyscallHandler {
public:
    explicit SyscallHandler(RunnerState* state) : state_(state) {}

    void HandleSyscall(FEXCore::Core::CpuStateFrame* frame) override {
        // FEX leaves RIP at the syscall instruction; the frontend advances
        // it past the 2-byte instruction (same convention as FEX's Linux
        // frontend), otherwise the syscall re-executes forever.
        frame->State.rip += 2;
        auto& regs = frame->State.gregs;
        const uint64_t number = regs[FEXCore::X86State::REG_RAX];
        const uint64_t args[6] = {
            regs[FEXCore::X86State::REG_RDI], regs[FEXCore::X86State::REG_RSI],
            regs[FEXCore::X86State::REG_RDX], regs[10],  // r10
            regs[FEXCore::X86State::REG_R8],  regs[FEXCore::X86State::REG_R9],
        };
        const SyscallOutcome out = DispatchOrbisSyscall(state_->hle, number, args);
        regs[FEXCore::X86State::REG_RAX] = out.rax;
        if (out.exited) {
            state_->exit_code = out.exit_code;
            std::longjmp(state_->exit_jump, 1);
        }
    }

    FEXCore::HLE::ExecutableRangeInfo QueryGuestExecutableRange(
        FEXCore::Core::InternalThreadState*, uint64_t) override {
        return {state_->image.base, state_->image.span, false};
    }

    std::optional<FEXCore::ExecutableFileSectionInfo> LookupExecutableFileSection(
        FEXCore::Core::InternalThreadState*, uint64_t) override {
        return std::nullopt;
    }

private:
    RunnerState* state_;
};

}  // namespace

RunResult RunGuestElf(const std::vector<uint8_t>& elf_bytes) {
    RunResult result;
    const ElfInfo elf = ParseElfBytes(elf_bytes, "guest");
    if (!elf.ok || !elf.is_x86_64) {
        result.error = elf.error.empty() ? "not an x86-64 ELF" : elf.error;
        return result;
    }

    RunnerState state;
    state.image = LoadGuestImage(elf, elf_bytes);
    if (!state.image.ok) {
        result.error = state.image.error;
        return result;
    }

    InitFexOnce();
    auto ctx = FEXCore::Context::Context::CreateNewContext(MakeHostFeatures());
    SignalDelegator delegator;
    SyscallHandler handler(&state);
    ctx->SetSignalDelegator(&delegator);
    ctx->SetSyscallHandler(&handler);
    if (!ctx->InitCore()) {
        result.error = "FEXCore InitCore failed";
        UnloadGuestImage(state.image);
        return result;
    }

    auto* thread = ctx->CreateThread(nullptr);
    if (!thread) {
        result.error = "FEXCore CreateThread failed";
        UnloadGuestImage(state.image);
        return result;
    }
    // Frontend thread setup FEXCore expects (call-ret stack, GDT, fault
    // handler) -- mirrors the shape of FEX's own Linux frontend.
    {
        constexpr size_t kCallRet = FEXCore::Core::InternalThreadState::CALLRET_STACK_SIZE;
        const size_t page = 4096;
        state.callret_alloc_size = kCallRet + 2 * page;
        state.callret_alloc = mmap(nullptr, state.callret_alloc_size, PROT_NONE,
                                   MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
        if (state.callret_alloc == MAP_FAILED) {
            result.error = "call-ret stack mmap failed";
            UnloadGuestImage(state.image);
            return result;
        }
        auto* base = static_cast<char*>(state.callret_alloc) + page;
        mprotect(base, kCallRet, PROT_READ | PROT_WRITE);
        thread->CallRetStackBase = base;
        auto& cpu = thread->CurrentFrame->State;
        cpu.callret_sp = reinterpret_cast<uint64_t>(base) + kCallRet / 4;
        cpu.segment_arrays[FEXCore::Core::CPUState::SEGMENT_ARRAY_INDEX_GDT] = state.gdt;
        cpu.segment_arrays[FEXCore::Core::CPUState::SEGMENT_ARRAY_INDEX_LDT] = state.gdt;
        cpu.cs_idx = FEXCore::Core::CPUState::DEFAULT_USER_CS << 3;
        auto* gdt = FEXCore::Core::CPUState::GetSegmentFromIndex(cpu, cpu.cs_idx);
        FEXCore::Core::CPUState::SetGDTBase(gdt, 0);
        FEXCore::Core::CPUState::SetGDTLimit(gdt, 0xFFFFFU);
        gdt->L = 1;  // long mode
        gdt->D = 0;
        cpu.cs_cached = FEXCore::Core::CPUState::CalculateGDTBase(*gdt);
        thread->CurrentFrame->Pointers.SynchronousExceptionHandler =
            reinterpret_cast<uintptr_t>(&SynchronousExceptionHandler);
        thread->FrontendPtr = &state;
    }
    thread->CurrentFrame->State.rip = state.image.entry;
    thread->CurrentFrame->State.gregs[FEXCore::X86State::REG_RSP] = state.image.stack_top;

    // Register allocator TLS for this thread before execution.
    FEXCore::Allocator::RegisterTLSData(thread);
    g_current = &state;
    const int jump = setjmp(state.exit_jump);
    if (jump == 0) {
        ctx->ExecuteThread(thread);
        // ExecuteThread returned without an exit syscall: guest stopped
        // some other way (fault handler, hlt, ...). Report, don't fake.
        result.error = "guest execution stopped without exit syscall";
    } else if (jump == 1) {
        result.ok = true;
        result.exit_code = state.exit_code;
    } else {
        char buf[96];
        std::snprintf(buf, sizeof(buf), "guest fault at rip=0x%llx",
                      (unsigned long long)state.fault_rip);
        result.error = buf;
    }
    g_current = nullptr;
    FEXCore::Allocator::UninstallTLSData(thread);
    result.stdout_text = state.hle.captured_stdout;
    result.stderr_text = state.hle.captured_stderr;
    result.syscall_count = state.hle.syscall_count;
    result.enosys_count = state.hle.enosys_count;
    result.last_enosys = state.hle.last_enosys;

    ctx->DestroyThread(thread);
    if (state.callret_alloc) munmap(state.callret_alloc, state.callret_alloc_size);
    UnloadGuestImage(state.image);
    return result;
}

RunResult RunHomebrewTest() {
    return RunGuestElf(std::vector<uint8_t>(kHomebrewElf, kHomebrewElf + sizeof(kHomebrewElf)));
}

std::string RunResultToJson(const RunResult& r) {
    std::string j = "{\"ok\":";
    j += r.ok ? "true" : "false";
    if (!r.error.empty()) j += ",\"error\":\"" + JsonEscape(r.error) + "\"";
    j += ",\"exit_code\":" + std::to_string(r.exit_code);
    j += ",\"stdout\":\"" + JsonEscape(r.stdout_text) + "\"";
    j += ",\"stderr\":\"" + JsonEscape(r.stderr_text) + "\"";
    j += ",\"syscall_count\":" + std::to_string(r.syscall_count);
    j += ",\"enosys_count\":" + std::to_string(r.enosys_count);
    j += ",\"last_enosys\":" + std::to_string(r.last_enosys);
    j += "}";
    return j;
}

}  // namespace andro
