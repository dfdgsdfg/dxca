#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# FINAL FANTASY XI Official Benchmark 3 (DirectSound 8 + WinMM).
# Invokes FFXiWinBench.exe directly with CLI flags so no GUI clicks are needed.
#
# Env knobs:
#   DXCA_FFXI_BENCH_MODE  high | low  (default high: 1024x768)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"

dxca_exp_require_var DXCA_EXPERIMENT_APP_ROOT
dxca_exp_require_var DXCA_EXPERIMENT_BINARY

mode=${DXCA_FFXI_BENCH_MODE:-high}
case "$mode" in
  high) bench_args=(-filemode 1 -bench1 -kb -intel -fbuf 1 -bbuf 1 -mipmap 2) ;;
  low)  bench_args=(-filemode 1 -bench0 -kb -intel -fbuf 0 -bbuf 0) ;;
  *) echo "[ffxi-bench3] DXCA_FFXI_BENCH_MODE must be high or low" >&2; exit 2 ;;
esac

echo "[ffxi-bench3] mode=$mode args=${bench_args[*]}"

# On baseline leg, Hadron 0.4.1 omits 32-bit dsound.dll from i386-windows; fall
# back to a sibling Wine distribution if absent so static DSOUND.dll resolves.
if [[ "${DXCA_EXPERIMENT_LEG:-dxca}" == "baseline" && -n "${DXCA_EXPERIMENT_PREFIX:-}" ]]; then
  syswow64_dsound="$DXCA_EXPERIMENT_PREFIX/drive_c/windows/syswow64/dsound.dll"
  if [[ ! -f "$syswow64_dsound" && -n "${DXCA_EXPERIMENT_DXMT9_ROOT:-}" ]]; then
    dsound_src="$DXCA_EXPERIMENT_DXMT9_ROOT/experiments/wine/hadron-0.4.1-mtld3d-v0.19.1/dist/lib/wine/i386-windows/dsound.dll"
    if [[ -f "$dsound_src" ]]; then
      mkdir -p "$(dirname -- "$syswow64_dsound")"
      cp -f "$dsound_src" "$syswow64_dsound"
    fi
  fi
fi

export DXCA_EXPERIMENT_WORKDIR="$DXCA_EXPERIMENT_APP_ROOT"
dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" "${bench_args[@]}" "$@"
