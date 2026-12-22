#!/usr/bin/env bash
set -euo pipefail

repo_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
tla_dir="$repo_root/formal/tla"
tlc_workers="${DXCA_TLC_WORKERS:-auto}"

inventory_only=0
skip_if_missing=0
strict_mode=0
for arg in "$@"; do
  case "$arg" in
    --inventory-only) inventory_only=1 ;;
    --skip-if-missing) skip_if_missing=1 ;;
    --strict) strict_mode=1 ;;
    *)
      echo "usage: $0 [--inventory-only] [--skip-if-missing] [--strict]" >&2
      exit 2
      ;;
  esac
done

if (( strict_mode )) && (( inventory_only || skip_if_missing )); then
  echo "verify_tla: --strict cannot be combined with --inventory-only or --skip-if-missing" >&2
  exit 2
fi

# Always verify bidirectional formal/specs/protocol_tables.toml -> .generated.inc + formal/tla/generated/*.tla parity first.
bash "$repo_root/scripts/run_python.sh" \
  "$repo_root/formal/generator/gen_protocol_tables.py" --check

tla_gen_dir="$tla_dir/generated"
expected_tla_tables=()
while IFS= read -r tbl; do
  [[ -n "$tbl" ]] && expected_tla_tables+=("$tbl")
done < <(bash "$repo_root/scripts/run_python.sh" -c '
import pathlib, sys, tomllib
m = tomllib.loads((pathlib.Path(sys.argv[1]) / "formal/MANIFEST.toml").read_text(encoding="utf-8"))
for name in m["tla"]["generated_tables"]:
    print(name)
' "$repo_root")
if [[ "${#expected_tla_tables[@]}" -lt 14 ]]; then
  echo "verify_tla: expected >=14 generated TLA tables in formal/MANIFEST.toml, got ${#expected_tla_tables[@]}" >&2
  exit 1
fi
for tbl in "${expected_tla_tables[@]}"; do
  if [[ ! -f "$repo_root/$tbl" ]]; then
    echo "missing generated TLA table: $repo_root/$tbl" >&2
    exit 1
  fi
done

normal_models=(
  SharedControlRing
  AudioEpochLifetime
  AudioCircularCursor
  SharedCaptureRing
  AudioHotSwitch
  WasapiEventRing
  AsioDoubleBufferPump
  MidiInFifo
  XAudio2VoiceGraph
  ComLifecycleAndCallback
  LockHierarchy
  EaxDeferredCommit
  Xa2OperationSet
  DsNotifyProtocol
)

progress_configs=(
  SharedControlRing.progress
  AudioEpochLifetime.progress
  WasapiEventRing.progress
)

counterexample_models=(
  "SharedControlRing|.lost-wakeup.counterexample|Invariant NoLostWakeup is violated"
  "SharedControlRing|.lost-progress.counterexample|Temporal propert(y .* was|ies were) violated"
  "AudioEpochLifetime|.early-reclaim.counterexample|Invariant NoUseAfterFree is violated"
  "AudioEpochLifetime|.stuck-reclaim.counterexample|Temporal propert(y .* was|ies were) violated"
  "AudioCircularCursor|.overlap.counterexample|Invariant NoReadWhileWriteOverlap is violated"
  "SharedCaptureRing|.overrun-corruption.counterexample|Invariant NoCaptureRingOverflow is violated"
  "AudioHotSwitch|.stale-rate.counterexample|Invariant NoStaleRateMix is violated"
  "WasapiEventRing|.padding-overflow.counterexample|Invariant PaddingBounded is violated"
  "AsioDoubleBufferPump|.switch-race.counterexample|Invariant NoUseDuringDispose is violated"
  "MidiInFifo|.fifo-overflow.counterexample|Invariant QueueBounded is violated"
  "XAudio2VoiceGraph|.dag-violation.counterexample|Invariant NoDanglingSendTarget is violated"
  "ComLifecycleAndCallback|.resurrection.counterexample|Invariant NoResurrection is violated"
  "ComLifecycleAndCallback|.lock-callback.counterexample|Invariant NoLockHeldCallback is violated"
  "LockHierarchy|.abba.counterexample|Invariant NoAbbaDeadlock is violated"
  "EaxDeferredCommit|.leak-deferred.counterexample|Invariant NoUncommittedLiveLeak is violated"
  "EaxDeferredCommit|.torn-batch.counterexample|Invariant NoTornBatchRender is violated"
  "Xa2OperationSet|.leak.counterexample|Invariant NoUncommittedOpLeak is violated"
  "Xa2OperationSet|.torn-batch.counterexample|Invariant NoTornCommitBatch is violated"
  "DsNotifyProtocol|.double-stop.counterexample|Invariant NoDoubleOffsetStop is violated"
  "DsNotifyProtocol|.zero-eob.counterexample|Invariant NoSpuriousZeroOnOneShotEob is violated"
)

expected_normal_count=14
expected_progress_count=3
expected_counterexample_count=20
expected_cfg_count=$((expected_normal_count + expected_progress_count + expected_counterexample_count))

if (( ${#normal_models[@]} != expected_normal_count )) ||
   (( ${#progress_configs[@]} != expected_progress_count )) ||
   (( ${#counterexample_models[@]} != expected_counterexample_count )); then
  echo "TLA inventory array counts drifted" >&2
  exit 1
fi

inventory_dir="$(mktemp -d)"
trap 'rm -rf "$inventory_dir"' EXIT

expected_cfgs="$inventory_dir/expected.cfgs"
actual_cfgs="$inventory_dir/actual.cfgs"
{
  for model in "${normal_models[@]}"; do
    printf '%s\n' "$model.cfg"
    if [[ ! -f "$tla_dir/$model.tla" || ! -f "$tla_dir/$model.cfg" ]]; then
      echo "missing safety TLA model/cfg pair: $model" >&2
      exit 1
    fi
    if ! grep -Eq '^\s*INVARIANTS?(\s|$)' "$tla_dir/$model.cfg"; then
      echo "safety TLA config $model.cfg has no INVARIANT clause" >&2
      exit 1
    fi
  done
  for prog in "${progress_configs[@]}"; do
    prog_model="${prog%.progress}"
    printf '%s\n' "$prog.cfg"
    if [[ ! -f "$tla_dir/$prog_model.tla" || ! -f "$tla_dir/$prog.cfg" ]]; then
      echo "missing progress TLA model/cfg pair: $prog" >&2
      exit 1
    fi
    if ! grep -Eq '^\s*PROPERT(Y|IES)(\s|$)' "$tla_dir/$prog.cfg"; then
      echo "progress TLA config $prog.cfg has no PROPERTY clause" >&2
      exit 1
    fi
  done
  for row in "${counterexample_models[@]}"; do
    model="${row%%|*}"
    rest="${row#*|}"
    suffix="${rest%%|*}"
    printf '%s\n' "$model$suffix.cfg"
    if [[ ! -f "$tla_dir/$model.tla" || ! -f "$tla_dir/$model$suffix.cfg" ]]; then
      echo "missing counterexample TLA model/cfg pair: $model$suffix" >&2
      exit 1
    fi
  done
} | sort >"$expected_cfgs"

find "$tla_dir" -maxdepth 1 -type f -name '*.cfg' -exec basename {} \; | sort >"$actual_cfgs"

if ! diff -u "$expected_cfgs" "$actual_cfgs" >&2; then
  echo "TLA configuration inventory drift detected in $tla_dir" >&2
  exit 1
fi

actual_cfg_count=$(wc -l <"$actual_cfgs" | tr -d '[:space:]')
if (( actual_cfg_count != expected_cfg_count )); then
  echo "TLA cfg count mismatch: expected $expected_cfg_count, found $actual_cfg_count" >&2
  exit 1
fi

if (( inventory_only )); then
  echo "TLA inventory audit ok: ${expected_normal_count} safety + ${expected_progress_count} progress + ${expected_counterexample_count} counterexamples verified"
  exit 0
fi

if command -v tlc >/dev/null 2>&1; then
  tlc_cmd=(env "TLA_LIBRARY=$tla_gen_dir" tlc)
elif [[ -n "${TLA2TOOLS_JAR:-}" && -f "${TLA2TOOLS_JAR}" ]]; then
  tlc_cmd=(java "-DTLA-Library=$tla_gen_dir" -cp "$TLA2TOOLS_JAR" tlc2.TLC)
elif [[ -f "/Applications/TLA+ Toolbox.app/Contents/Eclipse/tla2tools.jar" ]]; then
  tlc_cmd=(java "-DTLA-Library=$tla_gen_dir" -cp "/Applications/TLA+ Toolbox.app/Contents/Eclipse/tla2tools.jar" tlc2.TLC)
elif (( strict_mode )); then
  echo "verify_tla: --strict set and neither tlc nor local TLA2TOOLS_JAR is installed" >&2
  exit 1
elif (( skip_if_missing )); then
  echo "tlc / TLA2TOOLS_JAR unavailable; skipping TLC execution"
  exit 77
else
  jar_path="$inventory_dir/tla2tools.jar"
  curl -fsSL -o "$jar_path" \
    https://github.com/tlaplus/tlaplus/releases/latest/download/tla2tools.jar
  tlc_cmd=(java "-DTLA-Library=$tla_gen_dir" -cp "$jar_path" tlc2.TLC)
fi

for model in "${normal_models[@]}"; do
  metadir="$inventory_dir/meta_$model"
  mkdir -p "$metadir"
  echo "=== $model.tla ==="
  "${tlc_cmd[@]}" -cleanup -workers "$tlc_workers" -metadir "$metadir" \
    -config "$tla_dir/$model.cfg" "$tla_dir/$model.tla"
done

for prog in "${progress_configs[@]}"; do
  prog_model="${prog%.progress}"
  metadir="$inventory_dir/meta_${prog}"
  mkdir -p "$metadir"
  echo "=== $prog.cfg ==="
  "${tlc_cmd[@]}" -cleanup -workers "$tlc_workers" -metadir "$metadir" \
    -config "$tla_dir/$prog.cfg" "$tla_dir/$prog_model.tla"
done

for row in "${counterexample_models[@]}"; do
  model="${row%%|*}"
  rest="${row#*|}"
  suffix="${rest%%|*}"
  expected="${rest#*|}"
  metadir="$inventory_dir/meta_${model}${suffix}"
  mkdir -p "$metadir"
  log_file="$metadir/tlc.log"
  set +e
  "${tlc_cmd[@]}" -cleanup -workers "$tlc_workers" -metadir "$metadir" \
    -config "$tla_dir/$model$suffix.cfg" "$tla_dir/$model.tla" >"$log_file" 2>&1
  status=$?
  set -e
  if [[ "$status" -eq 0 ]] || ! grep -Eq "$expected" "$log_file"; then
    cat "$log_file" >&2
    echo "counterexample $model$suffix failed to trigger expected error: $expected" >&2
    exit 1
  fi
  echo "=== $model$suffix.cfg (expected counterexample triggered) ==="
done

echo "TLA+ verification ok: ${expected_normal_count} safety + ${expected_progress_count} progress + ${expected_counterexample_count} counterexamples passed"
