#include "guest_loader.h"

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>

namespace andro {
namespace {
size_t PageSize() {
    long ps = sysconf(_SC_PAGESIZE);
    return ps > 0 ? size_t(ps) : 4096;
}
uint64_t AlignDown(uint64_t v, uint64_t a) { return v & ~(a - 1); }
uint64_t AlignUp(uint64_t v, uint64_t a) { return (v + a - 1) & ~(a - 1); }
}  // namespace

GuestImage LoadGuestImage(const ElfInfo& elf, const std::vector<uint8_t>& bytes) {
    GuestImage img;
    if (!elf.ok || !elf.is_x86_64) {
        img.error = elf.error.empty() ? "not an x86-64 ELF" : elf.error;
        return img;
    }
    const uint64_t page = PageSize();

    uint64_t min_vaddr = UINT64_MAX, max_vaddr = 0;
    for (const auto& seg : elf.segments) {
        if (seg.type != 1) continue;  // PT_LOAD
        min_vaddr = std::min(min_vaddr, seg.vaddr);
        max_vaddr = std::max(max_vaddr, seg.vaddr + seg.memsz);
    }
    if (min_vaddr == UINT64_MAX) {
        img.error = "no PT_LOAD segments";
        return img;
    }
    const uint64_t span = AlignUp(max_vaddr - AlignDown(min_vaddr, page), page);
    if (span == 0 || span > (uint64_t(4) << 30)) {
        img.error = "guest load span out of supported range";
        return img;
    }

    void* map = mmap(nullptr, span, PROT_READ | PROT_WRITE,
                     MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    if (map == MAP_FAILED) {
        img.error = "guest mmap failed";
        return img;
    }
    img.mapping = map;
    img.mapping_size = span;
    img.base = reinterpret_cast<uint64_t>(map);
    img.span = span;
    // Guest vaddr V lands at base + (V - align_down(min_vaddr)).
    const uint64_t bias = img.base - AlignDown(min_vaddr, page);

    for (const auto& seg : elf.segments) {
        if (seg.type != 1 || seg.filesz == 0) continue;
        if (seg.offset + seg.filesz > bytes.size()) {
            img.error = "PT_LOAD segment extends past end of file";
            UnloadGuestImage(img);
            return img;
        }
        std::memcpy(reinterpret_cast<void*>(bias + seg.vaddr),
                    bytes.data() + seg.offset, seg.filesz);
    }
    // Apply segment protections (W^X where the ELF asks for it).
    for (const auto& seg : elf.segments) {
        if (seg.type != 1) continue;
        int prot = 0;
        if (seg.flags & 4) prot |= PROT_READ;
        if (seg.flags & 2) prot |= PROT_WRITE;
        if (seg.flags & 1) prot |= PROT_EXEC;
        const uint64_t start = AlignDown(bias + seg.vaddr, page);
        const uint64_t end = AlignUp(bias + seg.vaddr + seg.memsz, page);
        if (end > start) mprotect(reinterpret_cast<void*>(start), end - start, prot);
    }

    img.entry = bias + elf.entry;

    img.stack_size = 8u << 20;
    void* stack = mmap(nullptr, img.stack_size, PROT_READ | PROT_WRITE,
                       MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    if (stack == MAP_FAILED) {
        img.error = "guest stack mmap failed";
        UnloadGuestImage(img);
        return img;
    }
    img.stack_mapping = stack;
    // SysV entry: RSP 16-byte aligned, [RSP] = argc. Homebrew entry code
    // exits via syscall and never returns, but keep the ABI shape honest.
    uint64_t top = reinterpret_cast<uint64_t>(stack) + img.stack_size;
    top = AlignDown(top - 16, 16);
    *reinterpret_cast<uint64_t*>(top) = 0;      // argc = 0
    *reinterpret_cast<uint64_t*>(top + 8) = 0;  // argv terminator
    img.stack_top = top;

    img.ok = true;
    return img;
}

void UnloadGuestImage(GuestImage& img) {
    if (img.mapping) munmap(img.mapping, img.mapping_size);
    if (img.stack_mapping) munmap(img.stack_mapping, img.stack_size);
    img = GuestImage{};
}

}  // namespace andro
