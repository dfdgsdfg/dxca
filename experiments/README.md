# dxca Experiments & A/B Runner

`experiments/CATALOGUE.toml` lists runnable native audio benchmarks, Wine WoW64 PE probes/PBT drivers, and external wild benchmarks. Generated logs, WAV taps, Perfetto traces, and `.trace` captures go under gitignored `experiments/output/`.

## Usage

```sh
# Validate catalogue and list registered workloads
scripts/run_python.sh scripts/run_apps/run_experiment.py --check-catalogue
scripts/run_python.sh scripts/run_apps/run_experiment.py --list

# Run a Wine OpenAL EFX probe with automatic stage -> run -> unstage + WAV & trace capture
scripts/run_python.sh scripts/run_apps/run_experiment.py \
  --app probe-openal-x86 --mode dxca --tap-wav --trace-json

# Run a one-command baseline vs dxca A/B benchmark
scripts/run_python.sh scripts/run_apps/run_experiment.py \
  --app bench-openal-efx-32 --mode ab

# Summarize captured WAV / Perfetto / metrics artifacts
scripts/run_python.sh agents/skills/audiotrace/scripts/analyze_audiotrace.py bundle experiments/output/<run>
```

See `DXCA_WINE_ROOT`, `DXCA_WINE_PREFIX`, and `DXCA_COP_APP_DIR` overrides in `scripts/run_apps/run_experiment.py --help`.
