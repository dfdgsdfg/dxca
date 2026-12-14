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
| TLA+ ring, cursor & epoch models | `R-VERIF-1.1` | partial | `SharedControlRing` and `AudioEpochLifetime` TLA+ + `verify_tla.sh` added; cursor model missing. |
| RT symbol & alloc-guard audits | `R-VERIF-2.1`–`2.2` | partial | `audit_rt_symbols.py` and `dxca_rt_guard` pass on stub; full `AUHAL`/DSP targets missing. |
