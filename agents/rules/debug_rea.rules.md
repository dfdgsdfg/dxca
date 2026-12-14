---
description: REA and audioprobe workflow for understanding target Windows audio usage without violating clean-room LGPL-2.1-or-later licensing
paths:
  - "experiments/**/*"
  - "specs/**/*"
alwaysApply: false
---

# Target Audio Application Analysis (`audioprobe` + `REA`)

Use two-tier static analysis to inspect how target Windows games invoke `OpenAL32.dll`, `dsound.dll`, `mmdevapi.dll`, `xaudio2_*.dll`, or `winmm.dll`.

## Two-Tier Workflow

1. **Tier 1 (`audioprobe`, seconds, zero decompiler startup):**
   Run `scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py` (`preflight`, `scan-audio`, `decode-slot`, `disasm`) to locate the owning audio DLL (for example `xrSound.dll` rather than a launcher `.exe`), imported audio symbols, extension/device strings, COM IIDs, and EAX property-set GUIDs.
2. **Tier 2 (`rea` + Ghidra, bounded decompilation):**
   Escalate to `rea` (`rea-agents` + Ghidra) only when control flow, struct layouts, or undocumented EAX/driver fallback branches cannot be resolved by Tier 1.

## Clean-Room LGPL-2.1-or-later & Evidence Rules

- **Behavioral evidence only:** Target disassembly and decompiled pseudocode MUST be used solely as behavioral evidence (to derive specs, unit tests, and clean-room LGPL-2.1-or-later code). **Never** decompile-and-translate Microsoft `dsound.dll`, Creative `OpenAL32.dll`, or proprietary game DLLs into `dxca`.
- **Keep raw dumps untracked:** Save raw REA JSON or disassembly excerpts under ignored `experiments/output/rea/` or `tmp/`; never commit target executables or bulk decompiler output.
- **Correlate statically found paths with runtime checks:** Confirm whether discovered branches actually execute using `DXCA_METRICS=1`, `DXCA_TAP_WAV_PATH`, or `xctrace`.
