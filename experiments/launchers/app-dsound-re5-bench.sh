#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Resident Evil 5 Benchmark Version (Capcom MT Framework 1.4 — DirectSound 8 streaming).
#
# Env knobs:
#   DXCA_RE5_RES_X   width in px   (default 1280)
#   DXCA_RE5_RES_Y   height in px  (default 720)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"

dxca_exp_require_var DXCA_EXPERIMENT_APP_ROOT
dxca_exp_require_var DXCA_EXPERIMENT_BINARY
dxca_exp_require_var DXCA_EXPERIMENT_PREFIX

res_x=${DXCA_RE5_RES_X:-1280}
res_y=${DXCA_RE5_RES_Y:-720}
if ! [[ "$res_x" =~ ^[1-9][0-9]*$ && "$res_y" =~ ^[1-9][0-9]*$ ]]; then
  echo "[re5] DXCA_RE5_RES_X and DXCA_RE5_RES_Y must be positive integers" >&2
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
  "Documents/CAPCOM/RESIDENT EVIL 5 Benchmark Version" \
  "My Documents/CAPCOM/RESIDENT EVIL 5 Benchmark Version"; do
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
Stereo=OFF
HDR=HIGH
MSAA=NONE
TextureFilter=ANISOTROPIC4X
TextureDetail=HIGH
MotionBlur=ON
ShadowDetail=HIGH
OverallQuality=HIGH
RenderingQuality=HIGH
EOF
  fi
done

echo "[re5] resolution=${res_x}x${res_y}"
dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" -nojit "$@"
