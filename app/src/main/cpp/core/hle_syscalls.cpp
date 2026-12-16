#include "hle_syscalls.h"

#include <sys/mman.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace andro {
namespace {
// FreeBSD syscall numbers (Orbis inherits these).
constexpr uint64_t SYS_exit = 1;
constexpr uint64_t SYS_read = 3;
constexpr uint64_t SYS_write = 4;
constexpr uint64_t SYS_close = 6;
constexpr uint64_t SYS_getpid = 20;
constexpr uint64_t SYS_getuid = 24;
constexpr uint64_t SYS_geteuid = 25;
constexpr uint64_t SYS_getegid = 43;
constexpr uint64_t SYS_getgid = 47;
constexpr uint64_t SYS_ioctl = 54;
constexpr uint64_t SYS_munmap = 73;
constexpr uint64_t SYS_mprotect = 74;
constexpr uint64_t SYS_clock_gettime = 232;
constexpr uint64_t SYS_nanosleep = 240;
constexpr uint64_t SYS_sched_yield = 331;
constexpr uint64_t SYS_mmap = 477;

uint64_t NegErrno(int e) { return uint64_t(-int64_t(e)); }
}  // namespace

SyscallOutcome DispatchOrbisSyscall(HleState& state, uint64_t number,
                                    const uint64_t args[6]) {
    SyscallOutcome out;
    ++state.syscall_count;
    switch (number) {
        case SYS_exit:
            out.exited = true;
            out.exit_code = int(args[0] & 0xFF);
            out.rax = 0;
            return out;
        case SYS_write: {
            const uint64_t fd = args[0];
            const char* buf = reinterpret_cast<const char*>(args[1]);
            const uint64_t len = args[2];
            if (!buf && len) { out.rax = NegErrno(EFAULT); return out; }
            if (fd == 1) state.captured_stdout.append(buf, len);
            else if (fd == 2) state.captured_stderr.append(buf, len);
            else { out.rax = NegErrno(EBADF); return out; }
            out.rax = len;
            return out;
        }
        case SYS_read:
            // No guest stdin in Phase 2: EOF, not a hang.
            out.rax = 0;
            return out;
        case SYS_close:
            out.rax = 0;
            return out;
        case SYS_getpid: out.rax = uint64_t(getpid()); return out;
        case SYS_getuid: out.rax = uint64_t(getuid()); return out;
        case SYS_geteuid: out.rax = uint64_t(geteuid()); return out;
        case SYS_getgid: out.rax = uint64_t(getgid()); return out;
        case SYS_getegid: out.rax = uint64_t(getegid()); return out;
        case SYS_ioctl:
            out.rax = NegErrno(ENOTTY);
            return out;
        case SYS_clock_gettime: {
            // Guest struct timespec { int64 sec; int64 nsec; }
            auto* ts = reinterpret_cast<int64_t*>(args[1]);
            if (!ts) { out.rax = NegErrno(EFAULT); return out; }
            struct timespec host {};
            clockid_t clk = args[0] == 0 ? CLOCK_REALTIME : CLOCK_MONOTONIC;
            if (clock_gettime(clk, &host) != 0) { out.rax = NegErrno(errno); return out; }
            ts[0] = host.tv_sec;
            ts[1] = host.tv_nsec;
            out.rax = 0;
            return out;
        }
        case SYS_nanosleep: {
            const auto* req = reinterpret_cast<const int64_t*>(args[0]);
            if (!req) { out.rax = NegErrno(EFAULT); return out; }
            struct timespec host { time_t(req[0]), long(req[1]) };
            out.rax = nanosleep(&host, nullptr) == 0 ? 0 : NegErrno(errno);
            return out;
        }
        case SYS_sched_yield:
            sched_yield();
            out.rax = 0;
            return out;
        case SYS_mmap: {
            // Guest and host share an address space (identity mapping), so
            // anonymous guest mappings are host mappings. File-backed guest
            // mmap is Phase 4 (guest filesystem); reject it honestly.
            if (int64_t(args[4]) != -1) { out.rax = NegErrno(ENOSYS); return out; }
            void* p = mmap(reinterpret_cast<void*>(args[0]), size_t(args[1]),
                           int(args[2]), int(args[3]) | MAP_ANONYMOUS | MAP_PRIVATE,
                           -1, 0);
            out.rax = p == MAP_FAILED ? NegErrno(errno) : reinterpret_cast<uint64_t>(p);
            return out;
        }
        case SYS_munmap:
            out.rax = munmap(reinterpret_cast<void*>(args[0]), size_t(args[1])) == 0
                          ? 0 : NegErrno(errno);
            return out;
        case SYS_mprotect:
            out.rax = mprotect(reinterpret_cast<void*>(args[0]), size_t(args[1]),
                               int(args[2])) == 0 ? 0 : NegErrno(errno);
            return out;
        default:
            ++state.enosys_count;
            state.last_enosys = number;
            out.rax = NegErrno(ENOSYS);
            return out;
    }
}

}  // namespace andro
