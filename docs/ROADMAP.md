# Roadmap

Each phase has a kill/accept criterion: a claim counts only when it is
demonstrated on a real arm64 device (or, for the core, in host tests),
not when code compiles.

## Phase 1 — Foundation ✅ (v0.1.0)

- Android host shell, device probe (Vulkan/AAudio/RAM), SAF title picker
- ELF64 loader front-end, HLE registry, PM4 decoder, x86-64 scanner,
  boot-pipeline assessment — all host-tested in CI
- Custom driver `.so` validation; persisted library
- **Accept:** CI green (host tests + debug APK), synthetic ELF inspects
  end-to-end, encrypted container rejected with a named reason

## Phase 2 — CPU execution 🔶 (v0.2.0, in progress)

- ✅ FEXCore integrated at a pinned commit via `tools/fetch_fex.sh` +
  `third_party/fex-android.patch` (Android system name, core-only
  build: no Linux frontend/thunks/telemetry); guest `PT_LOAD` mapping
  + guest stack in `guest_loader.*`
- ✅ `libkernel` HLE syscall dispatcher minimum: exit/read/write/close,
  ids, ioctl(ENOTTY), mmap/munmap/mprotect (anonymous), clock_gettime,
  nanosleep, sched_yield; unknown syscalls return ENOSYS and are
  counted, never faked
- ✅ Homebrew test ELF (hand-assembled, no Sony code) executes through
  FEXCore: checked sum, guest `write` captured, exit 0 — verified in
  CI under the VIXL simulator; same code linked into the Android APK
  with an in-app run button
- ⏳ Remaining for Phase 2 accept: on-device execution confirmation,
  threads/mutexes/file I/O over a sandboxed guest filesystem, dynamic
  linking (`DT_NEEDED` → HLE libraries) for real titles, AVX/SVE256
  enablement
- **Accept:** synthetic + homebrew ELF executes on device; syscall log
  shows no unhandled gate on the test path. Research track in parallel:
  custom tiered JIT (iced-x86-style decode → IR) evaluated against
  FEXCore on the same test binaries — keep whichever wins on
  correctness first, speed second

## Phase 3 — Graphics, audio, input

- Vulkan 1.3 backend: instance/device/swapchain on `ANativeWindow`,
  Turnip/PanVK custom-driver loading
- PM4 → Vulkan state translation; RDNA2 → SPIR-V shader recompiler
  (evaluate KytyPS5/SharpEmu shader code under GPL terms vs. clean-room)
- `libSceVideoOut`, `libScePad` (GameController + touch overlay),
  `libSceAudioOut` (AAudio stream)
- **Accept:** a homebrew graphics test renders a triangle/framebuffer
  flip on device at vsync; PM4 accounting matches submitted packets

## Phase 4 — Title bring-up

- Per-title profiles, shader cache pre-warm, compatibility list with
  honest states (nothing / boots / menus / in-game / playable)
- Lightweight/indie titles first — that is where every current PS5
  project actually is; AAA claims require AAA evidence
- **Accept:** first commercial title (user-dumped, decrypted) reaches
  gameplay on a named device with frame-rate and thermal notes

## Non-goals

- Encrypted retail `.pkg`/SELF decryption, firmware booting, PSN
  online services, anti-cheat circumvention, bundled games/keys.
  See docs/LEGAL.md.
