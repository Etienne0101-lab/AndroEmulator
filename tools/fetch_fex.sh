#!/usr/bin/env bash
# Fetch FEX (FEXCore) at the pinned commit, init only the submodules the
# core-only build needs, and apply AndroEmulator's Android patch.
# Usage: tools/fetch_fex.sh [dest-dir]   (default: third_party/FEX)
set -euo pipefail

FEX_COMMIT="5c82a4d3ccfdc30db601e32b2abdefe33eb968d5"
DEST="${1:-third_party/FEX}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

if [ ! -d "$DEST/.git" ]; then
  mkdir -p "$DEST"
  git -C "$DEST" init -q
  git -C "$DEST" remote add origin https://github.com/FEX-Emu/FEX.git
fi
git -C "$DEST" fetch --depth 1 origin "$FEX_COMMIT"
git -C "$DEST" checkout -qf FETCH_HEAD
git -C "$DEST" submodule update --init --depth 1 \
  External/vixl External/fmt External/xxhash \
  External/unordered_dense External/range-v3

if git -C "$DEST" apply --check "$ROOT/third_party/fex-android.patch" 2>/dev/null; then
  git -C "$DEST" apply "$ROOT/third_party/fex-android.patch"
  echo "applied third_party/fex-android.patch"
elif git -C "$DEST" apply --reverse --check "$ROOT/third_party/fex-android.patch" 2>/dev/null; then
  echo "third_party/fex-android.patch already applied"
else
  echo "ERROR: third_party/fex-android.patch does not apply to FEX @ $FEX_COMMIT" >&2
  exit 1
fi
echo "FEX ready at $DEST @ $FEX_COMMIT"
