#!/usr/bin/env bash
# Verify the pure Lean 4 DxcaCore proof package (R-VERIF-3.1..3.3):
#  1. Exits 77 (Meson SKIP) when `lake` is not installed on the host.
#  2. Rejects any literal `sorry`, `admit`, or custom `axiom` across all Lean files (comment-safe).
#  3. Builds all 15 DxcaCore proof modules with `-DwarningAsError=true`.
#  4. Builds the executable differential oracle `dxca-core-lean-oracle`.
#  5. Audits `#print axioms` output for zero `sorryAx`, core-only axioms
#     (`propext`, `Classical.choice`, `Quot.sound`), and 100% public theorem coverage.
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
lean_dir="$repo_root/formal/lean"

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
  "DxcaCore/Generated/AbiConstants.lean"
  "DxcaCore/ControlRing.lean"
  "DxcaCore/CircularCursor.lean"
  "DxcaCore/DsoundRuntime.lean"
  "DxcaCore/DsoundDmo.lean"
  "DxcaCore/EpochLifetime.lean"
  "DxcaCore/WireValidate.lean"
  "DxcaCore/VoiceAndSwitch.lean"
  "DxcaCore/FrontendProtocols.lean"
  "DxcaCore/FrontendGuards.lean"
  "DxcaCore/AssetCodecs.lean"
  "DxcaCore/PoolAndQueue.lean"
  "DxcaCore/RtRings.lean"
  "DxcaCore/BridgeRoundTrip.lean"
  "DxcaCore/UpperStateMachines.lean"
  "DxcaCore/IdSpace.lean"
  "DxcaCore/RtPeripherals.lean"
  "DxcaCore/GraphAndHrir.lean"
  "DxcaCore/OpenAlAndDspBounds.lean"
  "DxcaCore/OpenAlGuards.lean"
  "DxcaCore/OpenAlEfxGuards.lean"
  "DxcaCore/EfxSchema.lean"
  "DxcaCore/EaxLowering.lean"
  "DxcaCore/EaxSessionLowering.lean"
  "DxcaCore/Xa2Lowering.lean"
  "DxcaCore/DsoundFxLowering.lean"
  "DxcaCore/SpatialAndCoreAudio.lean"
  "DxcaCore/X3dAudio.lean"
  "DxcaCore/PeripheralSemantics.lean"
  "DxcaCore/AxiomAudit.lean"
  "DxcaCore/EnvAudit.lean"
  "DxcaCore/Oracle/Protocol.lean"
  "DxcaCore/Oracle/CoreDispatch.lean"
  "DxcaCore/Oracle/FrontendDispatch.lean"
  "DxcaCore/Oracle/LoweringDispatch.lean"
  "DxcaCore/Oracle/ResidualDispatch.lean"
  "DxcaCore/OracleMain.lean"
  "DxcaCore/Codegen/CppExtract.lean"
  "DxcaCore/Codegen/IdSpaceGen.lean"
  "DxcaCore/Codegen/PcmFormatGen.lean"
  "DxcaCore/Codegen/MidiTablesGen.lean"
  "DxcaCore/Codegen/WireValidateGen.lean"
  "DxcaCore/Codegen/FrontendMathGen.lean"
  "DxcaCore/Codegen/EfxSchemaGen.lean"
  "DxcaCore/Codegen/SpatialCaGen.lean"
  "DxcaCore/Codegen/PeripheralSemGen.lean"
  "DxcaCore/CodegenMain.lean"
)
for rel in "${required_files[@]}"; do
  if [[ ! -f "$lean_dir/$rel" ]]; then
    echo "verify_lean_core: missing required Lean file: $lean_dir/$rel" >&2
    exit 1
  fi
done

"$repo_root/scripts/run_python.sh" - "$lean_dir" <<'PY'
import re
import sys
from pathlib import Path

lean_dir = Path(sys.argv[1])

def strip_lean_comments_and_strings(src: str) -> str:
    out = []
    i = 0
    n = len(src)
    block_depth = 0
    in_str = False
    while i < n:
        ch = src[i]
        nxt = src[i + 1] if i + 1 < n else ""
        if block_depth > 0:
            if ch == "/" and nxt == "-":
                block_depth += 1
                i += 2
            elif ch == "-" and nxt == "/":
                block_depth -= 1
                i += 2
            else:
                if ch == "\n":
                    out.append("\n")
                i += 1
        elif in_str:
            if ch == "\\" and i + 1 < n:
                i += 2
            elif ch == '"':
                in_str = False
                i += 1
            else:
                if ch == "\n":
                    out.append("\n")
                i += 1
        else:
            if ch == "-" and nxt == "-":
                while i < n and src[i] != "\n":
                    i += 1
            elif ch == "/" and nxt == "-":
                block_depth = 1
                i += 2
            elif ch == '"':
                in_str = True
                i += 1
            else:
                out.append(ch)
                i += 1
    return "".join(out)

for p in sorted(lean_dir.rglob("*.lean")):
    if ".lake" in p.parts:
        continue
    cleaned = strip_lean_comments_and_strings(p.read_text(encoding="utf-8"))
    if re.search(r"(?<![A-Za-z0-9_])(sorry|sorryAx|admit)(?![A-Za-z0-9_])", cleaned):
        print(f"verify_lean_core: forbidden sorry/sorryAx/admit token in {p}", file=sys.stderr)
        sys.exit(1)
    if re.search(
        r"^\s*(?:@\[[^\]]*\]\s*)*(?:(?:private|protected|scoped|local)\s+)*axiom\s+",
        cleaned,
        re.MULTILINE,
    ):
        print(f"verify_lean_core: forbidden custom axiom declaration in {p}", file=sys.stderr)
        sys.exit(1)
PY

pushd "$lean_dir" >/dev/null
lake build
lake build dxca-core-lean-oracle
audit_output="$(lake env lean DxcaCore/AxiomAudit.lean 2>&1)"
env_audit_output="$(lake env lean DxcaCore/EnvAudit.lean 2>&1)"
popd >/dev/null

if ! grep -q '^ENV_AUDIT_OK checked=' <<<"$env_audit_output"; then
  echo "verify_lean_core: Lean Environment axiom audit failed:" >&2
  echo "$env_audit_output" >&2
  exit 1
fi
echo "verify_lean_core: $env_audit_output"

"$repo_root/scripts/run_python.sh" - "$audit_output" "$lean_dir" "$repo_root/formal/MANIFEST.toml" <<'PY'
import re
import sys
import tomllib
from pathlib import Path

text = sys.argv[1]
lean_dir = Path(sys.argv[2])
manifest_path = Path(sys.argv[3])
manifest = tomllib.loads(manifest_path.read_text(encoding="utf-8"))
lean_cfg = manifest.get("lean", {})
min_theorems = int(lean_cfg.get("min_theorems", 350))
proof_mods = list(lean_cfg.get("modules", []))
if not proof_mods:
    print("verify_lean_core: [lean].modules missing in formal/MANIFEST.toml", file=sys.stderr)
    sys.exit(1)

allowed = {"propext", "Classical.choice", "Quot.sound"}

collapsed = re.sub(r",\n\s+", ", ", text)
lines = [ln.strip() for ln in collapsed.splitlines() if ln.strip()]

audited_theorems: set[str] = set()
theorem_count = 0
for ln in lines:
    m_noax = re.match(r"^'([^']+)' does not depend on any axioms$", ln)
    if m_noax:
        audited_theorems.add(m_noax.group(1))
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
    audited_theorems.add(thm)
    theorem_count += 1

if theorem_count < min_theorems:
    print(f"verify_lean_core: expected >= {min_theorems} audited theorems (MANIFEST.toml), found {theorem_count}", file=sys.stderr)
    sys.exit(1)

# Dynamic 100% public theorem coverage check across ALL manifest-registered proof modules.
thm_re = re.compile(
    r"^\s*(?:@\[[^\]]*\]\s*)*(?!private\s+)(?:protected\s+)?(?:theorem|lemma)\s+([A-Za-z_][A-Za-z0-9_']*)\b",
    re.MULTILINE,
)
ns_re = re.compile(r"^namespace\s+([A-Za-z0-9_.]+)\s*$", re.MULTILINE)
block_comment_re = re.compile(r"/-.*?-/", re.DOTALL)
line_comment_re = re.compile(r"--[^\n]*")
missing = []
for mod in proof_mods:
    raw = (lean_dir / "DxcaCore" / f"{mod}.lean").read_text(encoding="utf-8")
    src = line_comment_re.sub("", block_comment_re.sub("", raw))
    m_ns = ns_re.search(src)
    ns = m_ns.group(1) if m_ns else f"DxcaCore.{mod}"
    for thm_name in thm_re.findall(src):
        fqn = f"{ns}.{thm_name}"
        if fqn not in audited_theorems:
            missing.append(fqn)

if missing:
    print(f"verify_lean_core: unaudited public theorems in AxiomAudit.lean: {missing}", file=sys.stderr)
    sys.exit(1)

print(f"verify_lean_core: {theorem_count} theorems audited (100% public coverage, core-only axioms, zero sorryAx)")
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
  "$repo_root/scripts/run_python.sh" "$repo_root/formal/generator/gen_abi_constants.py" --check --strict
  bash "$repo_root/formal/generator/gen_lean_tables.sh" --check --strict
else
  "$repo_root/scripts/run_python.sh" "$repo_root/formal/generator/gen_abi_constants.py" --check
  bash "$repo_root/formal/generator/gen_lean_tables.sh" --check
fi

echo "verify_lean_core: PASS (32 DxcaCore modules + oracle smoke + reflection tables)"
