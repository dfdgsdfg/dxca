#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Unigine Sanctuary Demo v2.3 (Unigine Engine — OpenAL 1.1 + EFX).
#
# Env knobs:
#   DXCA_SANCTUARY_LAUNCH     auto | demo      (default auto)
#   DXCA_SANCTUARY_SOUND_APP  openal | null    (default openal)
#   DXCA_SANCTUARY_RES_X      width in px      (default 1280)
#   DXCA_SANCTUARY_RES_Y      height in px     (default 720)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"

dxca_exp_require_var DXCA_EXPERIMENT_APP_ROOT
dxca_exp_require_var DXCA_EXPERIMENT_BINARY

launch=${DXCA_SANCTUARY_LAUNCH:-auto}
sound_app=${DXCA_SANCTUARY_SOUND_APP:-openal}
res_x=${DXCA_SANCTUARY_RES_X:-1280}
res_y=${DXCA_SANCTUARY_RES_Y:-720}

case "$launch" in
  auto|demo) ;;
  *) echo "[sanctuary] DXCA_SANCTUARY_LAUNCH must be auto or demo" >&2; exit 2 ;;
esac
case "$sound_app" in
  openal|null) ;;
  *) echo "[sanctuary] DXCA_SANCTUARY_SOUND_APP must be openal or null" >&2; exit 2 ;;
esac
if ! [[ "$res_x" =~ ^[1-9][0-9]*$ && "$res_y" =~ ^[1-9][0-9]*$ ]]; then
  echo "[sanctuary] DXCA_SANCTUARY_RES_X and DXCA_SANCTUARY_RES_Y must be positive integers" >&2
  exit 2
fi

defines="RELEASE"
if [[ "$launch" == "auto" ]]; then
  defines="PHORONIX,${defines}"
fi

sanctuary_args=(
  -nojit
  -data_path ./
  -engine_config data/unigine.cfg
  -system_script sanctuary/unigine.cpp
  -sound_app "$sound_app"
  -video_app direct3d9
  -video_mode -1
  -video_width "$res_x"
  -video_height "$res_y"
  -video_fullscreen 0
  -video_multisample 0
  -extern_define "$defines"
)

echo "[sanctuary] launch=$launch sound_app=$sound_app resolution=${res_x}x${res_y}"
echo "[sanctuary] args=${sanctuary_args[*]}"

export DXCA_EXPERIMENT_WORKDIR="$DXCA_EXPERIMENT_APP_ROOT"

find_sanctuary_log() {
  if [[ -f "$DXCA_EXPERIMENT_APP_ROOT/log.html" ]]; then
    printf '%s\n' "$DXCA_EXPERIMENT_APP_ROOT/log.html"
    return 0
  fi
  local prefix=${DXCA_EXPERIMENT_PREFIX:-}
  [[ -n "$prefix" ]] || return 1
  local cand
  for cand in \
    "$prefix"/drive_c/users/*/"Unigine Sanctuary"/log.html \
    "$prefix"/drive_c/users/*/Sanctuary/log.html; do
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
    "$DXCA_EXPERIMENT_PREFIX"/drive_c/users/*/"Unigine Sanctuary"/log.html \
    "$DXCA_EXPERIMENT_PREFIX"/drive_c/users/*/Sanctuary/log.html 2>/dev/null || true
fi

watcher=""
if [[ "$launch" == "auto" ]]; then
  (
    for _ in $(seq 1 180); do
      if slog=$(find_sanctuary_log); then
        if grep -q "Phoronix running" "$slog" 2>/dev/null; then
          echo "[sanctuary] phoronix=running"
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
    if slog=$(find_sanctuary_log); then
      mkdir -p "$DXCA_EXPERIMENT_OUTPUT_DIR"
      cp "$slog" "$DXCA_EXPERIMENT_OUTPUT_DIR/sanctuary_log.html" 2>/dev/null || true
    fi
  fi
}
trap cleanup EXIT

dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" "${sanctuary_args[@]}" "$@"
