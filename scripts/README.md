# Scripts Inventory

Repository automation scripts executed via `scripts/run_python.sh` (uv-owned Python) or POSIX shell:

| Path | Role |
|---|---|
| `scripts/run_python.sh` | Single entry point for running Python inside the locked uv environment. |
| `scripts/codegen/gen_wine_bridge.py` | Generates `dxca_bridge_ops.generated.h` / `dxca_bridge_table.generated.h` and `DXCA_WINEDXCA_CALL_ABI_HASH` from `include/dxca/*.h`. |
| `scripts/check/audit_python_environment.py` | Verifies `.python-version`, `.mise.toml`, `pyproject.toml`, `uv.lock`, and `.venv` parity. |
| `scripts/check/audit_specs_hygiene.py` | Audits `specs/` filenames, YAML frontmatter, relative Markdown links, `specs/index.md` coverage, untracked plans, `log.md` ADR grammar, and `gap.md` rules. |
| `scripts/check/audit_code_style.py` | Audits `include/`, `src/`, `tests/` for LF, no tabs/trailing spaces, `#pragma once`, and clean-room license compliance. |
| `scripts/check/audit_pe_boundary.py` | Fails if PE/shared headers include CoreAudio/AudioToolbox/ObjC frameworks. |
| `scripts/check/audit_rt_symbols.py` | Audits compiled RT DSP targets via `nm -u` for forbidden malloc/lock/ObjC/stdio symbols. |
| `scripts/check/audit_winedxca_install_names.py` | Verifies `winedxca.so` `otool -L` dylib dependencies once unixlib targets exist. |
| `scripts/check/verify_tla.sh` | Verifies TLA+ inventory parity and runs TLC on safety and counterexample configs. |
| `agents/skills/audioprobe/scripts/probe_pe_audio.py` | Tier-1 PE32/PE32+ audio import, string, GUID, and COM vtable probe (`dxca-audioprobe-pe-spec`). |
