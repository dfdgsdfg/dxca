---
description: dxca C++/C/ObjC++ codebase conventions for style, PE/Unix/CoreAudio boundaries, hard-RT IOProc rules, Meson, and LGPL-2.1-or-later clean-room hygiene
paths:
  - "include/**/*"
  - "src/**/*"
  - "tests/**/*"
  - "meson.build"
  - "meson.options"
  - "cross/*.ini"
globs: "{include,src,tests}/**/*.{h,hpp,c,cpp,mm}"
alwaysApply: false
---

# Codebase Conventions

## Tooling Baseline

- Build system: Meson + Ninja (`c_std=c17`, `cpp_std=c++23`), compatible with Apple Clang and `llvm-mingw` Clang.
- `warning_level=2` (`-Wall -Wextra`) and `-Ddxca_werror=true` by default on dxca targets.
- `dxca_libcpp_hardening` (`auto` enables `_LIBCPP_HARDENING_MODE_EXTENSIVE` in debug and native test builds).
- `.editorconfig`, `.clang-format`, and `.clang-tidy` define formatting and naming rules. Keep formatting edits scoped to changed lines.

## Formatting And Naming

- 2-space indentation in C, C++, Objective-C++, and Meson; spaces only, no tabs.
- Headers use `#pragma once`. Dual C17/C++23 headers under `include/dxca/*.h` use `.h`, `(void)` prototypes, fixed-width `<stdint.h>` types, and `#ifdef __cplusplus extern "C"` guards.
- Namespaces: `namespace dxca::area` (`lowercase` / `snake_case`), with closing namespace comments.
- Types, `enum class`, concepts: `PascalCase`; functions/locals/POD fields: `camelCase`; non-public class data members: `trailing_` suffix; `constexpr` constants: `kPascalCase`.
- C ABI / bridge symbols: `dxcac_*` (public C ABI), `dxcap_*` (provider), `DXCA_*` macros.

## PE / Unix / CoreAudio Boundary

- **PE code (`openal32.dll`, `dsound.dll`, `winedxca.dll`) MUST NOT include or call CoreAudio, AudioToolbox, Foundation, or macOS APIs.**
- **Cross-boundary records MUST be little-endian, versioned, bounds-checked, 8-byte aligned POD**, safe under 32-bit WoW64 (`i686` PE -> 64-bit `x86_64` or `arm64` unixlib) and `ARM64EC`. Never embed raw pointers, COM pointers, vtables, lambdas, or `std::vector`/`std::string` across the boundary.
- **Hot polling paths (`IDirectSoundBuffer::GetCurrentPosition`, `alGetSourcei`) MUST read `SharedCursorTable` atomics** without `wine_unix_call`.

## Hard-RT CoreAudio IOProc Rules

Inside the `AUHAL` render callback and any DSP routine it calls:

- **Zero heap allocation or free** (`new`, `delete`, `malloc`, `free`, growing `std::vector`, `std::string`).
- **Zero blocking synchronization** (`std::mutex`, `pthread_mutex_lock`, `os_unfair_lock`, condition variables, semaphores).
- **Zero Objective-C messaging, exceptions, RTTI, file I/O, or blocking syscalls.**
- **Zero PE memory spinning:** never wait on PE locks; read immutable buffer spans and atomic state snapshots only, and retire resources strictly behind `completedRenderEpoch`.

## Clean-Room LGPL-2.1-or-later License Policy

- `dxca` is LGPL-2.1-or-later-licensed. **Never copy** GPL or unattributed third-party source code from Wine (`dlls/dsound`, `dlls/openal32`, `dlls/winecoreaudio.drv`) or OpenAL Soft.
- Use Wine `dlls/dsound/tests/*` and OpenAL 1.1 / `ALC_EXT_EFX` specifications strictly as behavioral oracles.
