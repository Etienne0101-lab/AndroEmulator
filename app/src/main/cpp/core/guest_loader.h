#pragma once
// Guest ELF loader: maps a decrypted x86-64 ELF's PT_LOAD segments into
// host memory (identity-mapped, as FEX expects for 64-bit guests) and
// prepares a guest stack. This is the memory half of Phase 2; execution
// is the FEXCore frontend in ../fex/.
#include <cstdint>
#include <string>
#include <vector>
#include "elf_loader.h"

namespace andro {

struct GuestImage {
    bool ok = false;
    std::string error;
    uint64_t base = 0;        // host address == guest address of load span start
    uint64_t span = 0;
    uint64_t entry = 0;       // guest RIP
    uint64_t stack_top = 0;   // guest RSP (16-byte aligned, SysV-style)
    void* mapping = nullptr;  // mmap base to release
    size_t mapping_size = 0;
    void* stack_mapping = nullptr;
    size_t stack_size = 0;
};

// Map `bytes` (already validated by ParseElfBytes) plus an 8 MiB stack.
// ET_DYN images are relocated to the mmap base; ET_EXEC images keep their
// linked vaddrs as offsets from the base when they would collide with the
// host, which is the common case for PS5 eboot.bin (linked low).
GuestImage LoadGuestImage(const ElfInfo& elf, const std::vector<uint8_t>& bytes);
void UnloadGuestImage(GuestImage& img);

}  // namespace andro
