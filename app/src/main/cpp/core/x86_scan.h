#pragma once
// x86-64 instruction-length scanner: the front-end of the CPU layer.
//
// Whether guest code runs through FEXCore or a custom tiered JIT
// (iced-x86-style decode -> IR -> ARM64), the first job is walking guest
// code safely: instruction boundaries, branch/call/syscall sites, and
// basic-block shape. This scanner implements length decoding for the
// common integer/SSE opcode space (prefixes, REX, ModRM/SIB, immediates,
// 0F / 0F38 / 0F3A escapes, VEX 2/3-byte). Unknown opcodes stop the scan
// with a named offset instead of guessing -- a JIT must never desync.
#include <cstddef>
#include <cstdint>
#include <string>

namespace andro {

struct X86ScanReport {
    size_t bytes_scanned = 0;
    size_t instructions = 0;
    size_t calls = 0;
    size_t jumps = 0;          // direct + conditional
    size_t returns = 0;
    size_t syscalls = 0;       // 0F 05 -- Orbis syscall gate
    size_t int3s = 0;
    size_t rip_relative = 0;   // ModRM mod=00 r/m=101
    bool stopped_on_unknown = false;
    size_t unknown_offset = 0;
    uint8_t unknown_opcode = 0;
};

// Length of one instruction at p (avail bytes), or 0 if undecodable/truncated.
size_t X86InstructionLength(const uint8_t* p, size_t avail);
X86ScanReport ScanX86(const uint8_t* p, size_t avail, size_t max_instructions = 100000);
std::string X86ScanToJson(const X86ScanReport& r);

}  // namespace andro
