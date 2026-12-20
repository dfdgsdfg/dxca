#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# 3DMark03 v3.6.0 (Futuremark — FMOD over DirectSound 8 + WinMM, including sound0/24/60 lanes).
#
# Env knobs:
#   DXCA_3DMARK03_LANE         gt1|gt2|gt3|gt4|sound|graphics|cpu1|cpu2|cpu|score|feature|all (default sound)
#   DXCA_3DMARK03_ARGS         raw CLI override
#   DXCA_3DMARK03_RESULT_FILE  optional .3dr output filename
#   DXCA_3DMARK03_PRO_KEY      Pro key (defaults to UL Solutions public legacy key)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"
source "$script_dir/3dmark_lane_presets.sh"

dxca_exp_require_var DXCA_EXPERIMENT_BINARY
dxca_exp_require_var DXCA_EXPERIMENT_PREFIX

dxca_resolve_3dmark03_lane "${DXCA_3DMARK03_LANE:-sound}" "${DXCA_3DMARK03_ARGS:-}"

export DXCA_EXPERIMENT_WORKDIR="${DXCA_3DMARK03_WORKDIR:-$(dirname -- "$DXCA_EXPERIMENT_BINARY")}"

# On baseline leg, Hadron 0.4.1 may omit 32-bit dsound.dll from syswow64.
if [[ "${DXCA_EXPERIMENT_LEG:-dxca}" == "baseline" ]]; then
  syswow64_dsound="$DXCA_EXPERIMENT_PREFIX/drive_c/windows/syswow64/dsound.dll"
  if [[ ! -f "$syswow64_dsound" && -n "${DXCA_EXPERIMENT_DXMT9_ROOT:-}" ]]; then
    for cand in \
      "$DXCA_EXPERIMENT_DXMT9_ROOT/experiments/wine/hadron-0.4.1/dist/lib/wine/i386-windows/dsound.dll" \
      "$DXCA_EXPERIMENT_DXMT9_ROOT/experiments/wine/hadron-0.4.1-mtld3d-v0.19.1/dist/lib/wine/i386-windows/dsound.dll"; do
      if [[ -f "$cand" ]]; then
        mkdir -p "$(dirname -- "$syswow64_dsound")"
        cp "$cand" "$syswow64_dsound"
        break
      fi
    done
  fi
fi

pro_key=${DXCA_3DMARK03_PRO_KEY:-N4LWE-T6HUX-8U4JB-28YLV}
if [[ -n "$pro_key" && -x "${DXCA_EXPERIMENT_WINE_BIN:-}" ]]; then
  WINEPREFIX="$DXCA_EXPERIMENT_PREFIX" WINEDEBUG=-all \
    "$DXCA_EXPERIMENT_WINE_BIN" reg add 'HKLM\Software\Futuremark\3DMark03' /v KeyCode /t REG_SZ /d "$pro_key" /f >/dev/null 2>&1 || true
  WINEPREFIX="$DXCA_EXPERIMENT_PREFIX" WINEDEBUG=-all \
    "$DXCA_EXPERIMENT_WINE_BIN" reg add 'HKLM\Software\Wow6432Node\Futuremark\3DMark03' /v KeyCode /t REG_SZ /d "$pro_key" /f >/dev/null 2>&1 || true
  WINEPREFIX="$DXCA_EXPERIMENT_PREFIX" WINEDEBUG=-all \
    "$DXCA_EXPERIMENT_WINE_BIN" reg add 'HKCU\Software\Futuremark\3DMark03' /v KeyCode /t REG_SZ /d "$pro_key" /f >/dev/null 2>&1 || true
fi

read -r -a mark_args <<< "$DXCA_3DMARK_RESOLVED_ARGS"
result_file=${DXCA_3DMARK03_RESULT_FILE:-}
if [[ -z "$result_file" && -z "${DXCA_3DMARK03_ARGS:-}" && -n "${DXCA_EXPERIMENT_OUTPUT_DIR:-}" ]]; then
  mkdir -p "$DXCA_EXPERIMENT_OUTPUT_DIR"
  result_file="Z:${DXCA_EXPERIMENT_OUTPUT_DIR//\//\\}\\3dmark03_${DXCA_3DMARK_RESOLVED_LANE}.3dr"
fi
if [[ -n "$result_file" ]]; then
  mark_args+=("$result_file")
fi

# Watch for FMOD DirectSound driver error dialog (dismiss & log so wild_conditions flags it).
helper=""
if winctl=$(dxca_exp_winctl_binary 2>/dev/null); then
  (
    export WINEPREFIX="$DXCA_EXPERIMENT_PREFIX" WINEDEBUG=-all
    for _ in $(seq 1 60); do
      if dump=$("$DXCA_EXPERIMENT_WINE_BIN" "$winctl" dump --window "3DMark03" 2>/dev/null); then
        if printf '%s\n' "$dump" | grep -q 'FMOD error'; then
          "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" command --window "3DMark03" --id 1 >/dev/null 2>&1 || true
          echo "[3dmark03] fmod-dialog=dismissed"
          break
        fi
      fi
      sleep 0.5
    done
  ) &
  helper=$!
  trap 'kill "$helper" 2>/dev/null || true' EXIT
fi

dxca_print_3dmark03_lane
echo "[3dmark03] args=${mark_args[*]}"
dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" "${mark_args[@]}" "$@"
