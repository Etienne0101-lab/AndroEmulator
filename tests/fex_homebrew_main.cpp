// Phase 2 execution proof: run the homebrew x86-64 ELF through FEXCore
// (ARM64 JIT; VIXL-simulated on x86-64 hosts) and check its output.
// Usage: fex_homebrew_test [path-to-homebrew.elf]
#include <cstdio>
#include <csignal>
#include <execinfo.h>
#include <string>
#include <unistd.h>
#include <vector>

#include "fex/fex_runner.h"

// Crash diagnostics for CI: a segfault in the JIT/simulator should say
// where, not just exit 139.
static void OnSegv(int, siginfo_t* info, void*) {
    void* frames[32];
    int n = backtrace(frames, 32);
    char buf[128];
    int len = snprintf(buf, sizeof(buf), "SIGSEGV addr=%p\n", info->si_addr);
    write(2, buf, len);
    backtrace_symbols_fd(frames, n, 2);
    _exit(139);
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    struct sigaction sa {};
    sa.sa_sigaction = OnSegv;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);
    andro::RunResult r;
    if (argc > 1) {
        std::FILE* f = std::fopen(argv[1], "rb");
        if (!f) {
            std::fprintf(stderr, "cannot open %s\n", argv[1]);
            return 2;
        }
        std::vector<uint8_t> bytes;
        uint8_t buf[8192];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
            bytes.insert(bytes.end(), buf, buf + n);
        std::fclose(f);
        r = andro::RunGuestElf(bytes);
    } else {
        r = andro::RunHomebrewTest();
    }
    std::printf("ok=%s exit=%d syscalls=%llu enosys=%llu\n", r.ok ? "true" : "false",
                r.exit_code, (unsigned long long)r.syscall_count,
                (unsigned long long)r.enosys_count);
    std::printf("stdout: %s", r.stdout_text.c_str());
    if (!r.error.empty()) std::printf("error: %s\n", r.error.c_str());
    const bool pass = r.ok && r.exit_code == 0 &&
                      r.stdout_text.find("sum=5050 OK") != std::string::npos;
    std::printf(pass ? "HOMEBREW EXECUTION PASSED\n" : "HOMEBREW EXECUTION FAILED\n");
    return pass ? 0 : 1;
}
