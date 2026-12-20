#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Canonical 3DMark03 scene and audio lane selectors for dxca wild runs.

dxca_resolve_3dmark03_lane() {
  local requested_lane=$1
  local raw_args=$2
  local selection_args=""

  if [[ -n "$raw_args" ]]; then
    DXCA_3DMARK_RESOLVED_LANE="custom"
    DXCA_3DMARK_RESOLVED_SOURCE="args"
    DXCA_3DMARK_RESOLVED_ARGS="$raw_args"
    return 0
  fi

  case "$requested_lane" in
    gt1)      selection_args="-gt1" ;;
    gt2)      selection_args="-gt2" ;;
    gt3)      selection_args="-gt3" ;;
    gt4)      selection_args="-gt4" ;;
    sound)    selection_args="-sound0 -sound24 -sound60" ;;
    graphics) selection_args="-gt1 -gt2 -gt3 -gt4" ;;
    cpu1)     selection_args="-cpu1" ;;
    cpu2)     selection_args="-cpu2" ;;
    cpu)      selection_args="-cpu1 -cpu2" ;;
    score)    selection_args="-gt1 -gt2 -gt3 -gt4 -cpu1 -cpu2" ;;
    feature)  selection_args="-singlefill -multifill -vertex -pixel -physics" ;;
    all)      selection_args="-gt1 -gt2 -gt3 -gt4 -cpu1 -cpu2 -sound0 -sound24 -sound60" ;;
    *)
      echo "[3dmark03] unknown DXCA_3DMARK03_LANE '$requested_lane' (expected gt1|gt2|gt3|gt4|sound|graphics|cpu1|cpu2|cpu|score|feature|all)" >&2
      return 2
      ;;
  esac

  DXCA_3DMARK_RESOLVED_LANE="$requested_lane"
  DXCA_3DMARK_RESOLVED_SOURCE="preset"
  DXCA_3DMARK_RESOLVED_ARGS="$selection_args -nosplash -nosysteminfo -noscreens -nojit"
}

dxca_print_3dmark03_lane() {
  echo "[3dmark-lane] product=03 lane=$DXCA_3DMARK_RESOLVED_LANE source=$DXCA_3DMARK_RESOLVED_SOURCE"
}
