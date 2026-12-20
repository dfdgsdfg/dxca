---
type: "Spec Gap"
title: "Verification Gaps"
description: "Active implementation and evidence gaps for first-class formal verification, reflection, @formal-binding, and CI strictness."
tags: [specs, verification, gap]
---

# Verification Gaps

Active divergences against [requirements](requirements.md) and [spec](spec.md).

| Gap | Requirements | Status | Missing work / evidence |
|---|---|---|---|

No active gaps: all 23 TLA+ TLC configs (`9 safety + 3 progress + 11 counterexamples`), live 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle replay (`verify_tla_prop_binding.py --strict`), 15 `DxcaCore` Lean 4 modules (`210` core-axiom theorems, 100% public coverage, zero `sorryAx`), Tier 1 Lean->C++23 `dxca_cpp_fn%` reflection (`id_space`, `pcm_format`, `midi_tables`, `wire_validate`, `frontend_math` — `50` `@lean-extracted` functions with transitive runtime reachability + `dxca-lean-tables-check`), 5/5 `control_ring_table.toml` SSOT sync, 41 `@formal-binding` files covering 22/22 `F-<DOMAIN>-*` obligations (`dxca-formal-binding-audit`), fail-closed `--strict` CI gates (`cli.py all --strict`, `verify_lean_core.sh`, `verify_tla.sh`, `verify_tla_prop_binding.py`, `gen_lean_tables.sh`), 9 Ephyra PBT drivers with deterministic `action:arg` replay & `hunt_ephyra.py`, Lean-verified `hunt_temporal`, and `_dxcaAudioHalRenderCallback` + `_dxcaAudioHalInputCallback` RT symbol audits are verified.
