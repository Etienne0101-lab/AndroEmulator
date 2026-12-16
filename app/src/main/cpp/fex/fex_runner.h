#pragma once
// FEXCore frontend: executes a decrypted x86-64 guest ELF on ARM64
// (or under the VIXL simulator on an x86-64 host) with AndroEmulator's
// libkernel HLE syscall surface. This is the Phase 2 execution engine;
// commercial titles additionally need the Phase 3 GPU/HLE surfaces.
#include <cstdint>
#include <string>
#include <vector>

namespace andro {

struct RunResult {
    bool ok = false;          // guest exited via exit syscall
    std::string error;
    int exit_code = -1;
    std::string stdout_text;
    std::string stderr_text;
    uint64_t syscall_count = 0;
    uint64_t enosys_count = 0;
    uint64_t last_enosys = 0;
};

// Execute guest ELF bytes. Never throws; guest faults and load failures
// land in RunResult::error. One guest process per call.
RunResult RunGuestElf(const std::vector<uint8_t>& elf_bytes);

// Execute the built-in homebrew test ELF (tools/make_homebrew_elf.py).
RunResult RunHomebrewTest();

std::string RunResultToJson(const RunResult& r);

}  // namespace andro
