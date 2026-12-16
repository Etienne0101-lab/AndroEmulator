# AndroEmulator

A PS5 translation layer for Android — HLE system libraries, x86-64 → ARM64
CPU translation, and RDNA2/PM4 → Vulkan 1.3 graphics, with no Linux
container and no Sony firmware.

> **Status: v0.1.0 foundation.** The loader front-end, HLE registry, PM4
> decoder, x86-64 scanner, device probe, and Android host are real and
> tested. **No game runs yet**: CPU execution (Phase 2, FEXCore
> integration) and GPU submission (Phase 3) are the next steps, and the
> app's boot report says exactly where any given title stops. Anyone
> claiming a finished PS5 emulator for Android today is selling something.

## Why this architecture

The PS5 is an AMD Zen 2 (x86-64) + RDNA 2 machine running Orbis OS
(FreeBSD-derived). Android phones are ARM64. Full-system hardware
emulation is a dead end for efficiency, so — like KytyPS5, SharpEmu, and
LSX4 — AndroEmulator is a **high-level emulation (HLE) translation
layer**:

| Layer | AndroEmulator plan | Status in v0.1.0 |
|---|---|---|
| App host & UI | Android, Kotlin, no container, no JNI-heavy UI | ✅ live |
| Guest loader | Decrypted ELF64 (`eboot.bin`/`.sprx`) parser | ✅ live, host-tested |
| CPU execution | FEXCore x86-64 → ARM64 JIT (custom tiered JIT as research track) | 🔶 x86 scanner front-end live; FEXCore integration is Phase 2 |
| OS / kernel HLE | Re-implemented `libkernel`, `libSce*` surfaces | 🔶 registry + maturity tracking live; implementations stubbed |
| GPU & shaders | PM4 decode → Vulkan 1.3, RDNA2 → SPIR-V recompiler, async shader cache | 🔶 PM4 decoder live, host-tested; Vulkan backend Phase 3 |
| Custom GPU drivers | Mesa Turnip (Adreno) / PanVK (Mali) `.so` loading | 🔶 driver validation live; loading Phase 3 |
| Audio | Direct AAudio thunk | 🔶 AAudio probe live; stream path Phase 3 |
| Input / display | GameController + touch overlay, `ANativeWindow` swapchain | ⏳ Phase 3 |

Target device: **Android 12+, arm64-v8a, Vulkan 1.3 GPU, 12 GB+ RAM
recommended** (Snapdragon/Adreno with Turnip is the reference path).

## What v0.1.0 actually does

- **Device probe** — SoC, RAM, cores, real Vulkan loader version, AAudio
  availability, read from the device at runtime.
- **Title inspection** — pick a decrypted `eboot.bin`; the native core
  parses the ELF64 image (program headers, `DT_NEEDED`, entry point),
  scans entry code with the x86-64 instruction-length decoder
  (calls/jumps/RIP-relative/syscall sites), checks HLE coverage of every
  needed guest library, and prints a stage-by-stage **boot pipeline
  report** naming the first blocking stage.
- **Driver validation** — checks a user-supplied Turnip/PanVK `.so` is an
  AArch64 ELF before any future loading path touches it.
- **Library** — inspected titles persist with their blocking stage.
- **Encrypted retail packages are rejected by design.** Only decrypted
  binaries dumped from your own console are accepted; see
  [docs/LEGAL.md](docs/LEGAL.md).

## Build

CI builds everything (`.github/workflows/android.yml`): host core tests,
then a debug APK (`arm64-v8a`) uploaded as the `androemulator-debug-apk`
artifact.

Locally, with Android SDK 35 + NDK 27 + CMake 3.22:

```sh
gradle assembleDebug          # APK: app/build/outputs/apk/debug/
# Native core host tests (no Android needed):
cmake -S app/src/main/cpp -B build-host && cmake --build build-host
./build-host/host_tests
# Synthetic test ELF (no Sony code) for the inspector:
python3 tools/make_test_elf.py /tmp/eboot.bin
```

## Layout

```
app/src/main/java/com/androemulator/app/   Kotlin host shell (framework views, no AndroidX)
app/src/main/cpp/core/                     platform-independent C++20 core
  elf_loader.*      ELF64 parser (headers, PT_DYNAMIC, entry window)
  hle_registry.*    guest libSce* -> host backend registry + maturity
  pm4.*             AMD PM4 command-buffer decoder
  x86_scan.*        x86-64 instruction-length scanner (JIT front-end)
  boot_pipeline.*   stage-by-stage boot assessment
app/src/main/cpp/jni_bridge.cpp            JNI + Vulkan/AAudio/driver probes
tests/host_tests.cpp                       host test suite (synthetic ELF)
tools/make_test_elf.py                     synthetic eboot.bin generator
docs/                                      architecture, roadmap, upstream, legal
```

## Upstream projects this builds on (conceptually, for now)

KytyPS5, SharpEmu, sharpdroid, LSX4, ARMSX5, CapyPS5, FEX-Emu, Mesa
(Turnip/PanVK). No upstream code is vendored in v0.1.0; integration
choices, licenses, and pinning policy are in
[docs/UPSTREAM.md](docs/UPSTREAM.md).

## License

MIT for the original code in this repository (see [LICENSE](LICENSE)).
Integrating GPL-2.0 upstream code (KytyPS5/SharpEmu class) in a later
phase will relicense the combined work accordingly — that decision is
recorded in docs/UPSTREAM.md before any such code lands.

Not affiliated with Sony Interactive Entertainment. PlayStation and PS5
are trademarks of Sony Interactive Entertainment Inc.
