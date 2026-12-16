#include "x86_scan.h"

#include <cstdio>

#include "elf_loader.h"  // JsonEscape (declared there)

namespace andro {
namespace {

enum class Kind { Other, Call, Jump, Return, Syscall, Int3 };

struct Decoded {
    size_t length = 0;
    Kind kind = Kind::Other;
    bool rip_relative = false;
    uint8_t opcode = 0;
};

// Bytes consumed by ModRM (+SIB +displacement) starting at p; 0 if truncated.
size_t ModRmLength(const uint8_t* p, size_t avail, bool& rip_relative) {
    if (avail < 1) return 0;
    const uint8_t modrm = p[0];
    const int mod = modrm >> 6;
    const int rm = modrm & 7;
    size_t n = 1;
    if (mod == 3) return n;
    if (rm == 4) {  // SIB
        if (avail < 2) return 0;
        const uint8_t sib = p[1];
        n += 1;
        if (mod == 0 && (sib & 7) == 5) n += 4;  // disp32, no base
    } else if (mod == 0 && rm == 5) {
        rip_relative = true;
        n += 4;  // RIP + disp32
    }
    if (mod == 1) n += 1;
    if (mod == 2) n += 4;
    return n <= avail ? n : 0;
}

bool OneByteHasModRm(uint8_t op) {
    if (op <= 0x3B && (op & 7) <= 3 && ((op >> 3) & 7) <= 7 && (op & 0xC7) != 0xC7) {
        // 00-03,08-0B,...,38-3B arithmetic/logic r/m forms
        if ((op & 7) <= 3) return true;
    }
    switch (op) {
        case 0x63: case 0x69: case 0x6B:
        case 0x80: case 0x81: case 0x82: case 0x83:
        case 0x84: case 0x85: case 0x86: case 0x87:
        case 0x88: case 0x89: case 0x8A: case 0x8B: case 0x8C: case 0x8D: case 0x8E: case 0x8F:
        case 0xC0: case 0xC1: case 0xC4: case 0xC5: case 0xC6: case 0xC7:
        case 0xD0: case 0xD1: case 0xD2: case 0xD3:
        case 0xF6: case 0xF7: case 0xFE: case 0xFF:
            return true;
        default:
            return op >= 0xD8 && op <= 0xDF;  // x87
    }
}

Decoded DecodeOne(const uint8_t* p, size_t avail) {
    Decoded d;
    size_t i = 0;
    bool operand16 = false;
    // Legacy prefixes.
    while (i < avail) {
        const uint8_t b = p[i];
        if (b == 0x66) operand16 = true;
        if (b == 0xF0 || b == 0xF2 || b == 0xF3 || b == 0x2E || b == 0x36 || b == 0x3E ||
            b == 0x26 || b == 0x64 || b == 0x65 || b == 0x66 || b == 0x67) {
            ++i;
        } else {
            break;
        }
    }
    if (i >= avail) return d;
    bool rex_w = false;
    if (p[i] >= 0x40 && p[i] <= 0x4F) {  // REX
        rex_w = (p[i] & 8) != 0;
        ++i;
        if (i >= avail) return d;
    }
    const size_t imm_z = operand16 ? 2 : 4;  // imm16/32 by operand size

    // VEX (AVX) -- Zen 2 guest code uses it heavily. C4/C5 are only VEX
    // when the following byte has mod=11b; otherwise they are LES/LDS.
    if ((p[i] == 0xC4 || p[i] == 0xC5) && i + 1 < avail && (p[i + 1] >> 6) == 3) {
        const size_t vex_len = (p[i] == 0xC4) ? 3 : 2;
        if (i + vex_len >= avail) return d;
        const uint8_t vex_op = p[i + vex_len];
        d.opcode = vex_op;
        size_t n = i + vex_len + 1;
        if (vex_op != 0x77) {  // vzeroupper/vzeroall have no ModRM
            bool rip = false;
            const size_t m = ModRmLength(p + n, avail - n, rip);
            if (!m) return d;
            n += m;
            d.rip_relative = rip;
        }
        // imm8 forms: 0F3A map (m-mmmm=3), plus 0F-map shuffles/compares.
        const uint32_t map = (p[i] == 0xC4) ? (p[i + 1] & 0x1F) : 1;
        if (map == 3 || vex_op == 0x70 || vex_op == 0x71 || vex_op == 0x72 ||
            vex_op == 0x73 || vex_op == 0xC2 || vex_op == 0xC6)
            n += 1;
        if (n > avail) return d;
        d.length = n;
        return d;
    }

    const uint8_t op = p[i];
    d.opcode = op;
    ++i;

    if (op == 0x0F) {
        if (i >= avail) return d;
        const uint8_t op2 = p[i++];
        d.opcode = op2;
        if (op2 == 0x05) { d.kind = Kind::Syscall; d.length = i; return d; }
        if (op2 >= 0x80 && op2 <= 0x8F) {  // Jcc rel32
            d.kind = Kind::Jump;
            d.length = (i + 4 <= avail) ? i + 4 : 0;
            return d;
        }
        if (op2 == 0x38 || op2 == 0x3A) {
            if (i >= avail) return d;
            ++i;  // third opcode byte
            bool rip = false;
            const size_t m = ModRmLength(p + i, avail - i, rip);
            if (!m) return d;
            i += m;
            d.rip_relative = rip;
            if (op2 == 0x3A) i += 1;  // imm8
            d.length = i <= avail ? i : 0;
            return d;
        }
        // 0F opcodes without ModRM.
        if (op2 == 0x0B || op2 == 0x31 || op2 == 0xA2 || op2 == 0xAA ||
            (op2 >= 0xC8 && op2 <= 0xCF)) {
            d.length = i;
            return d;
        }
        bool rip = false;
        const size_t m = ModRmLength(p + i, avail - i, rip);
        if (!m) return d;
        i += m;
        d.rip_relative = rip;
        if (op2 == 0xBA || op2 == 0xC2 || op2 == 0x70 || op2 == 0x71 || op2 == 0x72 ||
            op2 == 0x73 || op2 == 0xA4 || op2 == 0xAC)
            i += 1;  // imm8
        d.length = i <= avail ? i : 0;
        return d;
    }

    // One-byte map.
    size_t imm = 0;
    if (op == 0xE8) { d.kind = Kind::Call; imm = 4; }
    else if (op == 0xE9) { d.kind = Kind::Jump; imm = 4; }
    else if (op == 0xEB || (op >= 0x70 && op <= 0x7F) || (op >= 0xE0 && op <= 0xE3)) {
        d.kind = Kind::Jump; imm = 1;
    } else if (op == 0xC3 || op == 0xCB) { d.kind = Kind::Return; }
    else if (op == 0xC2 || op == 0xCA) { d.kind = Kind::Return; imm = 2; }
    else if (op == 0xCC) { d.kind = Kind::Int3; }
    else if ((op & 7) == 4 && op <= 0x3C) imm = 1;              // AL,imm8
    else if ((op & 7) == 5 && op <= 0x3D) imm = imm_z;          // eAX,imm
    else if (op == 0x68) imm = imm_z;
    else if (op == 0x6A) imm = 1;
    else if (op >= 0xB0 && op <= 0xB7) imm = 1;
    else if (op >= 0xB8 && op <= 0xBF) imm = rex_w ? 8 : imm_z;
    else if (op == 0xA8) imm = 1;
    else if (op == 0xA9) imm = imm_z;
    else if (op >= 0xA0 && op <= 0xA3) imm = 8;                 // moffs64
    else if (op >= 0xE4 && op <= 0xE7) imm = 1;
    else if (op == 0xCD) imm = 1;                               // int imm8

    if (OneByteHasModRm(op)) {
        if (i >= avail) return d;
        const int reg = (p[i] >> 3) & 7;
        bool rip = false;
        const size_t m = ModRmLength(p + i, avail - i, rip);
        if (!m) return d;
        i += m;
        d.rip_relative = rip;
        if (op == 0xFF && (reg == 2 || reg == 3)) d.kind = Kind::Call;
        if (op == 0xFF && (reg == 4 || reg == 5)) d.kind = Kind::Jump;
        if (op == 0x80 || op == 0x82 || op == 0x83 || op == 0xC0 || op == 0xC1 ||
            op == 0x6B || op == 0xC6)
            imm = 1;
        else if (op == 0x81 || op == 0x69 || op == 0xC7)
            imm = imm_z;
        else if (op == 0xF6 && (reg == 0 || reg == 1))
            imm = 1;
        else if (op == 0xF7 && (reg == 0 || reg == 1))
            imm = imm_z;
    }
    i += imm;
    d.length = i <= avail ? i : 0;
    return d;
}

}  // namespace

size_t X86InstructionLength(const uint8_t* p, size_t avail) {
    return DecodeOne(p, avail).length;
}

X86ScanReport ScanX86(const uint8_t* p, size_t avail, size_t max_instructions) {
    X86ScanReport r;
    size_t i = 0;
    while (i < avail && r.instructions < max_instructions) {
        // Padding / alignment int3 sleds and zero fill end a useful scan.
        const Decoded d = DecodeOne(p + i, avail - i);
        if (d.length == 0) {
            r.stopped_on_unknown = true;
            r.unknown_offset = i;
            r.unknown_opcode = p[i];
            break;
        }
        ++r.instructions;
        if (d.rip_relative) ++r.rip_relative;
        switch (d.kind) {
            case Kind::Call: ++r.calls; break;
            case Kind::Jump: ++r.jumps; break;
            case Kind::Return: ++r.returns; break;
            case Kind::Syscall: ++r.syscalls; break;
            case Kind::Int3: ++r.int3s; break;
            case Kind::Other: break;
        }
        i += d.length;
    }
    r.bytes_scanned = i;
    return r;
}

std::string X86ScanToJson(const X86ScanReport& r) {
    std::string j = "{";
    j += "\"bytes_scanned\":" + std::to_string(r.bytes_scanned);
    j += ",\"instructions\":" + std::to_string(r.instructions);
    j += ",\"calls\":" + std::to_string(r.calls);
    j += ",\"jumps\":" + std::to_string(r.jumps);
    j += ",\"returns\":" + std::to_string(r.returns);
    j += ",\"syscalls\":" + std::to_string(r.syscalls);
    j += ",\"int3s\":" + std::to_string(r.int3s);
    j += ",\"rip_relative\":" + std::to_string(r.rip_relative);
    j += ",\"stopped_on_unknown\":";
    j += r.stopped_on_unknown ? "true" : "false";
    if (r.stopped_on_unknown) {
        j += ",\"unknown_offset\":" + std::to_string(r.unknown_offset);
        char buf[40];
        std::snprintf(buf, sizeof(buf), ",\"unknown_opcode\":\"0x%02x\"", r.unknown_opcode);
        j += buf;
    }
    j += "}";
    return j;
}

}  // namespace andro
