#pragma once
// AndroEmulator core: ELF64 loader front-end for decrypted PS5/PS4 binaries.
//
// This parses (does not execute) an eboot.bin / .sprx style ELF64 image:
// header, program headers, PT_DYNAMIC entries (DT_NEEDED etc.), and the
// entry-point code window. It is the first stage of the boot pipeline and
// the input contract for the CPU translation layer (FEXCore / tiered JIT).
#include <cstdint>
#include <string>
#include <vector>

namespace andro {

struct Segment {
    uint32_t type = 0;        // PT_*
    uint32_t flags = 0;       // PF_R/W/X
    uint64_t offset = 0;
    uint64_t vaddr = 0;
    uint64_t filesz = 0;
    uint64_t memsz = 0;
    uint64_t align = 0;
};

struct ElfInfo {
    bool ok = false;
    std::string error;
    std::string path;
    uint64_t file_size = 0;

    uint16_t type = 0;        // ET_EXEC / ET_DYN
    uint16_t machine = 0;     // EM_X86_64 = 62
    uint64_t entry = 0;
    bool is_64bit = false;
    bool little_endian = false;
    bool is_x86_64 = false;
    bool looks_encrypted_or_signed = false;  // SELF / non-ELF container magic

    std::vector<Segment> segments;
    std::vector<std::string> needed_libraries;  // DT_NEEDED
    std::string soname;                          // DT_SONAME
    std::string interp;                          // PT_INTERP
    uint64_t load_span_bytes = 0;                // max(vaddr+memsz)-min(vaddr) over PT_LOAD
    uint64_t executable_bytes = 0;               // sum of PF_X PT_LOAD filesz
    std::vector<uint8_t> entry_code;             // up to 4 KiB at entry point
};

// Parse an ELF64 file from disk. Never throws; failures land in ElfInfo::error.
ElfInfo ParseElfFile(const std::string& path);
// Parse from memory (used by host tests and the synthetic test ELF).
ElfInfo ParseElfBytes(const std::vector<uint8_t>& bytes, const std::string& label);

std::string ElfInfoToJson(const ElfInfo& info);
std::string JsonEscape(const std::string& s);

}  // namespace andro
