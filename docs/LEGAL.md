# Legal boundaries

AndroEmulator is an interoperability research project: a clean-room
style HLE translation layer that re-implements documented system-library
surfaces host-side. It is not affiliated with or endorsed by Sony
Interactive Entertainment.

## Hard rules

- **No Sony firmware.** Orbis OS is never booted, shipped, downloaded,
  or required. System libraries are re-implemented (HLE), not copied.
- **No keys, no decryption.** Encrypted retail packages (`.pkg`),
  signed SELF executables, and any circumvention of PS5 content
  protection are out of scope. The loader accepts only decrypted ELF64
  binaries and rejects other containers.
- **Your dumps only.** Test with homebrew binaries you built, or
  decrypted binaries dumped from a console and games you own. This
  repository ships no game data, and the app downloads none.
- **No PSN.** Online services, account identity, and anti-cheat
  circumvention are non-goals. `libSceNpManager`-class surfaces, if
  implemented, are offline stubs.
- **Upstream licenses honoured.** See docs/UPSTREAM.md: MIT components
  stay attributed; GPL-2.0 integration triggers relicensing of the
  combined work in the same commit.

## Testing without copyrighted assets

- `tools/make_test_elf.py` generates a synthetic decrypted-style ELF64
  for the inspector and host tests.
- Homebrew toolchains (AnyDevKit, PS5-Payload-SDK class) can build
  native test ELFs for Phase 2/3 bring-up.
