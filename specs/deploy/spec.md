---
type: "Spec"
title: "Deployment Specification"
description: "Staging layout matrix for Rosetta x86_64 Wine and native arm64 Wine, install_name checks, and graphics coexistence."
tags: [specs, deploy, spec]
---

# Deployment Specification

## Overview

`dxca` installs cleanly into both Rosetta `x86_64` Wine and native `arm64` Wine (`WoW64`/`FEX` + `ARM64EC`) while remaining completely independent of graphics translators (`dxmt9`, DXMT, MoltenVK, D3DMetal). See [requirements](requirements.md), [log](log.md), and [gap](gap.md).

## Wine Staging Matrix

| Host Wine | PE Arch | PE Build Dir | Unixlib Build Dir | Target Staging Paths |
|---|---|---|---|---|
| Rosetta `x86_64` | `i386` (WoW64) | `build-win32-x86-builtin` | `build-x86_64-builtin` | `lib/wine/i386-windows/` + `lib/wine/x86_64-unix/` |
| Rosetta `x86_64` | `x86_64` | `build-win32-x64-builtin` | `build-x86_64-builtin` | `lib/wine/x86_64-windows/` + `lib/wine/x86_64-unix/` |
| Native `arm64` | `i386` (FEX WoW64) | `build-win32-x86-builtin` | `build-arm64-builtin` | `lib/wine/i386-windows/` + `lib/wine/aarch64-unix/` |
| Native `arm64` | `arm64ec` | `build-win32-arm64ec` | `build-arm64-builtin` | `lib/wine/aarch64-windows/` + `lib/wine/aarch64-unix/` |
| Native `arm64` | `aarch64` | `build-win32-arm64` | `build-arm64-builtin` | `lib/wine/aarch64-windows/` + `lib/wine/aarch64-unix/` |

## Constraints & Pitfalls

1. **Builtin Override Precedence (`R-DEPLOY-1.1`, `R-DEPLOY-1.2`):** Wine builtin DLLs (`-Dwine_builtin_dll=true`) carry `"Wine builtin DLL"` signatures and are always loaded from `$WINE_ROOT/lib/wine/<arch>-windows/`, ignoring copies beside `.exe`. Use app-local builds (`-Dwine_builtin_dll=false`) with `n,b` overrides when testing drop-in game-directory installs, and keep Phase 3–4 DLL overrides (`mmdevapi`, `xaudio2_7`, `xaudio2_9`) opt-in separately from Phase 1–2 staging.
2. **Mach-O `install_name` Fixup (`R-DEPLOY-3.1`):** `meson compile -C <builddir>` runs post-link `install_name_tool` fixups on `winedxca.so` so `ntdll.so` loads cleanly from any prefix.

## Verification

| Requirement | Verification Target |
|---|---|
| `R-DEPLOY-1.1`–`2.1` | Cross-build matrix scripts + staged-hash verification manifest |
| `R-DEPLOY-3.1` | `otool -L` / `audit_winedxca_install_names.py` Meson audit |
| `R-DEPLOY-3.2` | Orthogonal `WINEDLLOVERRIDES` toggle smoke test beside `dxmt9` |
