// Host tests for the AndroEmulator core. No Sony code, firmware, or game
// data: the guest image below is a synthetic ELF64 built byte-by-byte.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/boot_pipeline.h"
#include "core/elf_loader.h"
#include "core/guest_loader.h"
#include "core/hle_registry.h"
#include "core/hle_syscalls.h"
#include "core/pm4.h"
#include "core/x86_scan.h"

static int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

static void Put16(std::vector<uint8_t>& b, size_t off, uint16_t v) {
    b[off] = v & 0xFF; b[off + 1] = (v >> 8) & 0xFF;
}
static void Put32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[off + i] = (v >> (8 * i)) & 0xFF;
}
static void Put64(std::vector<uint8_t>& b, size_t off, uint64_t v) {
    for (int i = 0; i < 8; ++i) b[off + i] = (v >> (8 * i)) & 0xFF;
}

// Minimal decrypted-style eboot: one PT_LOAD (R+X) at 0x400000 holding
// headers+code, one PT_DYNAMIC naming libkernel + libScePad.
static std::vector<uint8_t> MakeSyntheticEboot() {
    const uint64_t base = 0x400000;
    std::vector<uint8_t> b(0x2000, 0);
    b[0] = 0x7f; b[1] = 'E'; b[2] = 'L'; b[3] = 'F';
    b[4] = 2; b[5] = 1; b[6] = 1;  // ELF64, LE, version
    Put16(b, 16, 2);               // ET_EXEC
    Put16(b, 18, 62);              // EM_X86_64
    Put32(b, 20, 1);
    const size_t code_off = 0x1000;
    Put64(b, 24, base + code_off); // entry
    Put64(b, 32, 64);              // phoff
    Put16(b, 52, 64);              // ehsize
    Put16(b, 54, 56);              // phentsize
    Put16(b, 56, 2);               // phnum

    // PH0: PT_LOAD R+X, whole file.
    size_t ph = 64;
    Put32(b, ph, 1); Put32(b, ph + 4, 5);
    Put64(b, ph + 8, 0); Put64(b, ph + 16, base); Put64(b, ph + 24, base);
    Put64(b, ph + 32, b.size()); Put64(b, ph + 40, b.size()); Put64(b, ph + 48, 0x1000);

    // Dynamic string table at 0x1800, dynamic entries at 0x1900.
    const size_t strtab = 0x1800, dyn = 0x1900;
    const char* strs = "\0libkernel.sprx\0libScePad.sprx\0";
    std::memcpy(&b[strtab], strs, 32);
    auto dynent = [&](int idx, int64_t tag, uint64_t val) {
        Put64(b, dyn + idx * 16, uint64_t(tag));
        Put64(b, dyn + idx * 16 + 8, val);
    };
    dynent(0, 5, base + strtab);   // DT_STRTAB
    dynent(1, 10, 32);             // DT_STRSZ
    dynent(2, 1, 1);               // DT_NEEDED libkernel.sprx
    dynent(3, 1, 16);              // DT_NEEDED libScePad.sprx
    dynent(4, 0, 0);               // DT_NULL

    // PH1: PT_DYNAMIC
    ph = 64 + 56;
    Put32(b, ph, 2); Put32(b, ph + 4, 4);
    Put64(b, ph + 8, dyn); Put64(b, ph + 16, base + dyn); Put64(b, ph + 24, base + dyn);
    Put64(b, ph + 32, 80); Put64(b, ph + 40, 80); Put64(b, ph + 48, 8);

    // Entry code: push rbp; mov rbp,rsp; lea rax,[rip+0]; call +0; xor eax,eax; ret
    const uint8_t code[] = {0x55, 0x48, 0x89, 0xE5, 0x48, 0x8D, 0x05, 0x00, 0x00,
                            0x00, 0x00, 0xE8, 0x00, 0x00, 0x00, 0x00, 0x31, 0xC0, 0xC3};
    std::memcpy(&b[code_off], code, sizeof(code));
    return b;
}

int main() {
    // --- ELF parsing ---
    const auto elf = andro::ParseElfBytes(MakeSyntheticEboot(), "synthetic-eboot");
    CHECK(elf.ok);
    CHECK(elf.is_x86_64);
    CHECK(elf.entry == 0x401000);
    CHECK(elf.needed_libraries.size() == 2);
    CHECK(elf.needed_libraries[0] == "libkernel.sprx");
    CHECK(elf.needed_libraries[1] == "libScePad.sprx");
    CHECK(elf.executable_bytes == 0x2000);
    CHECK(!elf.entry_code.empty());

    // Encrypted/signed container is rejected with a named reason.
    std::vector<uint8_t> self(128, 0);
    self[0] = 0x4F; self[1] = 0x15; self[2] = 0x3D; self[3] = 0x1D;  // SELF-ish magic
    const auto rejected = andro::ParseElfBytes(self, "retail.pkg");
    CHECK(!rejected.ok);
    CHECK(rejected.looks_encrypted_or_signed);

    // --- x86 scan of entry code ---
    const auto scan = andro::ScanX86(elf.entry_code.data(), elf.entry_code.size());
    CHECK(scan.instructions >= 6);
    CHECK(scan.calls == 1);
    CHECK(scan.returns == 1);
    CHECK(scan.rip_relative == 1);

    // Instruction lengths: syscall, VEX, mov imm64.
    const uint8_t syscall_insn[] = {0x0F, 0x05};
    CHECK(andro::X86InstructionLength(syscall_insn, 2) == 2);
    const auto sys_scan = andro::ScanX86(syscall_insn, 2);
    CHECK(sys_scan.syscalls == 1);
    const uint8_t vex[] = {0xC5, 0xF8, 0x77};  // vzeroupper
    CHECK(andro::X86InstructionLength(vex, 3) == 3);
    const uint8_t mov_imm64[] = {0x48, 0xB8, 1, 2, 3, 4, 5, 6, 7, 8};
    CHECK(andro::X86InstructionLength(mov_imm64, 10) == 10);

    // --- HLE registry ---
    CHECK(andro::FindHleLibrary("libkernel.sprx") != nullptr);
    CHECK(andro::FindHleLibrary("LIBSCEPAD") != nullptr);
    CHECK(andro::FindHleLibrary("libSceDoesNotExist") == nullptr);

    // --- Boot pipeline: synthetic image passes front-end stages, then
    // stops honestly at CPU translation (Phase 2). ---
    const auto boot = andro::AssessBoot(elf);
    CHECK(!boot.ready_to_execute);
    CHECK(boot.blocking_stage.find("Dynamic linking") != std::string::npos);
    CHECK(boot.stages[0].satisfied && boot.stages[1].satisfied && boot.stages[2].satisfied);

    // --- PM4 decode: NOP, DRAW_INDEX_AUTO (2 payload), EVENT_WRITE_EOP ---
    auto type3 = [](uint32_t opcode, uint32_t payload) {
        return (3u << 30) | ((payload - 1) << 16) | (opcode << 8);
    };
    const uint32_t pm4[] = {type3(0x10, 1), 0, type3(0x23, 2), 3, 0, type3(0x46, 5),
                            0, 0, 0, 0, 0, 0x80000000u /* type-2 filler */};
    const auto pm4r = andro::DecodePm4(pm4, sizeof(pm4) / sizeof(pm4[0]));
    CHECK(pm4r.ok);
    CHECK(pm4r.packets.size() == 4);
    CHECK(pm4r.draw_packets == 1);
    CHECK(pm4r.event_packets == 1);
    CHECK(pm4r.packets[1].name == "DRAW_INDEX_AUTO");

    // Truncated packet is an error, not a crash.
    const uint32_t bad[] = {type3(0x23, 10), 1, 2};
    CHECK(!andro::DecodePm4(bad, 3).ok);

    // JSON emitters produce non-empty, brace-balanced output.
    CHECK(andro::ElfInfoToJson(elf).front() == '{');
    CHECK(andro::BootReportToJson(boot).find("blocking_stage") != std::string::npos);
    CHECK(andro::HleRegistryToJson().find("libSceGnmDriver") != std::string::npos);
    CHECK(andro::Pm4ReportToJson(pm4r).find("DRAW_INDEX_AUTO") != std::string::npos);

    // --- Phase 2: Orbis syscall HLE dispatcher ---
    {
        andro::HleState hle;
        const char* msg = "hello guest\n";
        uint64_t args[6] = {1, reinterpret_cast<uint64_t>(msg), 12, 0, 0, 0};
        auto out = andro::DispatchOrbisSyscall(hle, 4, args);  // write
        CHECK(out.rax == 12 && hle.captured_stdout == "hello guest\n");
        uint64_t eargs[6] = {7, 0, 0, 0, 0, 0};
        out = andro::DispatchOrbisSyscall(hle, 1, eargs);       // exit(7)
        CHECK(out.exited && out.exit_code == 7);
        uint64_t uargs[6] = {0, 0, 0, 0, 0, 0};
        out = andro::DispatchOrbisSyscall(hle, 9999, uargs);    // unknown
        CHECK(int64_t(out.rax) == -38 && hle.enosys_count == 1);  // -ENOSYS
    }

    // --- Phase 2: guest loader maps PT_LOAD + stack ---
    {
        const auto img_bytes = MakeSyntheticEboot();
        const auto img_elf = andro::ParseElfBytes(img_bytes, "synthetic");
        auto img = andro::LoadGuestImage(img_elf, img_bytes);
        CHECK(img.ok);
        CHECK(img.entry > img.base && img.entry < img.base + img.span);
        CHECK(img.stack_top % 16 == 0);
        andro::UnloadGuestImage(img);
        CHECK(img.mapping == nullptr);
    }

    if (failures == 0) std::printf("all host tests passed\n");
    return failures ? 1 : 0;
}
