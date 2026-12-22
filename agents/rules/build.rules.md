---
description: Build and Wine staging operational rules for dxca
paths:
  - "meson.build"
  - "meson.options"
  - "cross/*.ini"
  - "scripts/**/*"
alwaysApply: false
---

# Build — Operational Rules

## Rule: Python is the uv-owned project environment

`.python-version` pins Python (`3.13.15`), `pyproject.toml` sets `python-preference = "only-managed"`, and `uv.lock` pins dependencies. `.mise.toml` pins `uv` only (never Python). Execute repo Python tools strictly through `scripts/run_python.sh`, never via bare system `python3` or Conda.

## Rule: build directory names are a contract

| Directory | Configuration |
|---|---|
| `build` | Host native unit/DSP/spec build (`meson setup build`) |
| `build-asan` | Host native ASan+UBSan gate (`meson setup build-asan -Db_sanitize=address,undefined -Db_lundef=false`) |
| `build-x86_64-builtin` | x86_64 unixlib (`--native-file cross/x86_64-macos.ini` or `--cross-file`) for Rosetta Wine |
| `build-arm64-builtin` | arm64 unixlib (`--cross-file cross/arm64-macos.ini`) for native ARM64 Wine (`WoW64`/`FEX`) |
| `build-win32-x86-builtin` | 32-bit WoW64 builtin PE DLLs (`--cross-file cross/i686-windows.ini -Dwine_builtin_dll=true`) |
| `build-win32-x64-builtin` | 64-bit x86_64 builtin PE DLLs (`--cross-file cross/x86_64-windows.ini -Dwine_builtin_dll=true`) |
| `build-win32-x86` / `build-win32-x64` | App-local PE DLLs (`-Dwine_builtin_dll=false`) |
| `build-win32-arm64ec` / `build-win32-arm64` | ARM64EC and native ARM64 PE DLLs |
| `build-win32-arm64x` | Hybrid ARM64X (`0xA64E`) PE DLLs (`scripts/run_python.sh scripts/build/link_arm64x.py`) for ARM64 WoW64 Wine |

## Rule: never skip `meson compile` install_name fixup

Always build `winedxca.so` via `meson compile -C <builddir>`, never by invoking `ninja` on a raw `.so` target that bypasses `install_name` fixup. Bare `ntdll.so` / `winemac.so` dylib paths silently break Wine unixlib loading.

## Rule: PE and unix builds are an ABI lockstep pair

Any change to the `dxcac_*` ABI or shared-memory header requires rebuilding both PE build directories and the target unixlib build directory (`x86_64` or `arm64`) together. `DXCA_WINEDXCA_CALL_ABI_HASH` rejects mismatched pairs on attach.

## Rule: builtin PE DLLs resolve from `$WINE_ROOT`

When `-Dwine_builtin_dll=true` postprocesses DLLs with `"Wine builtin DLL"`, Wine resolves them from `$WINE_ROOT/lib/wine/<arch>-windows/` regardless of copies beside the game `.exe`. Restage HEAD after bisecting and do not use `git stash` in parallel worktrees (use a detached checkout or second worktree instead).
