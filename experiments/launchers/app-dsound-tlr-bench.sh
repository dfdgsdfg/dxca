#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# The Last Remnant Benchmark (Unreal Engine 3 — OpenAL + Miles/DirectSound 8 + XACT).
#
# Env knobs:
#   DXCA_TLR_LAUNCH  auto | menu  (default auto)
#   DXCA_TLR_RES_X   width in px  (default 1280)
#   DXCA_TLR_RES_Y   height in px (default 720)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"

dxca_exp_require_var DXCA_EXPERIMENT_APP_ROOT
dxca_exp_require_var DXCA_EXPERIMENT_BINARY
dxca_exp_require_var DXCA_EXPERIMENT_PREFIX

launch=${DXCA_TLR_LAUNCH:-auto}
res_x=${DXCA_TLR_RES_X:-1280}
res_y=${DXCA_TLR_RES_Y:-720}
case "$launch" in
  auto|menu) ;;
  *) echo "[tlr] DXCA_TLR_LAUNCH must be auto or menu" >&2; exit 2 ;;
esac
if ! [[ "$res_x" =~ ^[1-9][0-9]*$ && "$res_y" =~ ^[1-9][0-9]*$ ]]; then
  echo "[tlr] DXCA_TLR_RES_X and DXCA_TLR_RES_Y must be positive integers" >&2
  exit 2
fi

if ! winctl=$(dxca_exp_winctl_binary); then
  echo "[tlr] missing tool-winctl helper (set DXCA_WINCTL_BIN)" >&2
  exit 2
fi

tlr_args=(-nojit -WINDOWED "ResX=${res_x}" "ResY=${res_y}")
echo "[tlr] launch=$launch resolution=${res_x}x${res_y}"
echo "[tlr] args=${tlr_args[*]}"

export DXCA_EXPERIMENT_WORKDIR="$DXCA_EXPERIMENT_APP_ROOT/Binaries"

(
  export WINEPREFIX="$DXCA_EXPERIMENT_PREFIX" WINEDEBUG=-all
  if "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" wait --window "The Last Remnant" --timeout-ms 30000 >/dev/null; then
    "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" command --window "The Last Remnant" --id 1012 >/dev/null || true
    echo "[tlr] eula=accepted"
  fi
  if [[ "$launch" == "auto" ]]; then
    for _ in $(seq 1 60); do
      if "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" dump --window "The Last Remnant" 2>/dev/null \
          | grep -q 'class="LaunchUnrealUWindowsClient"'; then
        break
      fi
      sleep 0.5
    done
    sleep 20
    start_x=$((res_x * 150 / 1280))
    start_y=$((res_y * 350 / 720))
    if "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" clickxy --window "The Last Remnant" \
        --x "$start_x" --y "$start_y" --activate --move --hold-ms 120; then
      echo "[tlr] menu-start=sent xy=${start_x},${start_y}"
    else
      echo "[tlr] menu-start=failed"
    fi
  fi
) &
helper=$!
trap 'kill "$helper" 2>/dev/null || true' EXIT

dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" "${tlr_args[@]}" "$@"
