#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-2.1-or-later
# S.T.A.L.K.E.R.: Call of Pripyat Benchmark 1.6.02 (OpenAL 1.1 + EAX 2.0 + EFX).
#
# Env knobs:
#   DXCA_STKCOP_LANE         day | night | rain | sunshafts   (default day)
#   DXCA_STKCOP_PRESET       minimum|low|default|high|extreme|ultra (default high)
#   DXCA_STKCOP_RENDERER     renderer token                   (default renderer_r2.5)
#   DXCA_STKCOP_VID_MODE     WxH                              (default 1280x720)
#   DXCA_STKCOP_SND_EFX      on | off                         (default on)
#   DXCA_STKCOP_SND_TARGETS  4..32 voice cap                  (default 32)
#   DXCA_STKCOP_EXTRA_ARGS   extra xrEngine.exe args          (default "-max-threads 2")
set -euo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$script_dir/common.sh"

dxca_exp_require_var DXCA_EXPERIMENT_APP_ROOT
dxca_exp_require_var DXCA_EXPERIMENT_BINARY
dxca_exp_require_var DXCA_EXPERIMENT_PREFIX

app_root="$DXCA_EXPERIMENT_APP_ROOT/app"
redist_dir="$DXCA_EXPERIMENT_APP_ROOT/redist"

lane=${DXCA_STKCOP_LANE:-day}
preset=${DXCA_STKCOP_PRESET:-high}
renderer=${DXCA_STKCOP_RENDERER:-renderer_r2.5}
vid_mode=${DXCA_STKCOP_VID_MODE:-1280x720}
snd_efx=${DXCA_STKCOP_SND_EFX:-on}
snd_targets=${DXCA_STKCOP_SND_TARGETS:-32}
extra_args_str=${DXCA_STKCOP_EXTRA_ARGS--max-threads 2}

case "$lane" in
  day)       test_file="dayBenchmark.test" ;;
  night)     test_file="NightBenchmark.test" ;;
  rain)      test_file="RainBenchmark.test" ;;
  sunshafts) test_file="SunShaftsBenchmark.test" ;;
  *) echo "[stkcop] invalid DXCA_STKCOP_LANE '$lane'" >&2; exit 2 ;;
esac
case "$snd_efx" in
  on|off) ;;
  *) echo "[stkcop] DXCA_STKCOP_SND_EFX must be on or off" >&2; exit 2 ;;
esac
if [[ -n "$snd_targets" ]] && ! [[ "$snd_targets" =~ ^([4-9]|[12][0-9]|3[0-2])$ ]]; then
  echo "[stkcop] DXCA_STKCOP_SND_TARGETS must be 4..32 or empty" >&2
  exit 2
fi

result_file="${lane}benchmark.result"
rspec="$app_root/BenchCfg/rspec_${preset}.ltx"
if [[ ! -f "$rspec" ]]; then
  echo "[stkcop] missing preset file: $rspec" >&2
  exit 2
fi

# Serialize access to shared app config files and restore exact prior bytes on exit.
config_lock="$app_root/.dxca-experiment-config-lock"
if ! mkdir "$config_lock"; then
  echo "[stkcop] shared app is locked ($config_lock)" >&2
  exit 2
fi
touch "$config_lock/started"
app_files=(_appdata_/test.ltx _appdata_/user.ltx "_appdata_/$test_file" "_appdata_/$result_file")

backup_app_file() {
  local src="$app_root/$1" dst="$config_lock/$1"
  if [[ -e "$src" || -L "$src" ]]; then
    mkdir -p "$(dirname -- "$dst")"
    cp -pP -- "$src" "$dst"
  fi
}

restore_app_files() {
  local rel src dst
  for rel in "${app_files[@]}"; do
    src="$config_lock/$rel"
    dst="$app_root/$rel"
    if [[ -e "$src" || -L "$src" ]]; then
      mkdir -p "$(dirname -- "$dst")"
      cp -pP -- "$src" "$dst"
    else
      rm -f -- "$dst"
    fi
  done
  rm -rf -- "$config_lock"
}

collect_results() {
  local appdata="$app_root/_appdata_"
  local out_dir=${DXCA_EXPERIMENT_OUTPUT_DIR:-}
  [[ -n "$out_dir" ]] || return 0
  mkdir -p "$out_dir"
  [[ -f "$appdata/user.ltx" ]] && cp "$appdata/user.ltx" "$out_dir/stkcop-after-run.ltx" || true
  if [[ -s "$appdata/$result_file" && ! -L "$appdata/$result_file" ]]; then
    cp "$appdata/$result_file" "$out_dir/" || true
    echo "[stkcop] result: $result_file"
  fi
  local logf
  for logf in "$appdata"/logs/xray_*.log; do
    if [[ -s "$logf" && ! -L "$logf" && "$logf" -nt "$config_lock/started" ]]; then
      cp "$logf" "$out_dir/xray_engine.log" || true
    fi
  done
}

cleanup() {
  collect_results || true
  restore_app_files || true
}
trap cleanup EXIT

for rel in "${app_files[@]}"; do
  backup_app_file "$rel"
done

# Stage native d3dx9 / D3DCompiler_42 redist DLLs when present.
if [[ -d "$redist_dir" && -d "$DXCA_EXPERIMENT_PREFIX/drive_c/windows/syswow64" ]]; then
  syswow64="$DXCA_EXPERIMENT_PREFIX/drive_c/windows/syswow64"
  for dll in "$redist_dir"/*.dll; do
    [[ -f "$dll" ]] || continue
    base=$(basename -- "$dll")
    if [[ ! -f "$syswow64/$base" ]] || head -c 200 "$syswow64/$base" | grep -aq "Wine builtin DLL"; then
      cp "$dll" "$syswow64/$base"
    fi
  done
fi

appdata="$app_root/_appdata_"
mkdir -p "$appdata"
if [[ ! -e "$appdata/$test_file" && ! -L "$appdata/$test_file" ]]; then
  cp "$DXCA_EXPERIMENT_APP_ROOT/commondocs/CallOfPripyatBench/_appdata_/$test_file" "$appdata/$test_file"
fi
{
  cat "$app_root/BenchCfg/base.cfg"
  echo
  cat "$rspec"
  printf 'renderer %s\nrs_fullscreen off\nvid_mode %s\nsnd_efx %s\n' "$renderer" "$vid_mode" "$snd_efx"
  if [[ -n "$snd_targets" ]]; then
    printf 'snd_targets %s\n' "$snd_targets"
  fi
} > "$appdata/test.ltx"
cp "$appdata/test.ltx" "$appdata/user.ltx"

if [[ -n "${DXCA_EXPERIMENT_OUTPUT_DIR:-}" ]]; then
  mkdir -p "$DXCA_EXPERIMENT_OUTPUT_DIR"
  cp "$appdata/test.ltx" "$DXCA_EXPERIMENT_OUTPUT_DIR/stkcop-requested.ltx"
fi

echo "[stkcop] config: lane=$lane preset=$preset renderer=$renderer vid_mode=$vid_mode snd_efx=$snd_efx snd_targets=${snd_targets:-default}"

cop_args=(-ltx test.ltx -silent_error_mode -openautomate "$test_file" -nojit)
if [[ -n "$extra_args_str" ]]; then
  read -r -a extra_arr <<< "$extra_args_str"
  cop_args+=("${extra_arr[@]}")
fi

export DXCA_EXPERIMENT_WORKDIR="$app_root"
export DXCA_EAX="${DXCA_EAX:-1}"
dxca_exp_run_wine_binary "$DXCA_EXPERIMENT_BINARY" "${cop_args[@]}" "$@"
