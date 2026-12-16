#!/usr/bin/env python3
"""Generate a synthetic decrypted-style ELF64 'eboot.bin' for testing.

Contains no Sony code: a minimal x86-64 ELF with one PT_LOAD segment, a
PT_DYNAMIC naming libkernel/libScePad, and a trivial entry stub. Use it
to exercise the AndroEmulator inspector without any copyrighted assets.

Usage: python3 tools/make_test_elf.py [output-path]
"""
import struct
import sys

BASE = 0x400000
CODE_OFF = 0x1000
STRTAB = 0x1800
DYN = 0x1900
SIZE = 0x2000


def main() -> int:
    out = sys.argv[1] if len(sys.argv) > 1 else "eboot.bin"
    b = bytearray(SIZE)
    b[0:4] = b"\x7fELF"
    b[4] = 2  # ELF64
    b[5] = 1  # little-endian
    b[6] = 1  # version
    struct.pack_into("<HHI", b, 16, 2, 62, 1)          # ET_EXEC, EM_X86_64
    struct.pack_into("<Q", b, 24, BASE + CODE_OFF)     # entry
    struct.pack_into("<Q", b, 32, 64)                  # phoff
    struct.pack_into("<HHHH", b, 52, 64, 56, 2, 0)     # ehsize, phentsize, phnum

    def phdr(idx, p_type, flags, off, vaddr, filesz, memsz, align):
        struct.pack_into("<IIQQQQQQ", b, 64 + idx * 56,
                         p_type, flags, off, vaddr, vaddr, filesz, memsz, align)

    phdr(0, 1, 5, 0, BASE, SIZE, SIZE, 0x1000)         # PT_LOAD R+X
    phdr(1, 2, 4, DYN, BASE + DYN, 80, 80, 8)          # PT_DYNAMIC

    strs = b"\0libkernel.sprx\0libScePad.sprx\0"
    b[STRTAB:STRTAB + len(strs)] = strs
    for i, (tag, val) in enumerate([(5, BASE + STRTAB), (10, len(strs)),
                                    (1, 1), (1, 16), (0, 0)]):
        struct.pack_into("<qQ", b, DYN + i * 16, tag, val)

    # push rbp; mov rbp,rsp; lea rax,[rip+0]; call +0; xor eax,eax; ret
    code = bytes([0x55, 0x48, 0x89, 0xE5, 0x48, 0x8D, 0x05, 0, 0, 0, 0,
                  0xE8, 0, 0, 0, 0, 0x31, 0xC0, 0xC3])
    b[CODE_OFF:CODE_OFF + len(code)] = code

    with open(out, "wb") as f:
        f.write(b)
    print(f"wrote {out} ({SIZE} bytes, synthetic ELF64 x86-64)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
