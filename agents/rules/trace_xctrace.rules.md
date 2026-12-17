---
description: xctrace collection, bounded lifecycle, and XML export rules for dxca audio profiling
paths:
  - "scripts/run_apps/**"
  - "agents/skills/audiotrace/**"
globs: "agents/skills/audiotrace/**"
alwaysApply: false
---

# xctrace Collection and Export Rules

`xcrun xctrace` is the Instruments CLI on macOS. Use it for host CPU hotspot and scheduler-wait triage before adding temporary hot-path timers to `MixerRt`, `AuhalOutput`, or `winedxca.so`.

## Prefer xctrace Before Custom Hot-Path Probes

- Reach for `Time Profiler` or `System Trace` first when attributing:
  - `MixerRt::renderBlock`, EFX biquad/reverb cost, and resampler overhead,
  - CoreAudio `HALB_IOThread` / `AURemoteIO` callback behavior vs Wine control-thread wakes,
  - FEX/Wine guest CPU vs `winedxca.so` native macOS CPU time.
- Keep A/B qualification runs (`DXCA_METRICS=1`) separate from `xctrace` profiling runs so profiler sampling does not perturb benchmark comparisons.

## Preflight and Bounded Recording

- Verify full Xcode is selected (`xcrun xctrace version`) before invoking `record`; Command Line Tools alone do not include Instruments templates.
- Always pass an explicit `--time-limit` (e.g., `5s`–`15s`), `--no-prompt`, and a unique gitignored `--output` path under `traces/` or `experiments/output/`.
- Preserve stderr, exit status, and raw `.trace` bundles when diagnosing failures; an empty trace or denied collector is not zero CPU cost.

## Export and Interpretation

- Export `--toc` first (`xcrun xctrace export --input <run.trace> --toc`), confirm the schema name (`time-profile`, `time-sample`), then export the XML table (`--xpath '/trace-toc/run[@number="1"]/data/table[@schema="time-profile"]'`).
- Analyze exported XML through `agents/skills/audiotrace/scripts/analyze_audiotrace.py xctrace`, which resolves `id`/`ref` XML backreferences and explicitly flags zero-row or unsymbolicated runs.
