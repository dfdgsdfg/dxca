#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Unigine Heaven Benchmark 4.0 (OpenAL 1.1 or XAudio2 2.7 + X3DAudio 1.7).
#
# Env knobs:
#   DXCA_HEAVEN_LAUNCH     auto | demo                  (default auto)
#   DXCA_HEAVEN_SOUND_APP  openal | xaudio2 | null      (default openal)
#   DXCA_HEAVEN_QUALITY    low | medium | high | ultra  (default high)
#   DXCA_HEAVEN_RES_X      width in px                  (default 1280)
#   DXCA_HEAVEN_RES_Y      height in px                 (default 720)
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"

dxca_exp_require_var DXCA_EXPERIMENT_APP_ROOT
dxca_exp_require_var DXCA_EXPERIMENT_BINARY

launch=${DXCA_HEAVEN_LAUNCH:-auto}
sound_app=${DXCA_HEAVEN_SOUND_APP:-openal}
quality=${DXCA_HEAVEN_QUALITY:-high}
res_x=${DXCA_HEAVEN_RES_X:-1280}
res_y=${DXCA_HEAVEN_RES_Y:-720}

case "$launch" in
  auto|demo) ;;
  *) echo "[heaven] DXCA_HEAVEN_LAUNCH must be auto or demo" >&2; exit 2 ;;
esac
case "$sound_app" in
  openal|xaudio2|null) ;;
  *) echo "[heaven] DXCA_HEAVEN_SOUND_APP must be openal, xaudio2, or null" >&2; exit 2 ;;
esac
case "$quality" in
  low)    quality_define=QUALITY_LOW ;;
  medium) quality_define=QUALITY_MEDIUM ;;
  high)   quality_define=QUALITY_HIGH ;;
  ultra)  quality_define=QUALITY_ULTRA ;;
  *) echo "[heaven] DXCA_HEAVEN_QUALITY must be low|medium|high|ultra" >&2; exit 2 ;;
esac
if ! [[ "$res_x" =~ ^[1-9][0-9]*$ && "$res_y" =~ ^[1-9][0-9]*$ ]]; then
  echo "[heaven] DXCA_HEAVEN_RES_X and DXCA_HEAVEN_RES_Y must be positive integers" >&2
  exit 2
fi

defines="RELEASE,${quality_define},LANGUAGE_EN"
if [[ "$launch" == "auto" ]]; then
  defines="PHORONIX,${defines}"
fi

heaven_args=(
  -nojit
  -project_name Heaven
  -data_path ../
  -engine_config ../data/heaven_4.0.cfg
  -system_script heaven/unigine.cpp
  -sound_app "$sound_app"
  -video_app direct3d9
  -video_mode -1
  -video_width "$res_x"
  -video_height "$res_y"
  -video_fullscreen 0
  -video_multisample 0
  -extern_define "$defines"
)

echo "[heaven] launch=$launch sound_app=$sound_app quality=$quality resolution=${res_x}x${res_y}"
echo "[heaven] args=${heaven_args[*]}"

export DXCA_EXPERIMENT_WORKDIR="$DXCA_EXPERIMENT_APP_ROOT/bin"

find_heaven_log() {
  local prefix=${DXCA_EXPERIMENT_PREFIX:-}
  [[ -n "$prefix" ]] || return 1
  local cand
  for cand in "$prefix"/drive_c/users/*/Heaven/log.html; do
    if [[ -f "$cand" ]]; then
      printf '%s\n' "$cand"
      return 0
    fi
  done
  return 1
}

if [[ -n "${DXCA_EXPERIMENT_PREFIX:-}" ]]; then
  rm -f "$DXCA_EXPERIMENT_PREFIX"/drive_c/users/*/Heaven/log.html 2>/dev/null || true
fi

watcher=""
if [[ "$launch" == "auto" ]]; then
  (
    for _ in $(seq 1 180); do
      if hlog=$(find_heaven_log); then
        if grep -q "Phoronix running" "$hlog" 2>/dev/null; then
          echo "[heaven] phoronix=running"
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
    if hlog=$(find_heaven_log); then
      mkdir -p "$DXCA_EXPERIMENT_OUTPUT_DIR"
      cp "$hlog" "$DXCA_EXPERIMENT_OUTPUT_DIR/heaven_log.html" 2>/dev/null || true
    fi
  fi
}
trap cleanup EXIT

dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" "${heaven_args[@]}" "$@"
