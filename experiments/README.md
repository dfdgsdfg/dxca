# dxca Experiments & Wild Audio Harness

`experiments/CATALOGUE.toml` lists runnable native audio benchmarks, Wine WoW64 PE probes/harnesses, and external wild benchmarks paired with per-app launcher scripts under `experiments/launchers/`.

## Directory Layout

| Path | Committed? | Purpose |
|---|---|---|
| `CATALOGUE.toml` | yes | Manifest of every native, probe/harness, and external wild experiment. |
| `launchers/` | yes | Per-app wild benchmark launcher scripts (`common.sh`, `3dmark_lane_presets.sh`, `app-*.sh`). |
| `apps_3rd/` | no (ignored) | Optional local external wild installs (defaults resolve sibling `../../dxmt9/experiments/apps_3rd/` or `DXCA_*_APP_DIR`). |
| `prefixs/` | no (ignored) | Optional persistent Wine prefixes (auto temp prefixes live under ignored `tmp/prefixes/dxca-exp-*`). |
| `output/` | partial (`.gitkeep`) | Captured logs, `ab_summary.json`, WAV taps, Perfetto JSON traces, and `xctrace` bundles. |

## Usage

```sh
# Validate catalogue and list registered workloads (or only wild titles)
scripts/run_python.sh scripts/run_apps/run_experiment.py --check-catalogue
scripts/run_python.sh scripts/run_apps/run_experiment.py --list
scripts/run_python.sh scripts/run_apps/run_experiment.py --list --wild-only

# Inspect a wild launch plan without creating prefixes or launching Wine
scripts/run_python.sh scripts/run_apps/run_experiment.py \
  --app app-xaudio2-heaven-bench --mode ab --tap-wav --dry-run

# Run a Wine OpenAL EFX probe with automatic stage -> run -> unstage + WAV & trace capture
scripts/run_python.sh scripts/run_apps/run_experiment.py \
  --app probe-openal-x86 --mode dxca --tap-wav --trace-json

# Run a baseline vs dxca A/B wild benchmark (example: Unigine Heaven XAudio2 or FFXI DirectSound)
scripts/run_python.sh scripts/run_apps/run_experiment.py \
  --app app-xaudio2-heaven-bench --mode ab --tap-wav --trace-json
scripts/run_python.sh scripts/run_apps/run_experiment.py \
  --app app-dsound-ffxi-bench3 --mode ab --tap-wav

# Clean up stale temporary Wine prefixes left by interrupted runs
scripts/run_python.sh scripts/tools/cleanup_dxca_temp_prefixes.py --dry-run
scripts/run_python.sh scripts/tools/cleanup_dxca_temp_prefixes.py --all

# Summarize captured WAV / Perfetto / metrics artifacts
scripts/run_python.sh agents/skills/audiotrace/scripts/analyze_audiotrace.py bundle experiments/output/<run>
```

## Registered Wild Audio Targets

| App | Primary Audio APIs | Launcher Knobs |
|---|---|---|
| `app-openal-stkcop-bench` | OpenAL 1.1 + EAX 2.0 + EFX | `DXCA_STKCOP_LANE`, `DXCA_STKCOP_SND_EFX`, `DXCA_STKCOP_SND_TARGETS` |
| `app-dsound-sfiv-bench` | DirectSound 8 (CRI ADX) | `DXCA_SFIV_LAUNCH=direct\|menu\|auto`, `DXCA_SFIV_RESOLUTION` |
| `app-openal-heaven-bench` | OpenAL 1.1 (Unigine 4.0) | `DXCA_HEAVEN_LAUNCH`, `DXCA_HEAVEN_QUALITY`, `DXCA_HEAVEN_SOUND_APP=openal` |
| `app-xaudio2-heaven-bench` | XAudio2 2.7 + X3DAudio 1.7 | `DXCA_HEAVEN_LAUNCH`, `DXCA_HEAVEN_QUALITY`, `DXCA_HEAVEN_SOUND_APP=xaudio2` |
| `app-openal-valley-bench` | OpenAL 1.1 (Unigine 1.0) | `DXCA_VALLEY_LAUNCH`, `DXCA_VALLEY_QUALITY`, `DXCA_VALLEY_SOUND_APP=openal` |
| `app-xaudio2-valley-bench` | XAudio2 2.7 + X3DAudio 1.7 | `DXCA_VALLEY_LAUNCH`, `DXCA_VALLEY_QUALITY`, `DXCA_VALLEY_SOUND_APP=xaudio2` |
| `app-dsound-ffxi-bench3` | DirectSound 8 + WinMM | `DXCA_FFXI_BENCH_MODE=high\|low` |
| `app-xaudio2-ffxiv-arr-bench` | XAudio2 + DirectSound + WASAPI/WinMM | `DXCA_FFXIV_ARR_PRESET=standard\|high\|maximum` |
| `app-dsound-tlr-bench` | OpenAL + Miles/DirectSound 8 + XACT | `DXCA_TLR_LAUNCH=auto\|menu` (uses `tool-winctl`) |
| `app-dsound-3dmark03` | FMOD -> DirectSound 8 + WinMM | `DXCA_3DMARK03_LANE=sound\|gt1..gt4\|score\|all` |

See `DXCA_WINE_ROOT`, `DXCA_WINE_PREFIX`, `DXCA_DXMT9_ROOT`, `DXCA_WINCTL_BIN`, and per-app `DXCA_*_APP_DIR` overrides in `scripts/run_apps/run_experiment.py --help`.
