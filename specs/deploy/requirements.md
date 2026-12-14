---
type: "Spec Requirements"
title: "Deployment Requirements"
description: "Wine builtin and app-local packaging, Rosetta and ARM64 staging matrices, install_name hygiene, and graphics coexistence contracts."
tags: [specs, deploy, requirements]
---

# Deployment Requirements

Defines Wine runtime discovery, staging layouts, and coexistence with graphics translation layers (`dxmt9`, DXMT, MoltenVK, D3DMetal).

## 1. Dual Deployment Lanes

**R-DEPLOY-1.1** `dxca` MUST support both Wine deployment lanes:

- **Builtin lane (`-Dwine_builtin_dll=true`):** PE DLLs postprocessed with Wine's builtin marker and staged into `$WINE_ROOT/lib/wine/<arch>-windows/`, paired with `winedxca.so` in `$WINE_ROOT/lib/wine/<arch>-unix/`.
- **App-local lane (`-Dwine_builtin_dll=false`):** Unsigned/normal PE DLLs staged beside the game `.exe` or in prefix `system32`/`syswow64` alongside `WINEDLLOVERRIDES="openal32,dsound=n,b"`, discovering `winedxca.so` via Wine unixlib paths.

**R-DEPLOY-1.2** Phase 3–4 frontend DLLs (`mmdevapi.dll`, `xaudio2_7.dll`, `xaudio2_9.dll`, `x3daudio1_7.dll`, and the MIDI driver bridge) MUST deploy opt-in via explicit `WINEDLLOVERRIDES` or manifest toggles without forcing replacement of Wine's `mmdevapi`/`FAudio` stack during Phase 1–2 `openal32`/`dsound` staging.

## 2. Rosetta & Native ARM64 Wine Architecture Matrix

**R-DEPLOY-2.1** Packaging MUST support both Apple Silicon Wine generations cleanly:

- **Rosetta `x86_64` Wine:** `i386-windows` (32-bit WoW64) and `x86_64-windows` PE DLLs paired with `x86_64-unix/winedxca.so`.
- **Native `arm64` Wine (`WoW64`/`FEX` + `ARM64EC`):** `i386-windows` (32-bit WoW64 via FEX), `arm64ec-windows`, and `aarch64-windows` PE DLLs paired with `aarch64-unix/winedxca.so`.

## 3. Mach-O `install_name` & Graphics Coexistence

**R-DEPLOY-3.1** `winedxca.so` MUST resolve only valid Wine `@rpath`/loader dylibs (`ntdll.so`) and standard macOS system frameworks (`CoreAudio`, `AudioToolbox`, `CoreFoundation`) without bare unqualified dylib paths or Objective-C/Metal framework linkage.

**R-DEPLOY-3.2** Staging `dxca` MUST NOT overwrite, conflict with, or assume any specific graphics translation layer (`d3d9.dll`, `dxgi.dll`, `d3d11.dll`, `winemetal_dxmt9.*`), enabling orthogonal A/B testing (`WINEDLLOVERRIDES`).
