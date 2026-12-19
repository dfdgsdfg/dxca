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

No active gaps: all 23 TLA+ TLC configs (`9 safety + 3 progress + 11 counterexamples`), live 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle replay (`verify_tla_prop_binding.py --strict`), 15 `DxcaCore` Lean 4 modules (`192` core-axiom theorems, zero `sorryAx`), Tier 1 Lean->C++23 `*.generated.hpp` reflection (`id_space`, `pcm_format`, `midi_tables` + `dxca-lean-tables-check`), 17 `@formal-binding` headers covering 22/22 `F-<DOMAIN>-*` obligations (`dxca-formal-binding-audit`), `--strict` CI gates (`verify_lean_core.sh`, `verify_tla.sh`, `verify_tla_prop_binding.py`, `gen_lean_tables.sh`), 9 Ephyra PBT drivers & `hunt_ephyra.py`, Lean-verified `hunt_temporal`, and `_dxcaAudioHalRenderCallback` RT symbol audits are verified.
