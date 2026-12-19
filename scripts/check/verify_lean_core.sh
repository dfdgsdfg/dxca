#!/usr/bin/env bash
# Verify the pure Lean 4 DxcaCore proof package (R-VERIF-3.1..3.3):
#  1. Exits 77 (Meson SKIP) when `lake` is not installed on the host.
#  2. Rejects any literal `sorry`, `admit`, or custom `axiom` in proof modules.
#  3. Builds all five DxcaCore proof modules with `-DwarningAsError=true`.
#  4. Builds the executable differential oracle `dxca-core-lean-oracle`.
#  5. Audits `#print axioms` output for zero `sorryAx` and core-only axioms
#     (`propext`, `Classical.choice`, `Quot.sound`).
#  6. Smoke-tests the executable oracle protocol.

set -euo pipefail

strict_mode=0
for arg in "$@"; do
  case "$arg" in
    --strict) strict_mode=1 ;;
    *)
      echo "usage: $0 [--strict]" >&2
      exit 2
      ;;
  esac
done

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
lean_dir="$repo_root/specs/verification/lean"

if ! command -v lake >/dev/null 2>&1; then
  if [[ -x "${HOME:-}/.elan/bin/lake" ]]; then
    export PATH="${HOME}/.elan/bin:${PATH}"
  else
    if (( strict_mode )); then
      echo "verify_lean_core: --strict set and lake/lean4 toolchain not installed" >&2
      exit 1
    fi
    echo "verify_lean_core: lake/lean4 toolchain not installed; skipping (exit 77)" >&2
    exit 77
  fi
fi

required_files=(
  "lean-toolchain"
  "lakefile.lean"
  "DxcaCore.lean"
  "DxcaCore/ControlRing.lean"
  "DxcaCore/CircularCursor.lean"
  "DxcaCore/EpochLifetime.lean"
  "DxcaCore/WireValidate.lean"
  "DxcaCore/VoiceAndSwitch.lean"
  "DxcaCore/FrontendProtocols.lean"
  "DxcaCore/AssetCodecs.lean"
  "DxcaCore/PoolAndQueue.lean"
  "DxcaCore/RtRings.lean"
  "DxcaCore/BridgeRoundTrip.lean"
  "DxcaCore/UpperStateMachines.lean"
  "DxcaCore/IdSpace.lean"
  "DxcaCore/RtPeripherals.lean"
  "DxcaCore/GraphAndHrir.lean"
  "DxcaCore/OpenAlAndDspBounds.lean"
  "DxcaCore/AxiomAudit.lean"
  "DxcaCore/OracleMain.lean"
  "DxcaCore/CodegenMain.lean"
)
for rel in "${required_files[@]}"; do
  if [[ ! -f "$lean_dir/$rel" ]]; then
    echo "verify_lean_core: missing required Lean file: $lean_dir/$rel" >&2
    exit 1
  fi
done

for mod in ControlRing CircularCursor EpochLifetime WireValidate VoiceAndSwitch FrontendProtocols AssetCodecs PoolAndQueue RtRings BridgeRoundTrip UpperStateMachines IdSpace RtPeripherals GraphAndHrir OpenAlAndDspBounds; do
  mod_path="$lean_dir/DxcaCore/${mod}.lean"
  if grep -En '(^|[^[:alnum:]_])(sorry|admit)([^[:alnum:]_]|$)' "$mod_path" >/dev/null 2>&1; then
    echo "verify_lean_core: forbidden sorry/admit token in $mod_path" >&2
    exit 1
  fi
  if grep -En '^[[:space:]]*axiom[[:space:]]+' "$mod_path" >/dev/null 2>&1; then
    echo "verify_lean_core: forbidden custom axiom declaration in $mod_path" >&2
    exit 1
  fi
done

pushd "$lean_dir" >/dev/null
lake build
lake build dxca-core-lean-oracle
audit_output="$(lake env lean DxcaCore/AxiomAudit.lean 2>&1)"
popd >/dev/null

"$repo_root/scripts/run_python.sh" - "$audit_output" <<'PY'
import re
import sys

text = sys.argv[1]
allowed = {"propext", "Classical.choice", "Quot.sound"}

collapsed = re.sub(r",\n\s+", ", ", text)
lines = [ln.strip() for ln in collapsed.splitlines() if ln.strip()]

theorem_count = 0
for ln in lines:
    if "does not depend on any axioms" in ln:
        theorem_count += 1
        continue
    m = re.match(r"^'([^']+)' depends on axioms: \[([^\]]*)\]$", ln)
    if not m:
        print(f"verify_lean_core: unexpected AxiomAudit line: {ln}", file=sys.stderr)
        sys.exit(1)
    thm = m.group(1)
    axioms = [a.strip() for a in m.group(2).split(",") if a.strip()]
    bad = [a for a in axioms if a not in allowed]
    if bad:
        print(f"verify_lean_core: theorem {thm} depends on forbidden axioms: {bad}", file=sys.stderr)
        sys.exit(1)
    theorem_count += 1

if theorem_count < 190:
    print(f"verify_lean_core: expected >= 190 audited theorems, found {theorem_count}", file=sys.stderr)
    sys.exit(1)

print(f"verify_lean_core: {theorem_count} theorems audited (core-only axioms, zero sorryAx)")
PY

oracle_bin="$lean_dir/.lake/build/bin/dxca-core-lean-oracle"
if [[ ! -x "$oracle_bin" ]]; then
  echo "verify_lean_core: oracle binary missing at $oracle_bin" >&2
  exit 1
fi

smoke_out="$(printf 'ping\nctrl_init 4\nctrl_prod_write\nds_lock 100 80 40 0\ndag_edge 0 1 1 1\nasio_clamp 100\nriff_step 100 12 15\nxa2q_init\nxa2q_enq\nxa2q_adv 1\nxa2q_adv 1\npe_write_plan 512 256 504 16\npcm_alloc_plan 1024 1000 64 24\navrt_prio 3 2 1 2\nid_disjoint 1 95 96 64\ncap_push_plan 90 40 100 20\nmidi_short_len 144\nxa2_dag_edge 1 0 1 1\nhrir_bilinear 24 5 23 4\npcm_layout 25 640\nwrap_resample -3 10 1\nhrir_hist_idx 5 31 31 32\nquit\n' | "$oracle_bin")"
expected_smoke="$(printf 'pong\nok 0 0 0 0 0 0 0\nok 1 0 0 1 0 0 1\n1 80 20 0 20\n1\n128\n1 20 15 36\n0 0 0 0 0 0\n1 0 1 0 0 0\n0 1 1 1 0 1\n0 1 1 1 0 0\n1 2 0 0 544\n1 0 64 1\n1 4 15\n1\n1 0 20 90 10 10 0 110\n3\n1\n1 119 96 119 96\n1 2 20 32\n7\n7')"
if [[ "$smoke_out" != "$expected_smoke" ]]; then
  echo "verify_lean_core: oracle smoke mismatch" >&2
  echo "expected:" >&2
  printf '%s\n' "$expected_smoke" >&2
  echo "actual:" >&2
  printf '%s\n' "$smoke_out" >&2
  exit 1
fi

if (( strict_mode )); then
  bash "$repo_root/scripts/codegen/gen_lean_tables.sh" --check --strict
else
  bash "$repo_root/scripts/codegen/gen_lean_tables.sh" --check
fi

echo "verify_lean_core: PASS (15 DxcaCore modules + oracle smoke + reflection tables)"
