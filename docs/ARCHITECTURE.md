# Architecture

AndroEmulator is a userspace HLE translation layer. The guest process
never boots Orbis OS; its system-library imports are satisfied by host
implementations, its x86-64 code is translated to ARM64, and its PM4
command buffers are translated to Vulkan.

```
┌──────────────────────────────────────────────────────────────┐
│ Android host (Kotlin, framework views)                       │
│  library · device probe · driver picker · boot report        │
├──────────────────────────────────────────────────────────────┤
│ JNI bridge + platform probes (Vulkan loader, AAudio, .so)    │
├──────────────────────────────────────────────────────────────┤
│ Native core (C++20, platform-independent, host-tested)       │
│  elf_loader   ELF64 parse: PT_LOAD/PT_DYNAMIC/DT_NEEDED      │
│  hle_registry libkernel/libSce* → host backend + maturity    │
│  x86_scan     instruction-length decode, block/call/syscall  │
│               site discovery (JIT front-end)                 │
│  pm4          AMD PM4 packet decode + classification         │
│  boot_pipeline stage assessment, first blocking stage        │
├──────────────────────────────────────────────────────────────┤
│ Phase 2: FEXCore (x86-64 → ARM64 JIT, syscall/lib thunking)  │
│ Phase 3: Vulkan 1.3 backend, RDNA2 → SPIR-V, Turnip/PanVK,   │
│          AAudio streams, ANativeWindow swapchain, pad input  │
└──────────────────────────────────────────────────────────────┘
```

## Design rules

1. **No fake success.** Every stage reports satisfied only when code in
   this repo does the work. Stubs are labelled stubs in the HLE registry
   and in the UI.
2. **Decrypted binaries only.** The loader rejects non-ELF containers
   (SELF/encrypted retail packages) with a named reason. No keys, no
   firmware, no decryption path — ever (docs/LEGAL.md).
3. **No container.** No Termux/proot/Linux desktop layer. Guest code
   runs in-process under the translation layer; graphics go straight to
   `ANativeWindow` + Vulkan, audio straight to AAudio. This is the
   sharpdroid/LSX4 lesson: container overhead is battery and latency.
4. **Host-testable core.** Everything that can be platform-independent
   is, and runs in CI on x86-64 Linux with a synthetic guest ELF. The
   Android shell stays thin.
5. **Scanner never desyncs.** The x86 decoder stops at an unknown
   opcode with a named offset instead of guessing a length. A JIT built
   on a desynced decode is worse than no JIT.
6. **Custom drivers are validated before loading.** A Turnip/PanVK
   `.so` must parse as an AArch64 ELF shared object first; stock OEM
   Vulkan drivers are the fallback, not the plan.

## Guest memory model (Phase 2 design)

- Reserve a guest virtual address window with `mmap(MAP_NORESERVE)`;
  map `PT_LOAD` segments at their guest vaddrs (relocated by a fixed
  base for `ET_DYN`), honouring `PF_R/W/X` via `mprotect` after load.
- FEXCore owns code translation and its block cache; HLE entry points
  are registered as thunk targets so guest calls into `libSce*` land in
  host C++ without a syscall round-trip where possible.
- Orbis syscall gate (`syscall` instruction) is trapped by the CPU
  layer and dispatched to the `libkernel` HLE surface; unknown syscalls
  log number + return `-ENOSYS`, never crash silently.

## Graphics model (Phase 3 design)

- `libSceGnmDriver`/`libSceAgc` HLE receives PM4 streams; `pm4.cpp`
  already decodes and classifies them (draw/dispatch/event accounting).
- Register state (context/SH/uconfig) is shadowed host-side and flushed
  to Vulkan pipeline state on draw; RDNA2 shader binaries are
  recompiled to SPIR-V with an on-disk async cache keyed by shader hash.
- Flip/display via `libSceVideoOut` HLE onto a Vulkan swapchain on the
  activity's `ANativeWindow`.

## Efficiency targets

- Android 12+, arm64-v8a only; 12 GB+ RAM recommended.
- No per-frame JNI crossings: the render loop lives entirely native.
- Shader compilation off the critical path (async cache + pre-warm from
  title profile).
- Thermal honesty: sustained clocks on phones throttle; frame pacing
  and resolution scaling are user controls, not hidden magic.
