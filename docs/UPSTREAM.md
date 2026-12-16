# Upstream stack & integration policy

Verified 15 Dec 2026 against GitHub. **No upstream code is vendored in
v0.1.0** — this file records what exists, what we plan to integrate, and
the license consequence of each choice, so integration is a decision,
not an accident.

| Project | What it is | Role for AndroEmulator |
|---|---|---|
| [KytyPS5](https://github.com/KytyPS5/KytyPS5) | C++ PS5 translation layer, Windows/Linux/macOS (GPL-2.0) | Reference HLE + RDNA2 shader design; possible Phase 3 code reuse under GPL |
| [SharpEmu](https://github.com/sharpemu/sharpemu) | C# PS5 emulator, Windows/Linux (GPL-2.0) | Reference HLE coverage/compat data |
| [sharpdroid](https://github.com/mircowuffwuff/sharpdroid) | Android host running SharpEmu's x64 Linux build via FEXCore, Vulkan/AAudio thunking | Proof the no-container Android host + FEXCore route works; host-layer reference |
| [CapyPS5](https://github.com/Ghael-V/CapyPS5) | Android alpha built on KytyPS5 + FEX | Closest existing Android-native attempt; evaluate before duplicating |
| [LSX4](https://github.com/lpfoj/lsx4) | Android/iOS PS4/PS5 emulator, custom x86-64 → AArch64 tiered JIT | Research track for a custom JIT vs. FEXCore |
| [ARMSX5](https://github.com/aarvsn/ARMSX5) | Native Android (Kotlin + C++) research project, PM4/RDNA2 classification | Prior art for native Android structure |
| [FEX-Emu / FEXCore](https://github.com/FEX-Emu/FEX) | Userspace x86-64 → ARM64 dynamic recompiler (MIT) | **Phase 2 CPU engine** — vendored as pinned submodule |
| Mesa Turnip / PanVK | Open Vulkan drivers for Adreno / Mali | Custom-driver loading path (Phase 3); user-supplied `.so`, validated before load |
| Box64 | x86-64 userspace emulator with library wrapping | Fallback only; typically needs a proot/chroot layer we are avoiding |

## Integration rules

1. **Pin everything.** Submodules/vendor drops record exact commit
   hashes; no floating `main` dependencies in a release build.
2. **License before code.** FEXCore (MIT) and Mesa (MIT) are compatible
   with this repo's MIT license. KytyPS5/SharpEmu-class code is
   GPL-2.0: if any of it is integrated, the combined work is
   relicensed GPL-2.0-or-later in the same commit, with attribution —
   never silently.
3. **No copied HLE tables without provenance.** Guest library/function
   names are facts; implementations must be ours or license-compatible
   upstream code with attribution.
4. **Evaluate, don't assume.** CapyPS5/sharpdroid already run on
   Android; Phase 2 starts by benchmarking the FEXCore route they
   proved, on homebrew test binaries, before writing a custom JIT.
5. **Upstream claims are not our claims.** Compatibility lists from
   other projects describe their builds on their hardware. Our README
   only claims what our CI/device tests demonstrate.
