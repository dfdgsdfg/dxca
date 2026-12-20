#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# Shared shell helpers for dxca wild audio benchmark launchers.
set -euo pipefail

dxca_exp_repo_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)

dxca_exp_log() {
  printf '[dxca-exp] %s\n' "$*" >&2
}

dxca_exp_require_var() {
  local name=$1
  if [[ -z "${!name:-}" ]]; then
    dxca_exp_log "missing required environment variable: $name"
    exit 2
  fi
}

dxca_exp_wine_unix_dir() {
  local root=${DXCA_EXPERIMENT_WINE_ROOT:-}
  if [[ -z "$root" ]]; then
    return 0
  fi
  if [[ "${DXCA_EXPERIMENT_UNIX_ARCH:-}" == "aarch64" && -d "$root/lib/wine/aarch64-unix" ]]; then
    printf '%s\n' "$root/lib/wine/aarch64-unix"
  elif [[ "${DXCA_EXPERIMENT_UNIX_ARCH:-}" == "x86_64" && -d "$root/lib/wine/x86_64-unix" ]]; then
    printf '%s\n' "$root/lib/wine/x86_64-unix"
  elif [[ -d "$root/lib/wine/aarch64-unix" ]]; then
    printf '%s\n' "$root/lib/wine/aarch64-unix"
  elif [[ -d "$root/lib/wine/x86_64-unix" ]]; then
    printf '%s\n' "$root/lib/wine/x86_64-unix"
  fi
}

dxca_exp_winctl_binary() {
  if [[ -n "${DXCA_EXPERIMENT_WINCTL_BIN:-}" && -f "$DXCA_EXPERIMENT_WINCTL_BIN" ]]; then
    printf '%s\n' "$DXCA_EXPERIMENT_WINCTL_BIN"
    return 0
  fi
  local arch=x64
  if [[ "$(dxca_exp_wine_unix_dir)" == */aarch64-unix ]]; then
    arch=x86
  fi
  local cand
  for cand in \
    "$dxca_exp_repo_root/experiments/apps/tool-winctl/tool-winctl-$arch.exe" \
    "${DXCA_EXPERIMENT_DXMT9_ROOT:-$dxca_exp_repo_root/../../dxmt9}/experiments/apps/tool-winctl/tool-winctl-$arch.exe"; do
    if [[ -f "$cand" ]]; then
      printf '%s\n' "$cand"
      return 0
    fi
  done
  return 1
}

dxca_exp_configure_wine() {
  local root=${DXCA_EXPERIMENT_WINE_ROOT:-}
  if [[ -z "$root" || "$(dxca_exp_wine_unix_dir)" != */aarch64-unix ]]; then
    return 0
  fi
  # macOS SIP strips DYLD_* across /bin/bash; restore for ARM64 Hadron Wine.
  export DYLD_FALLBACK_LIBRARY_PATH="$root/ext/lib"
  export DYLD_LIBRARY_PATH="$root/lib/wine/aarch64-unix"
  export WINELOADER="${DXCA_EXPERIMENT_WINE_BIN:-$root/bin/wine}"
  export WINESERVER="$root/bin/wineserver"
  export WINEARCH=win64
  export WINEMSYNC="${WINEMSYNC:-0}"
  export WINEESYNC="${WINEESYNC:-0}"
  export FEX_DISKCACHE="${FEX_DISKCACHE:-0}"
  export FEX_DISKCACHEMAXFILESIZE="${FEX_DISKCACHEMAXFILESIZE:-4294967296}"
}

dxca_exp_configure_wine

dxca_exp_run_wine_binary() {
  dxca_exp_require_var DXCA_EXPERIMENT_WINE_BIN
  dxca_exp_require_var DXCA_EXPERIMENT_PREFIX
  dxca_exp_require_var DXCA_EXPERIMENT_BINARY

  local binary=${1:-"$DXCA_EXPERIMENT_BINARY"}
  shift || true
  local dll_overrides=${DXCA_EXPERIMENT_DLL_OVERRIDES:-${WINEDLLOVERRIDES:-}}
  local workdir=${DXCA_EXPERIMENT_WORKDIR:-$(dirname -- "$binary")}
  local wine_unix_dir
  wine_unix_dir=$(dxca_exp_wine_unix_dir)
  local dyld_library_path=${DYLD_LIBRARY_PATH:-}
  if [[ -n "$wine_unix_dir" && "$dyld_library_path" != *"$wine_unix_dir"* ]]; then
    dyld_library_path="$wine_unix_dir${dyld_library_path:+:$dyld_library_path}"
  fi

  dxca_exp_log "running app=${DXCA_EXPERIMENT_APP:-unknown} leg=${DXCA_EXPERIMENT_LEG:-dxca} bin=$binary"
  (
    cd "$workdir"
    WINEPREFIX="$DXCA_EXPERIMENT_PREFIX" \
    WINEDLLOVERRIDES="$dll_overrides" \
    WINEDEBUG="${WINEDEBUG:--all}" \
    DYLD_LIBRARY_PATH="$dyld_library_path" \
    "$DXCA_EXPERIMENT_WINE_BIN" "$binary" "$@"
  )
}
