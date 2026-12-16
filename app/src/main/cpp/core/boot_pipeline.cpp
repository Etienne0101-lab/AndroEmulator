#include "boot_pipeline.h"

#include "hle_registry.h"
#include "x86_scan.h"

namespace andro {

BootReport AssessBoot(const ElfInfo& elf) {
    BootReport r;

    r.stages.push_back({"Decrypted ELF64 image", elf.ok,
                        elf.ok ? "ELF64 parsed, " + std::to_string(elf.segments.size()) +
                                     " program headers"
                               : elf.error});

    r.stages.push_back({"x86-64 guest architecture", elf.ok && elf.is_x86_64,
                        elf.is_x86_64 ? "EM_X86_64 (Zen 2 guest)"
                                      : "machine " + std::to_string(elf.machine) +
                                            " is not x86-64"});

    // HLE coverage of DT_NEEDED.
    std::string missing;
    size_t covered = 0;
    for (const auto& name : elf.needed_libraries) {
        const HleLibrary* lib = FindHleLibrary(name);
        if (lib && lib->status != HleStatus::Missing) {
            ++covered;
        } else {
            if (!missing.empty()) missing += ", ";
            missing += name;
        }
    }
    const bool hle_ok = elf.ok && missing.empty();
    r.stages.push_back({"HLE system libraries", hle_ok,
                        elf.needed_libraries.empty()
                            ? "no DT_NEEDED entries (static/homebrew-style image)"
                            : std::to_string(covered) + "/" +
                                  std::to_string(elf.needed_libraries.size()) +
                                  " guest libraries recognised" +
                                  (missing.empty() ? "" : "; blocking: " + missing)});

    // Entry code must scan cleanly for the JIT front-end.
    bool scan_ok = false;
    std::string scan_detail = "no entry-point code window";
    if (!elf.entry_code.empty()) {
        const X86ScanReport scan = ScanX86(elf.entry_code.data(), elf.entry_code.size());
        scan_ok = scan.instructions > 0 && !scan.stopped_on_unknown;
        scan_detail = std::to_string(scan.instructions) + " instructions scanned, " +
                      std::to_string(scan.calls) + " calls, " +
                      std::to_string(scan.rip_relative) + " RIP-relative" +
                      (scan.stopped_on_unknown
                           ? "; stopped at unknown opcode offset " +
                                 std::to_string(scan.unknown_offset)
                           : "");
    }
    r.stages.push_back({"Entry code scan (JIT front-end)", scan_ok, scan_detail});

    // Phase 2: FEXCore executes guest x86-64 with the libkernel HLE
    // syscall surface; proven on the homebrew test ELF in CI (VIXL
    // simulator) and runnable on-device from the app's homebrew button.
    r.stages.push_back({"CPU translation (FEXCore)", true,
                        "FEXCore pinned + Android patch; homebrew ELF executes "
                        "via Orbis syscall HLE (write/exit verified in CI)"});
    // Commercial titles import .sprx system libraries; resolving those
    // imports against HLE implementations is the next integration stage.
    r.stages.push_back({"Dynamic linking (DT_NEEDED -> HLE libraries)",
                        elf.needed_libraries.empty(),
                        elf.needed_libraries.empty()
                            ? "no imported system libraries (homebrew-class)"
                            : std::to_string(elf.needed_libraries.size()) +
                                  " imported libraries not yet resolvable to HLE"});
    r.stages.push_back({"GPU translation (PM4/RDNA2 -> Vulkan 1.3)", false,
                        "Phase 3: PM4 decoder exists; Vulkan submission + RDNA2 "
                        "shader recompiler not yet integrated"});
    r.stages.push_back({"Audio / input / display", false,
                        "Phase 3: AAudio + ANativeWindow + pad HLE surfaces are "
                        "registered as stubs, not yet implemented"});

    for (const auto& s : r.stages) {
        if (!s.satisfied) {
            r.blocking_stage = s.name;
            break;
        }
    }
    r.ready_to_execute = r.blocking_stage.empty();
    return r;
}

std::string BootReportToJson(const BootReport& r) {
    std::string j = "{\"ready_to_execute\":";
    j += r.ready_to_execute ? "true" : "false";
    j += ",\"blocking_stage\":\"" + JsonEscape(r.blocking_stage) + "\"";
    j += ",\"stages\":[";
    bool first = true;
    for (const auto& s : r.stages) {
        if (!first) j += ",";
        first = false;
        j += "{\"name\":\"" + JsonEscape(s.name) + "\",\"satisfied\":";
        j += s.satisfied ? "true" : "false";
        j += ",\"detail\":\"" + JsonEscape(s.detail) + "\"}";
    }
    j += "]}";
    return j;
}

}  // namespace andro
