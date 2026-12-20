#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# 3DMark2001 SE Build 330 (MadOnion MAX-FX — sndmfc.dll DirectSound 7 + DS3D + DirectMusic).
#
# Env knobs:
#   DXCA_3DMARK2001_MODE     benchmark | demo | gui   (default benchmark)
#   DXCA_3DMARK2001_ARGS     optional raw CLI override
#   DXCA_3DMARK2001_PRO_KEY  Pro registration key (defaults to UL Solutions public legacy key)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"

dxca_exp_require_var DXCA_EXPERIMENT_BINARY
dxca_exp_require_var DXCA_EXPERIMENT_PREFIX

mode=${DXCA_3DMARK2001_MODE:-benchmark}
bench_args=()
if [[ -n "${DXCA_3DMARK2001_ARGS:-}" ]]; then
  read -r -a bench_args <<< "$DXCA_3DMARK2001_ARGS"
else
  case "$mode" in
    benchmark) bench_args=(/benchmark) ;;
    demo)      bench_args=(/demo) ;;
    gui)       bench_args=() ;;
    *) echo "[3dmark2001se] DXCA_3DMARK2001_MODE must be benchmark|demo|gui" >&2; exit 2 ;;
  esac
fi

export DXCA_EXPERIMENT_WORKDIR="${DXCA_3DMARK2001_WORKDIR:-$(dirname -- "$DXCA_EXPERIMENT_BINARY")}"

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

pro_key=${DXCA_3DMARK2001_PRO_KEY:-7QMF2-TSLJR-ESRDD-L3FJF}
if [[ -n "$pro_key" && -x "${DXCA_EXPERIMENT_WINE_BIN:-}" ]]; then
  for reg_path in \
    'HKLM\Software\MadOnion.com\Registration2001' \
    'HKLM\Software\Wow6432Node\MadOnion.com\Registration2001' \
    'HKCU\Software\MadOnion.com\Registration2001'; do
    WINEPREFIX="$DXCA_EXPERIMENT_PREFIX" WINEDEBUG=-all \
      "$DXCA_EXPERIMENT_WINE_BIN" reg add "$reg_path" /v 3DMarkRegKey /t REG_SZ /d "$pro_key" /f >/dev/null 2>&1 || true
    WINEPREFIX="$DXCA_EXPERIMENT_PREFIX" WINEDEBUG=-all \
      "$DXCA_EXPERIMENT_WINE_BIN" reg add "$reg_path" /v 3DMarkRegName /t REG_SZ /d "dxca" /f >/dev/null 2>&1 || true
  done
fi

echo "[3dmark2001se] mode=$mode args=${bench_args[*]:-<none>}"
dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" "${bench_args[@]}" "$@"
