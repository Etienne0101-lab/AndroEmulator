#include "elf_loader.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace andro {
namespace {

uint16_t Rd16(const uint8_t* p) { return uint16_t(p[0]) | (uint16_t(p[1]) << 8); }
uint32_t Rd32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
           (uint32_t(p[3]) << 24);
}
uint64_t Rd64(const uint8_t* p) { return uint64_t(Rd32(p)) | (uint64_t(Rd32(p + 4)) << 32); }

constexpr uint32_t PT_LOAD = 1, PT_DYNAMIC = 2, PT_INTERP = 3;
constexpr int64_t DT_NULL = 0, DT_NEEDED = 1, DT_STRSZ = 10, DT_STRTAB = 5, DT_SONAME = 14;
constexpr uint32_t PF_X = 1;

std::string ReadCString(const std::vector<uint8_t>& b, uint64_t off) {
    if (off >= b.size()) return {};
    const char* s = reinterpret_cast<const char*>(b.data() + off);
    size_t max = b.size() - size_t(off);
    size_t n = 0;
    while (n < max && s[n] != '\0') ++n;
    return std::string(s, n);
}

// Translate a guest virtual address to a file offset via PT_LOAD segments.
bool VaddrToOffset(const ElfInfo& info, uint64_t vaddr, uint64_t& offset) {
    for (const auto& seg : info.segments) {
        if (seg.type != PT_LOAD) continue;
        if (vaddr >= seg.vaddr && vaddr < seg.vaddr + seg.filesz) {
            offset = seg.offset + (vaddr - seg.vaddr);
            return true;
        }
    }
    return false;
}

}  // namespace

std::string JsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += c;
                }
        }
    }
    return out;
}

ElfInfo ParseElfBytes(const std::vector<uint8_t>& b, const std::string& label) {
    ElfInfo info;
    info.path = label;
    info.file_size = b.size();

    if (b.size() < 64) {
        info.error = "file too small to be an ELF64 image";
        return info;
    }
    // Sony SELF containers start with a different magic; encrypted retail
    // packages are out of scope by design (see docs/LEGAL.md).
    if (!(b[0] == 0x7f && b[1] == 'E' && b[2] == 'L' && b[3] == 'F')) {
        info.looks_encrypted_or_signed = true;
        info.error =
            "not a decrypted ELF (no ELF magic) -- encrypted/signed retail "
            "packages and SELF containers cannot be loaded; supply a decrypted "
            "eboot.bin dumped from your own console";
        return info;
    }
    info.is_64bit = (b[4] == 2);
    info.little_endian = (b[5] == 1);
    if (!info.is_64bit || !info.little_endian) {
        info.error = "only little-endian ELF64 guest binaries are supported";
        return info;
    }

    info.type = Rd16(&b[16]);
    info.machine = Rd16(&b[18]);
    info.is_x86_64 = (info.machine == 62);  // EM_X86_64
    info.entry = Rd64(&b[24]);
    const uint64_t phoff = Rd64(&b[32]);
    const uint16_t phentsize = Rd16(&b[54]);
    const uint16_t phnum = Rd16(&b[56]);

    if (phentsize < 56 || phoff + uint64_t(phnum) * phentsize > b.size()) {
        info.error = "program header table is truncated or malformed";
        return info;
    }

    uint64_t dyn_off = 0, dyn_size = 0;
    uint64_t min_vaddr = UINT64_MAX, max_vaddr = 0;
    for (uint16_t i = 0; i < phnum; ++i) {
        const uint8_t* ph = &b[size_t(phoff) + size_t(i) * phentsize];
        Segment seg;
        seg.type = Rd32(ph);
        seg.flags = Rd32(ph + 4);
        seg.offset = Rd64(ph + 8);
        seg.vaddr = Rd64(ph + 16);
        seg.filesz = Rd64(ph + 32);
        seg.memsz = Rd64(ph + 40);
        seg.align = Rd64(ph + 48);
        info.segments.push_back(seg);

        if (seg.type == PT_LOAD) {
            min_vaddr = std::min(min_vaddr, seg.vaddr);
            max_vaddr = std::max(max_vaddr, seg.vaddr + seg.memsz);
            if (seg.flags & PF_X) info.executable_bytes += seg.filesz;
        } else if (seg.type == PT_DYNAMIC) {
            dyn_off = seg.offset;
            dyn_size = seg.filesz;
        } else if (seg.type == PT_INTERP) {
            info.interp = ReadCString(b, seg.offset);
        }
    }
    if (min_vaddr != UINT64_MAX) info.load_span_bytes = max_vaddr - min_vaddr;

    // PT_DYNAMIC: collect DT_NEEDED / DT_SONAME via DT_STRTAB.
    if (dyn_off && dyn_off + dyn_size <= b.size()) {
        uint64_t strtab_vaddr = 0;
        std::vector<uint64_t> needed_offsets;
        uint64_t soname_offset = UINT64_MAX;
        for (uint64_t off = dyn_off; off + 16 <= dyn_off + dyn_size; off += 16) {
            const int64_t tag = static_cast<int64_t>(Rd64(&b[size_t(off)]));
            const uint64_t val = Rd64(&b[size_t(off) + 8]);
            if (tag == DT_NULL) break;
            if (tag == DT_NEEDED) needed_offsets.push_back(val);
            if (tag == DT_SONAME) soname_offset = val;
            if (tag == DT_STRTAB) strtab_vaddr = val;
            (void)DT_STRSZ;
        }
        uint64_t strtab_off = 0;
        if (strtab_vaddr && VaddrToOffset(info, strtab_vaddr, strtab_off)) {
            for (uint64_t no : needed_offsets) {
                std::string name = ReadCString(b, strtab_off + no);
                if (!name.empty()) info.needed_libraries.push_back(name);
            }
            if (soname_offset != UINT64_MAX) info.soname = ReadCString(b, strtab_off + soname_offset);
        }
    }

    // Entry-point code window for the x86 scanner / JIT front-end.
    uint64_t entry_off = 0;
    if (info.entry && VaddrToOffset(info, info.entry, entry_off) && entry_off < b.size()) {
        const size_t avail = b.size() - size_t(entry_off);
        const size_t take = std::min<size_t>(avail, 4096);
        info.entry_code.assign(b.begin() + size_t(entry_off), b.begin() + size_t(entry_off) + take);
    }

    info.ok = true;
    return info;
}

ElfInfo ParseElfFile(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        ElfInfo info;
        info.path = path;
        info.error = "cannot open file";
        return info;
    }
    std::vector<uint8_t> bytes;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) bytes.insert(bytes.end(), buf, buf + n);
    std::fclose(f);
    return ParseElfBytes(bytes, path);
}

std::string ElfInfoToJson(const ElfInfo& info) {
    std::string j = "{";
    auto add = [&](const std::string& s) { if (j.size() > 1) j += ","; j += s; };
    add(std::string("\"ok\":") + (info.ok ? "true" : "false"));
    if (!info.error.empty()) add("\"error\":\"" + JsonEscape(info.error) + "\"");
    add("\"path\":\"" + JsonEscape(info.path) + "\"");
    add("\"file_size\":" + std::to_string(info.file_size));
    add("\"machine\":" + std::to_string(info.machine));
    add(std::string("\"is_x86_64\":") + (info.is_x86_64 ? "true" : "false"));
    add("\"type\":" + std::to_string(info.type));
    char hex[32];
    std::snprintf(hex, sizeof(hex), "\"entry\":\"0x%llx\"", (unsigned long long)info.entry);
    add(hex);
    add("\"segments\":" + std::to_string(info.segments.size()));
    add("\"load_span_bytes\":" + std::to_string(info.load_span_bytes));
    add("\"executable_bytes\":" + std::to_string(info.executable_bytes));
    if (!info.soname.empty()) add("\"soname\":\"" + JsonEscape(info.soname) + "\"");
    if (!info.interp.empty()) add("\"interp\":\"" + JsonEscape(info.interp) + "\"");
    std::string needed = "\"needed_libraries\":[";
    for (size_t i = 0; i < info.needed_libraries.size(); ++i) {
        if (i) needed += ",";
        needed += "\"" + JsonEscape(info.needed_libraries[i]) + "\"";
    }
    needed += "]";
    add(needed);
    j += "}";
    return j;
}

}  // namespace andro
