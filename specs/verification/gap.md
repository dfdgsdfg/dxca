---
type: "Spec Gap"
title: "Verification Gaps"
description: "Active implementation and evidence gaps for TLA+ models and RT-safety audits."
tags: [specs, verification, gap]
---

# Verification Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|

No active gaps: all 23 TLA+ TLC configs (`9 safety + 3 progress + 11 counterexamples`), live 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle counterexample bindings (`control_ring`, `epoch`, `dsound_circular_cursor`, `capture_ring`, `hot_switch`, `wasapi_ring`, `asio_pump`, `midi_in_fifo`, `xaudio2_graph`), 9 Ephyra Rust PBT drivers & `hunt_ephyra.py` targets, unbounded Lean 4 `DxcaCore` proof suite (`192` core-axiom theorems across 15 modules, zero `sorryAx`, `dxca-verify-lean-core` + `dxca-core-lean-differential-spec`), `_dxcaAudioHalRenderCallback` RT symbol audit (`dxca-rt-symbols-audit`), debug `dxca_rt_alloc_guard`, and real `AudioSession`/`dxca-frontends-prop-spec` PBT + Lean-verified `hunt_temporal` (`ring-doorbell`, `epoch-reclaim`, `runtime-{ring-wrap,epoch-efx,asio-pump,wasapi-xaudio2}`) are verified.
