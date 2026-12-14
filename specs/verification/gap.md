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
| TLA+ ring, cursor & epoch models | `R-VERIF-1.1` | not started | `.tla` specs, `.cfg` models, negative controls, and `verify_tla.sh` missing. |
| RT symbol & alloc-guard audits | `R-VERIF-2.1`–`2.2` | not started | Callgraph/symbol audit script and `dxca_rt_alloc_guard` hook missing. |
