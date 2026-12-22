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

No active gaps: all 37 TLA+ TLC configs (`14 safety + 3 progress + 20 counterexamples`), live 9/9 `TLA+ <-> C++ <-> Lean 4` tri-oracle replay (`verify_tla_prop_binding.py --strict`), 32 `DxcaCore` Lean 4 modules (`736` core-axiom theorems including negative-control proofs and Jury/FDN RT DSP stability bounds, 100% public coverage, zero `sorryAx`), Tier 1 Lean->C++23 `dxca_cpp_fn%` reflection (`12` Lean->C++23 headers + `abi_constants_check.generated.hpp`, `435` `@lean-extracted` functions with transitive runtime reachability + `dxca-lean-tables-check`), `229` SDK-verified ABI constants across `7` domains (`formal/specs/abi_constants.toml` -> `AbiConstants.lean` + `abi_constants_check.generated.hpp` verified against real Windows SDK headers), `14/14` bidirectional `protocol_tables.toml` TLA+<->C++ production-coupled tables, `formal/MANIFEST.toml` `bound_sources` SSOT driving `60` `@formal-binding` files covering `34/34` `F-<DOMAIN>-*` obligations and `10/10` API semantic domains (`dxca-formal-binding-audit`), PE export ABI manifest & `swprintf` import audit (`dxca-pe-exports-audit`, 38 `.def`/`.def.in` files, 300 exports), Lean differential replay (`dxca-core-lean-differential-spec` including live `MixerRt` voice queue, live byte-buffer `SharedControlRing`, real WBND/SDBK/XGSF/SMF/DXHR v1·DXH2 v2 binary-parser mutation checks, and RT DSP stability suite in `dsp_differential_spec`), fail-closed `--strict` CI gates (`cli.py all --strict`, `verify_lean_core.sh`, `verify_tla.sh`, `verify_tla_prop_binding.py`, `gen_lean_tables.sh`), 9 Ephyra PBT drivers with deterministic `action:arg` replay & `hunt_ephyra.py`, Lean-verified `hunt_temporal`, and `_dxcaAudioHalRenderCallback` + `_dxcaAudioHalInputCallback` RT symbol audits are verified.
