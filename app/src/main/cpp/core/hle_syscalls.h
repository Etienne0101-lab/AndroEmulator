#pragma once
// libkernel HLE syscall surface (Phase 2 minimum).
//
// Orbis OS is FreeBSD-derived and PS5 guest code enters the kernel with
// the `syscall` instruction using FreeBSD syscall numbers. This dispatcher
// is pure host logic (no FEX types) so it is unit-testable on any host;
// the FEX frontend adapts guest registers to it. Errors return -errno
// in RAX (documented simplification of FreeBSD's carry-flag convention).
//
// Implemented: exit, read/write (captured), close, getpid/getuid/geteuid/
// getgid/getegid, clock_gettime, nanosleep, sched_yield, mmap/munmap/
// mprotect (host passthrough), ioctl (ENOTTY). Everything else returns
// -ENOSYS and is counted, never silently faked.
#include <cstdint>
#include <string>

namespace andro {

struct SyscallOutcome {
    uint64_t rax = 0;
    bool exited = false;
    int exit_code = 0;
};

struct HleState {
    std::string captured_stdout;
    std::string captured_stderr;
    uint64_t syscall_count = 0;
    uint64_t enosys_count = 0;
    uint64_t last_enosys = 0;
};

// args are guest rdi, rsi, rdx, r10, r8, r9 (SysV syscall convention).
SyscallOutcome DispatchOrbisSyscall(HleState& state, uint64_t number,
                                    const uint64_t args[6]);

}  // namespace andro
