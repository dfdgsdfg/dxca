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

No active gaps: all 23 TLA+ TLC configs (`9 safety + 3 progress + 11 counterexamples`), live 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle replay (`verify_tla_prop_binding.py --strict`), 15 `DxcaCore` Lean 4 modules (`213` core-axiom theorems including negative-control proofs, 100% public coverage, zero `sorryAx`), Tier 1 Lean->C++23 `dxca_cpp_fn%` reflection (`id_space`, `pcm_format`, `midi_tables`, `wire_validate`, `frontend_math` — `50` `@lean-extracted` functions with transitive runtime reachability + `dxca-lean-tables-check`), 5/5 `control_ring_table.toml` SSOT sync, `formal/MANIFEST.toml` `bound_sources` SSOT driving 41 `@formal-binding` files covering 22/22 `F-<DOMAIN>-*` obligations (`dxca-formal-binding-audit`), PE export ABI manifest audit (`dxca-pe-exports-audit`, 38 `.def`/`.def.in` files, 300 exports), 16-suite / 17,253-query Lean differential replay (`dxca-core-lean-differential-spec` including live `MixerRt` voice queue, live byte-buffer `SharedControlRing`, and real WBND/SDBK/XGSF/SMF/DXHR v1·DXH2 v2 binary-parser mutation checks), fail-closed `--strict` CI gates (`cli.py all --strict`, `verify_lean_core.sh`, `verify_tla.sh`, `verify_tla_prop_binding.py`, `gen_lean_tables.sh`), 9 Ephyra PBT drivers with deterministic `action:arg` replay & `hunt_ephyra.py`, Lean-verified `hunt_temporal`, and `_dxcaAudioHalRenderCallback` + `_dxcaAudioHalInputCallback` RT symbol audits are verified.
