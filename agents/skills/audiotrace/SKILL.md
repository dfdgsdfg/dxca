---
name: audiotrace
description: Profile and qualify dxca audio workloads using Instruments xctrace Time Profiler, Unix RtTraceRing Chrome/Perfetto JSON spans (DXCA_TRACE_PATH), and ring-buffered post-mix WAV taps (DXCA_TAP_WAV_PATH). Use for CPU hotspot triage, AUHAL IOProc jitter/budget checks, and glitch/underrun audio verification.
---

# Audio Tracing & Verification (`audiotrace`)

Use this workflow to answer three questions cleanly without guessing:
1. Where is CPU / thread wait time spent across Wine PE, FEX, `winedxca.so`, and CoreAudio?
2. Did `AudioSession::rtRenderTrampoline` stay inside the `AUHAL` period budget with zero `RtTraceRing` overflow?
3. Is post-mix PCM output (`DXCA_TAP_WAV_PATH`) clean, non-silent, unclipped, and glitch-free with active EFX tails?

Run all helpers from the repository root via `scripts/run_python.sh`.

## Choose the Observation

| Question | Signal | Read Before Using |
|---|---|---|
| Where are CPU hotspots or Wine/FEX vs CoreAudio waits? | `xcrun xctrace` `Time Profiler` XML | [xctrace rules](../../rules/trace_xctrace.rules.md), [xctrace recipe](references/xctrace.md) |
| What is the `AUHAL` render-block latency distribution (`p50`/`p95`/`p99`/`max`)? | `DXCA_TRACE_PATH` JSON (`RtTraceRing`) | [Perfetto rules](../../rules/trace_perfetto.rules.md), [Perfetto recipe](references/perfetto.md) |
| Does post-mix audio clip, drop, DC-offset, or go silent? | `DXCA_TAP_WAV_PATH` PCM16 WAV | [WAV tap recipe](references/wav-tap.md) |
| Summarize an `experiments/output/<run>` directory in one call? | `analyze_audiotrace.py bundle` | Recipes above |

## Quick Usage

```sh
scripts/run_python.sh agents/skills/audiotrace/scripts/analyze_audiotrace.py wav experiments/output/run/dxca_tap.wav --json
scripts/run_python.sh agents/skills/audiotrace/scripts/analyze_audiotrace.py perfetto experiments/output/run/dxca_trace.json --budget-us 5333.3 --json
scripts/run_python.sh agents/skills/audiotrace/scripts/analyze_audiotrace.py xctrace experiments/output/run/time-profile.xml --json
scripts/run_python.sh agents/skills/audiotrace/scripts/analyze_audiotrace.py bundle experiments/output/run
```

## Constraints & Self-Test

- Never enable `-Ddxca_perfetto=true` on Windows PE cross-builds; `RtTraceRing` lives strictly in host Unix code.
- Never place raw `.trace`, `.json` traces, or `.wav` taps in committed directories; store them under gitignored `traces/` or `experiments/output/`.
- Unit tests live in `tests/native/scripts/test_analyze_audiotrace.py` and run via `meson test -C build dxca-audiotrace-spec`.
