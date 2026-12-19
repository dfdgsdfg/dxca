---
type: "Spec Gap"
title: "Verification Gaps"
description: "Active implementation and evidence gaps for first-class formal reflection, @formal-binding, and CI --strict enforcement."
tags: [specs, verification, gap]
---

# Verification Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).
All 23 TLA+ configs, 9/9 live `TLA+ <-> C++ <-> Lean 4` tri-oracle replay, 15
`DxcaCore` Lean modules (`192` core-axiom theorems, zero `sorryAx`), 9 Ephyra
drivers, Lean-checked `hunt_temporal`, and `_dxcaAudioHalRenderCallback` RT
symbol audits are verified; remaining gaps track `R-VERIF-5.*` alignment with
`dxmt9`-grade reflection and CI strictness.

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|
| `@formal-binding` annotations & audit | `R-VERIF-5.2` | planned | Add `@formal-binding` headers (`F-<DOMAIN>-*`, Lean module, TLA+ model) across `src/dxca/protocol/`, `include/dxca/id_space.h`, and domain math headers plus an automated parity check. |
| Tier 1 Lean->C++23 `*.generated.hpp` reflection | `R-VERIF-5.3` | planned | Add `DxcaCore/CodegenMain.lean` + `scripts/codegen/gen_lean_tables.sh --check` emitting checked-in PE-safe `src/dxca/generated/{id_space,pcm_format,midi_tables}.generated.hpp` and wire Meson drift check. |
| `--strict` CI enforcement flags | `R-VERIF-5.6` | planned | Add `--strict` mode (fail on missing `lake`/TLC/Ephyra/oracle or generated drift, never exit `77`) to `verify_lean_core.sh`, `verify_tla.sh`, and `verify_tla_prop_binding.py`. |
