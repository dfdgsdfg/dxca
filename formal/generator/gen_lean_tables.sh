#!/usr/bin/env bash
# Generate or drift-check Lean 4 -> C++23 constexpr reflection headers (R-VERIF-5.3, R-VERIF-5.6).
# Usage:
#   bash formal/generator/gen_lean_tables.sh            # regenerate checked-in headers
#   bash formal/generator/gen_lean_tables.sh --check    # byte-exact drift check (exit 77 if lake missing)
#   bash formal/generator/gen_lean_tables.sh --check --strict  # fail (exit 1) if lake missing or drifted

set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
lean_dir="$repo_root/formal/lean"
out_dir="$repo_root/src/dxca/generated"

check_only=0
strict_mode=0
for arg in "$@"; do
  case "$arg" in
    --check) check_only=1 ;;
    --strict) strict_mode=1 ;;
    *)
      echo "usage: $0 [--check] [--strict]" >&2
      exit 2
      ;;
  esac
done

if ! command -v lake >/dev/null 2>&1; then
  if [[ -x "${HOME:-}/.elan/bin/lake" ]]; then
    export PATH="${HOME}/.elan/bin:${PATH}"
  else
    if (( strict_mode )); then
      echo "gen_lean_tables: --strict set and lake/lean4 toolchain not installed" >&2
      exit 1
    fi
    echo "gen_lean_tables: lake/lean4 toolchain not installed; skipping (exit 77)" >&2
    exit 77
  fi
fi

pushd "$lean_dir" >/dev/null
lake build dxca-core-lean-codegen >/dev/null
popd >/dev/null

codegen_bin="$lean_dir/.lake/build/bin/dxca-core-lean-codegen"
if [[ ! -x "$codegen_bin" ]]; then
  echo "gen_lean_tables: codegen binary missing at $codegen_bin" >&2
  exit 1
fi

tables=(id_space pcm_format midi_tables wire_validate frontend_math efx_schema spatial_ca peripheral_sem wasapi_guards xa2_guards peripheral_guards system_guards)
mkdir -p "$out_dir"

tmp_dir="$(mktemp -d)"
trap 'rm -rf "$tmp_dir"' EXIT

for tbl in "${tables[@]}"; do
  target="$out_dir/${tbl}.generated.hpp"
  rendered="$tmp_dir/${tbl}.generated.hpp"
  "$codegen_bin" "$tbl" >"$rendered"
  if (( check_only )); then
    if [[ ! -f "$target" ]]; then
      echo "gen_lean_tables: missing generated header $target" >&2
      exit 1
    fi
    if ! diff -u "$target" "$rendered" >&2; then
      echo "gen_lean_tables: drift detected in $target (run: bash formal/generator/gen_lean_tables.sh)" >&2
      exit 1
    fi
  else
    cp "$rendered" "$target"
  fi
done

if (( check_only )); then
  echo "gen_lean_tables: check ok (${#tables[@]} Lean->C++23 generated headers byte-exact)"
else
  echo "gen_lean_tables: generated ${#tables[@]} Lean->C++23 headers in $out_dir"
fi
