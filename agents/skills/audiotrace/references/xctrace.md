# `xctrace` Recipe (CPU & Scheduler Triage)

## 1. Record a Bounded Capture

Use `run_experiment.py --xctrace` or run directly against the Wine workload under a bounded limit:

```sh
xcrun xctrace version
xcrun xctrace record \
  --template "Time Profiler" \
  --time-limit 8s \
  --no-prompt \
  --output traces/cop-time-profile.trace \
  --launch -- /path/to/wine /path/to/app.exe
```

## 2. Export TOC and `time-profile` XML

```sh
xcrun xctrace export --input traces/cop-time-profile.trace --toc --output traces/toc.xml
xcrun xctrace export \
  --input traces/cop-time-profile.trace \
  --xpath '/trace-toc/run[@number="1"]/data/table[@schema="time-profile"]' \
  --output traces/time-profile.xml
```

## 3. Summarize Audio Symbols

```sh
scripts/run_python.sh agents/skills/audiotrace/scripts/analyze_audiotrace.py \
  xctrace traces/time-profile.xml --process wine --json
```

Check `coverage.zero_rows` and `coverage.unsymbolicated_weight_ms` before drawing conclusions.
