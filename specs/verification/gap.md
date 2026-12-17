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
| TLA+ models & C++ counterexample binding | `R-VERIF-1.1`–`1.3` | partial | 10-config TLC suite, Ephyra C++ replay, and Cargo PBT active; live `winedxca.so` ring binding pending. |
| RT symbol & alloc-guard audits | `R-VERIF-2.1`–`2.2` | partial | `audit_rt_symbols.py` and `dxca_rt_guard` pass on stub; full `AUHAL`/DSP targets missing. |
