#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Devil May Cry 4 Benchmark (Capcom MT Framework 1.3 — DirectSound 8 streaming).
#
# Env knobs:
#   DXCA_DMC4_LAUNCH  menu | auto   (default menu)
#   DXCA_DMC4_RES_X   width in px   (default 1280)
#   DXCA_DMC4_RES_Y   height in px  (default 720)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"

dxca_exp_require_var DXCA_EXPERIMENT_APP_ROOT
dxca_exp_require_var DXCA_EXPERIMENT_BINARY
dxca_exp_require_var DXCA_EXPERIMENT_PREFIX

launch=${DXCA_DMC4_LAUNCH:-menu}
case "$launch" in
  auto|menu) ;;
  *) echo "[dmc4] DXCA_DMC4_LAUNCH must be auto or menu" >&2; exit 2 ;;
esac

res_x=${DXCA_DMC4_RES_X:-1280}
res_y=${DXCA_DMC4_RES_Y:-720}
if ! [[ "$res_x" =~ ^[1-9][0-9]*$ && "$res_y" =~ ^[1-9][0-9]*$ ]]; then
  echo "[dmc4] DXCA_DMC4_RES_X and DXCA_DMC4_RES_Y must be positive integers" >&2
  exit 2
fi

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

export DXCA_EXPERIMENT_WORKDIR="$DXCA_EXPERIMENT_APP_ROOT"

wine_user=${USER:-dididi}
for rel in \
  "AppData/Local/CAPCOM/DEVILMAYCRY4_BENCHMARK" \
  "Documents/CAPCOM/DEVILMAYCRY4_BENCHMARK"; do
  cfg_dir="$DXCA_EXPERIMENT_PREFIX/drive_c/users/$wine_user/$rel"
  mkdir -p "$cfg_dir"
  if [[ ! -f "$cfg_dir/config.ini" ]]; then
    cat >"$cfg_dir/config.ini" <<EOF
[DISPLAY]
Resolution=${res_x}x${res_y}
RefreshRate=60Hz
FullScreen=OFF
VSYNC=OFF
AdjustAspect=OFF
FrameRate=VARIABLE
[GRAPHICS]
SLI=OFF
MSAA=NONE
TextureFilter=ANISOTROPIC4X
TextureResolution=HIGH
Quality=HIGH
ShadowQuality=HIGH
EOF
  fi
done

echo "[dmc4] launch=$launch resolution=${res_x}x${res_y}"

helper=""
if [[ "$launch" == "auto" ]]; then
  if winctl=$(dxca_exp_winctl_binary 2>/dev/null); then
    (
      export WINEPREFIX="$DXCA_EXPERIMENT_PREFIX" WINEDEBUG=-all
      title="DEVIL MAY CRY 4 BENCHMARK"
      if "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" wait --window "$title" --timeout-ms 30000 >/dev/null; then
        sleep 12
        "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" enter --window "$title" --exe DevilMayCry4_Benchmark_DX9.exe >/dev/null || true
        sleep 4
        "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" enter --window "$title" --exe DevilMayCry4_Benchmark_DX9.exe >/dev/null || true
        sleep 4
        "$DXCA_EXPERIMENT_WINE_BIN" "$winctl" enter --window "$title" --exe DevilMayCry4_Benchmark_DX9.exe >/dev/null || true
        echo "[dmc4] menu-enter=sent"
      fi
    ) &
    helper=$!
    trap 'kill "$helper" 2>/dev/null || true' EXIT
  fi
fi

dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" -nojit "$@"
