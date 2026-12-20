#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Unigine Tropics Demo v1.3 (Unigine Engine — OpenAL 1.1 + EFX).
#
# Env knobs:
#   DXCA_TROPICS_LAUNCH     auto | demo      (default auto)
#   DXCA_TROPICS_SOUND_APP  openal | null    (default openal)
#   DXCA_TROPICS_RES_X      width in px      (default 1280)
#   DXCA_TROPICS_RES_Y      height in px     (default 720)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"

dxca_exp_require_var DXCA_EXPERIMENT_APP_ROOT
dxca_exp_require_var DXCA_EXPERIMENT_BINARY

launch=${DXCA_TROPICS_LAUNCH:-auto}
sound_app=${DXCA_TROPICS_SOUND_APP:-openal}
res_x=${DXCA_TROPICS_RES_X:-1280}
res_y=${DXCA_TROPICS_RES_Y:-720}

case "$launch" in
  auto|demo) ;;
  *) echo "[tropics] DXCA_TROPICS_LAUNCH must be auto or demo" >&2; exit 2 ;;
esac
case "$sound_app" in
  openal|null) ;;
  *) echo "[tropics] DXCA_TROPICS_SOUND_APP must be openal or null" >&2; exit 2 ;;
esac
if ! [[ "$res_x" =~ ^[1-9][0-9]*$ && "$res_y" =~ ^[1-9][0-9]*$ ]]; then
  echo "[tropics] DXCA_TROPICS_RES_X and DXCA_TROPICS_RES_Y must be positive integers" >&2
  exit 2
fi

defines="RELEASE"
if [[ "$launch" == "auto" ]]; then
  defines="PHORONIX,${defines}"
fi

tropics_args=(
  -nojit
  -data_path ./
  -engine_config data/unigine.cfg
  -system_script tropics/unigine.cpp
  -sound_app "$sound_app"
  -video_app direct3d9
  -video_mode -1
  -video_width "$res_x"
  -video_height "$res_y"
  -video_fullscreen 0
  -video_multisample 0
  -extern_define "$defines"
)

echo "[tropics] launch=$launch sound_app=$sound_app resolution=${res_x}x${res_y}"
echo "[tropics] args=${tropics_args[*]}"

export DXCA_EXPERIMENT_WORKDIR="$DXCA_EXPERIMENT_APP_ROOT"

find_tropics_log() {
  if [[ -f "$DXCA_EXPERIMENT_APP_ROOT/log.html" ]]; then
    printf '%s\n' "$DXCA_EXPERIMENT_APP_ROOT/log.html"
    return 0
  fi
  local prefix=${DXCA_EXPERIMENT_PREFIX:-}
  [[ -n "$prefix" ]] || return 1
  local cand
  for cand in \
    "$prefix"/drive_c/users/*/"Unigine Tropics"/log.html \
    "$prefix"/drive_c/users/*/Tropics/log.html; do
    if [[ -f "$cand" ]]; then
      printf '%s\n' "$cand"
      return 0
    fi
  done
  return 1
}

rm -f "$DXCA_EXPERIMENT_APP_ROOT/log.html" 2>/dev/null || true
if [[ -n "${DXCA_EXPERIMENT_PREFIX:-}" ]]; then
  rm -f \
    "$DXCA_EXPERIMENT_PREFIX"/drive_c/users/*/"Unigine Tropics"/log.html \
    "$DXCA_EXPERIMENT_PREFIX"/drive_c/users/*/Tropics/log.html 2>/dev/null || true
fi

watcher=""
if [[ "$launch" == "auto" ]]; then
  (
    for _ in $(seq 1 180); do
      if tlog=$(find_tropics_log); then
        if grep -q "Phoronix running" "$tlog" 2>/dev/null; then
          echo "[tropics] phoronix=running"
          break
        fi
      fi
      sleep 0.5
    done
  ) &
  watcher=$!
fi

cleanup() {
  [[ -n "$watcher" ]] && kill "$watcher" 2>/dev/null || true
  if [[ -n "${DXCA_EXPERIMENT_OUTPUT_DIR:-}" ]]; then
    if tlog=$(find_tropics_log); then
      mkdir -p "$DXCA_EXPERIMENT_OUTPUT_DIR"
      cp "$tlog" "$DXCA_EXPERIMENT_OUTPUT_DIR/tropics_log.html" 2>/dev/null || true
    fi
  fi
}
trap cleanup EXIT

dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" "${tropics_args[@]}" "$@"
