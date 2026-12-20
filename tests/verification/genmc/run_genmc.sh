#!/usr/bin/env bash
set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
COMPILE_ONLY=0
STRICT=0

for arg in "$@"; do
  case "$arg" in
    --compile-only) COMPILE_ONLY=1 ;;
    --strict) STRICT=1 ;;
    *)
      echo "usage: $0 [--compile-only] [--strict]" >&2
      exit 2
      ;;
  esac
done

HARNESSES=(
  "control_ring_doorbell.c"
  "mixer_seqlock.c"
  "shared_cursor_publish.c"
  "spsc_ring_publish.c"
  "epoch_reclaim_waterline.c"
)

if [[ "$STRICT" -eq 1 ]] && ! command -v genmc >/dev/null 2>&1; then
  echo "genmc: ERROR: genmc binary not found in PATH (--strict)" >&2
  exit 1
fi

if [[ "$COMPILE_ONLY" -eq 0 ]] && command -v genmc >/dev/null 2>&1; then
  for h in "${HARNESSES[@]}"; do
    echo "=== GenMC (SAFE): $h ==="
    genmc "$DIR/$h"
    echo "=== GenMC (MUTANT_BUG expected fail): $h ==="
    if genmc -- -DMUTANT_BUG "$DIR/$h" >/dev/null 2>&1; then
      echo "ERROR: mutant $h unexpectedly passed GenMC!" >&2
      exit 1
    fi
    echo "PASS: mutant $h rejected by GenMC as expected."
  done
  echo "genmc: ALL ${#HARNESSES[@]} harnesses + mutants PASS"
  exit 0
fi

TMPDIR_OUT="$(mktemp -d "${TMPDIR:-/tmp}/dxca_genmc.XXXXXX")"
trap 'rm -rf "$TMPDIR_OUT"' EXIT
CC_BIN="${CC:-clang}"
for h in "${HARNESSES[@]}"; do
  out="$TMPDIR_OUT/${h%.c}"
  "$CC_BIN" -std=c11 -Wall -Wextra -Werror -O2 -pthread "$DIR/$h" -o "$out"
  "$out"
done
echo "genmc(compile+smoke): ${#HARNESSES[@]} harnesses compiled and passed natively (genmc binary not installed)"
if [[ "$COMPILE_ONLY" -eq 0 ]]; then
  exit 77
fi
