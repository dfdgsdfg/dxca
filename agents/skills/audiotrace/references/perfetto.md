# `RtTraceRing` Chrome/Perfetto JSON Recipe (`DXCA_TRACE_PATH`)

## 1. Capture Live `AUHAL` Spans

Set `DXCA_TRACE_PATH` before initializing `winedxca` / `AudioSession` (or pass `--trace-json` to `scripts/run_apps/run_experiment.py`):

```sh
DXCA_TRACE_PATH=traces/dxca_trace.json /path/to/wine probe.exe
```

`AudioSession::rtRenderTrampoline` records lock-free `auhal` Begin (`B`) and End (`E`) events into the 256-slot `RtTraceRing` using `CLOCK_UPTIME_RAW` nanoseconds without allocating or taking locks. The non-RT control thread drains events to JSON (`traceEvents`) and emits:
- `category="auhal"` (`name="ev_1"`): per-block `renderBlock` duration (`arg0=frameCount`, `arg1=elapsedNs`).
- `category="epoch"` (`name="ev_2"`): control-thread slab reclamation bursts (`arg0=reclaimedNow`, `arg1=pendingRetired`).
- `category="ring"` (`name="ev_99"`): teardown summary instant (`arg0=rtTraceRing.droppedCount()`, `arg1=totalReclaimedSlabs`).

## 2. Inspect Budget & Drops

Default period budget is `256 frames / 48000 Hz = 5333.3 us` (override with `--budget-us` if `DXCA_PERIOD_FRAMES` or host sample rate differs):

```sh
scripts/run_python.sh agents/skills/audiotrace/scripts/analyze_audiotrace.py \
  perfetto traces/dxca_trace.json --budget-us 5333.3 --json
```

Any `over_budget_count > 0` or `dropped_events > 0` warrants investigating host load or increasing `DXCA_PERIOD_FRAMES`.
