#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Capcom Street Fighter IV Benchmark (DirectSound 8 / CRI ADX).
#
# Env knobs:
#   DXCA_SFIV_LAUNCH      direct | menu | auto  (default direct)
#   DXCA_SFIV_RESOLUTION  WxH                   (default 1280x800)
#   DXCA_DISABLE_VSYNC    1 | 0                 (default 1)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"

dxca_exp_require_var DXCA_EXPERIMENT_APP_ROOT
dxca_exp_require_var DXCA_EXPERIMENT_BINARY
dxca_exp_require_var DXCA_EXPERIMENT_PREFIX

launch=${DXCA_SFIV_LAUNCH:-direct}
winctl=""
case "$launch" in
  direct|menu) ;;
  auto)
    if ! winctl=$(dxca_exp_winctl_binary); then
      echo "[sfiv] auto mode requires tool-winctl (set DXCA_WINCTL_BIN or use DXCA_SFIV_LAUNCH=direct)" >&2
      exit 2
    fi
    ;;
  *) echo "[sfiv] DXCA_SFIV_LAUNCH must be direct, menu, or auto" >&2; exit 2 ;;
esac

export DXCA_DISABLE_VSYNC="${DXCA_DISABLE_VSYNC:-1}"
export DXCA_SFIV_RESOLUTION="${DXCA_SFIV_RESOLUTION:-1280x800}"

"$dxca_exp_repo_root/scripts/run_python.sh" "$dxca_exp_repo_root/scripts/run_apps/sfiv_config.py"

sfiv_args=(-nojit)
if [[ "$launch" == "direct" ]]; then
  sfiv_args+=(-benchmark)
fi
echo "[sfiv] launch=$launch"
echo "[sfiv] args=${sfiv_args[*]}"

export DXCA_EXPERIMENT_WORKDIR="$DXCA_EXPERIMENT_APP_ROOT"

helper=""
if [[ "$launch" == "auto" ]]; then
  (
    export WINEPREFIX="$DXCA_EXPERIMENT_PREFIX" WINEDEBUG=-all
    title="STREET FIGHTER IV Benchmark"
    if "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" wait --window "$title" --timeout-ms 30000 >/dev/null; then
      sleep 14
      "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" enter --window "$title" --exe StreetFighterIV_Benchmark.exe >/dev/null || true
      echo "[sfiv] menu-enter=sent"
    fi
  ) &
  helper=$!
  trap 'kill "$helper" 2>/dev/null || true' EXIT
fi

dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" "${sfiv_args[@]}" "$@"
