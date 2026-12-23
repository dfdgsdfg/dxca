# Scripts Inventory

Repository automation scripts executed via `scripts/run_python.sh` (uv-owned Python) or POSIX shell:

| Path | Role |
|---|---|
| `scripts/run_python.sh` | Single entry point for running Python inside the locked uv environment. |
| `scripts/codegen/gen_wine_bridge.py` | Generates `dxca_bridge_ops.generated.h` / `dxca_bridge_table.generated.h` and `DXCA_WINEDXCA_CALL_ABI_HASH` from `include/dxca/*.h`. |
| `scripts/codegen/gen_tla_transition_table.py` | Generates or verifies `ControlRingTransitionTable.tla` from `src/dxca/protocol/control_ring_table.inc`. |
| `scripts/check/audit_python_environment.py` | Verifies `.python-version`, `.mise.toml`, `pyproject.toml`, `uv.lock`, and `.venv` parity. |
| `scripts/check/audit_specs_hygiene.py` | Audits `specs/` filenames, YAML frontmatter, relative Markdown links, `specs/index.md` coverage, untracked plans, `log.md` ADR grammar, and `gap.md` rules. |
| `scripts/check/audit_code_style.py` | Audits `include/`, `src/`, `tests/` for LF, no tabs/trailing spaces, `#pragma once`, and clean-room license compliance. |
| `scripts/check/audit_pe_boundary.py` | Fails if PE/shared headers include CoreAudio/AudioToolbox/ObjC frameworks. |
| `scripts/check/audit_rt_symbols.py` | Audits compiled RT DSP/protocol/trace targets via `nm -u` for forbidden malloc/lock/ObjC/stdio symbols. |
| `scripts/check/audit_perf_counter_table.py` | Audits `DxcaMetricsCounters` vs `kDxcaCounterTable` registration parity. |
| `scripts/check/audit_winedxca_install_names.py` | Verifies `winedxca.so` `otool -L` dylib dependencies once unixlib targets exist. |
| `scripts/check/check_ephyra_manifest.py` | Audits `tests/verification/fuzz/MANIFEST.toml` provenance, TLA bindings, and paths. |
| `scripts/check/verify_tla.sh` | Checks transition-table codegen, TLA+ inventory parity, and runs TLC safety/progress/counterexample checks. |
| `scripts/check/verify_tla_prop_binding.py` | Replays TLC counterexample traces against `libdxca_ephyra_protocol.dylib` in safe vs mutant mode. |
| `scripts/check/run_clang_tidy_diff.py` | Runs `clang-tidy` on changed Darwin or PE C/C++/ObjC++ files. |
| `tests/verification/hunt/hunt_temporal.py` | Paired cost-guided temporal schedule search and deterministic report replay (`dxca.temporal.v1`). |
| `scripts/wine/stage_dxca.py` | Stages or restores dxca in a Wine root and optional prefix. `--include-xaudio2` includes X3DAudio and XAPOFX. `--include-xact` selects all available engines, while `--include-xact xactengine2_9.dll` selects just that version. |
| `scripts/perf/summarize_cop_audio_baseline.py` | Summarizes Call of Pripyat `.result` FPS, `1%`/`0.1%` lows, percentiles, hitch counts, and 10 s windows. |
| `agents/skills/audioprobe/scripts/probe_pe_audio.py` | Tier-1 PE32/PE32+ audio import, string, GUID, and COM vtable probe (`dxca-audioprobe-pe-spec`). |

### Recovering legacy Wine backups

If `stage_dxca.py --unstage` reports a missing original for `dsound.dll`,
`dsdmo.dll`, `avrt.dll` or `mmdevapi.dll`, it stops before changing any files.
Retry with a clean copy of the same Wine build. The script reads the matching
architecture from that copy and preserves rejected backups as `.dxca_orig.N`.

```sh
scripts/run_python.sh scripts/wine/stage_dxca.py --wine-root /path/to/wine/dist \
  --prefix /path/to/pfx --unstage --original-wine-root /path/to/clean/dist
```
