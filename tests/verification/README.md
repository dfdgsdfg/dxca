# `tests/verification/`

Cross-cutting formal-bound verification (`R-VERIF-5.4`).

| Pillar | Status | Role |
|---|---|---|
| `property/` | active | Valid-grammar Lean 4 executable oracle ↔ C++ differential spec (`core_lean_differential_spec.cpp` -> `dxca-core-lean-differential-spec`). |
| `seeds/` | active | Reviewed workload `profiles/` (`PROVENANCE.json`, `cop-openal.json`) consumed by temporal hunters. |
| `fuzz/` | active | Opt-in `-Ddxca_ephyra=true` Ephyra Cargo crate & C ABI adapters (`libdxca_ephyra_protocol.dylib`, `protocol_abi.{h,cpp}`, `protocol_smoke.cpp`, `MANIFEST.toml`). |
| `hunt/` | active | Deterministic cost-guided and temporal schedule search (`hunt_ephyra.py`, `hunt_temporal.py`, `runtime_hunt_driver.cpp`). |

Single-domain unit, offline PCM oracle, and PBT (`*_prop_spec.cpp`) specs
remain under `tests/native/<domain>/`. Production code generation belongs
exclusively in `formal/generator/`.
