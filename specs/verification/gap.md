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
| TLA+ live Ephyra replay driver | `R-VERIF-1.1`–`1.3` | partial | 10-config TLC suite, Ephyra C++ replay, Cargo PBT, real `AudioSession` byte-ring PBT (`dxca-runtime-ring-prop-spec`), and real `hunt_temporal.py` (`dxca-runtime-hunt`) pass; wiring `winedxca.so` ring state into Ephyra Phase 2 `dsound` counters remains. |
| RT symbol & alloc-guard full target sweep | `R-VERIF-2.1`–`2.2` | partial | `audit_rt_symbols.py`, `dxca_rt_guard`, `dxca-mixer-efx-prop-spec`, and `dxca-runtime-ring-prop-spec` verify zero RT violations in `dxca_dsp_rt`; Phase 2 `dsound`/live `AUHAL` unit coverage pending. |
