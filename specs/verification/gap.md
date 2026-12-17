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
| Full-model TLC JAR run & live `dsound` Ephyra counters | `R-VERIF-1.1`–`1.3` | partial | 14-config TLA+ inventory (`SharedControlRing`, `AudioEpochLifetime`, `AudioCircularCursor`, `SharedCaptureRing`, `AudioHotSwitch`), Ephyra C++ replay, real `AudioSession` PBT (`dxca-runtime-ring-prop-spec`), and `hunt_temporal.py` (`dxca-runtime-hunt`) pass; CI run with `TLA2TOOLS_JAR` and Phase 2 live `dsound` Ephyra counters pending. |
| Live `AUHAL` RT symbol sweep expansion | `R-VERIF-2.1`–`2.2` | partial | `audit_rt_symbols.py`, `dxca_rt_guard`, `dxca-mixer-efx-prop-spec`, and `dxca-runtime-ring-prop-spec` verify zero RT violations in `dxca_dsp_rt` (including `hrtfMode`); full live `AUHAL` IOProc symbol coverage pending. |
