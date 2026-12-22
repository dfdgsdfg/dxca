---
description: dxca C++/C/ObjC++ codebase conventions for style, layer boundaries, unidirectional dependencies, Safe C++23, PE/Unix/CoreAudio isolation, hard-RT IOProc rules, Meson, tests, and LGPL-2.1-or-later hygiene
paths:
  - "include/**/*"
  - "src/**/*"
  - "tests/**/*"
  - "meson.build"
  - "meson.options"
  - "src/**/meson.build"
  - "tests/**/meson.build"
  - "cross/*.ini"
globs: "{include,src,tests}/**/*.{h,hpp,c,cpp,m,mm}"
alwaysApply: false
---

# Codebase Conventions

These rules describe how to change `dxca` implementation code. They are
conventions, not feature requirements; durable behavior belongs in `specs/`.

## Tooling Baseline

- Build system: Meson + Ninja (`c_std=c17`, `cpp_std=c++23`), compatible with
  Apple Clang and `llvm-mingw` Clang.
- Do not rely on C++26-only library features unavailable across both
  toolchains.
- Baseline uses `warning_level=2` (`-Wall -Wextra`), `-Wstrict-prototypes` for C,
  and `-Ddxca_werror=true` by default on `dxca` targets. Warnings are treated
  as compilation errors.
- `dxca_libcpp_hardening` (`meson.options`, default `auto`):
  - Enables `_LIBCPP_HARDENING_MODE_EXTENSIVE` in `debug` builds and native
    non-cross `debugoptimized` test builds (`build/`).
  - Release/cross builds default to `none` unless `fast` or `debug` is
    explicitly requested.
  - Applied uniformly to both `cpp` and `objcpp` (`src/dxca/meson.build`) so
    `.mm` units share the same hardening level as `.cpp` units.
- Configured hygiene and static-audit tools:
  - `.editorconfig`, `.clang-format` (diff-only via `git clang-format --diff`
    or `mise run lint:format-diff`; repo-wide via
    `scripts/check/audit_clang_format.py --all`, `dxca-clang-format-audit`, or
    `mise run lint:format`), and `.git-blame-ignore-revs` (excludes the pure
    formatting sweep from `git blame`).
  - `.clang-tidy` (`mise run lint:tidy`).
  - `scripts/check/audit_code_style.py` (`dxca-code-style-audit` /
    `mise run lint:style`) — formatting basics, clean-room checks, centralized
    `getenv`, layer boundaries, global `#include` cycle detection, Meson
    hygiene, and test registration.
  - `scripts/check/audit_pe_boundary.py` (`dxca-pe-boundary-audit` /
    `mise run lint:pe-boundary`) — PE-safety and Wine `ntdll!swprintf`/length
    guards.
  - `scripts/check/audit_rt_symbols.py` (`dxca-rt-symbols-audit`) — hard-RT
    symbol allowlist/denylist on `dxca_*_rt` static libraries.
- Do not mass-format untouched legacy files; keep formatting edits scoped to
  changed lines.

## Formatting And Layout

- 2-space indentation in C, C++, Objective-C++, Meson, and tests.
- Spaces only, never tabs. LF line endings only; every file ends with a single
  trailing newline and no trailing whitespace.
- Wrap ordinary implementation code at ~100 columns; long ABI declarations and
  generated-table comments may exceed 100 columns.
- Separate top-level definitions with a blank line. Use braces for multi-line
  control flow.
- Headers use `#pragma once` in the first 30 lines (never reserved leading-
  underscore guards such as `_DXCA_*_H`).
- Include order: local project headers first, then standard/system headers,
  following the surrounding file. No duplicate top-level `#include` directives.
- Do not manually forward-declare internal functions from another namespace
  inside `.cpp` or `.mm` files; declare shared internal helpers in an internal
  header.
- Attach `*` and `&` to the type in new C++ and Objective-C++ code
  (`const T* ptr`, `const T& ref`).
- Null literals by language: `nullptr` in C++, `nil` for Objective-C objects,
  `NULL` in C17 only.
- Prefer `namespace dxca::area { ... }` and anonymous namespaces for file-local
  helpers, with closing namespace comments (`}  // namespace dxca::area`).
- Fixed-width integer types by layer:
  - C ABI and wire structs (`include/dxca/*.h`, `src/winedxca/*.h`): `<stdint.h>`
    types (`uint32_t`, `uint64_t`, `int32_t`).
  - Win32 / COM signatures: keep `HRESULT`, `DWORD`, `UINT`, `BOOL`, `ALenum`,
    `ALCenum` at the API surface only and convert to fixed-width types on entry.
  - Internal C++ / ObjC++: prefer `constexpr`, `std::array`, `std::span`,
    `std::byte`, and consistent `uint32_t`/`std::uint32_t` spelling within a
    file.
- Comments should explain non-obvious invariants, ABI constraints, Wine quirks,
  formal bindings, or CoreAudio lifetime rules. Do not restate the code.

### Naming Conventions

| Entity | Convention | Notes / Examples |
|---|---|---|
| **Files** | `snake_case` + subsystem prefix | `auhal_output.{hpp,cpp}`, `openal_source.{hpp,cpp}`, `dsound_buffer.cpp`; tests `*_spec.cpp` / `*_prop_spec.cpp` |
| **Namespaces** | `lowercase` / `snake_case` | `namespace dxca::protocol`, `namespace dxca::coreaudio`; closing comments required |
| **Types, `enum class`, concepts, template params** | `PascalCase` | `AudioSession`, `MixerRt`, `RtOp`, `ControlRingState` |
| **`enum class` enumerators** | `PascalCase` | `RtOp::SetGlobalModel`, `DoorbellPc::Running` |
| **Functions, methods, local variables** | `camelCase` | `validateMsAdpcmConfig`, `completedRenderEpoch` |
| **Public `struct` fields (POD / value)** | bare `camelCase` | `channelCount`, `blockAlign` |
| **Non-public `class` data members** | `trailing_` | `mixer_`, `ringHdr_`, `traceEnabled_` (no new `m_` prefixes) |
| **`constexpr` constants** | `kPascalCase` | `kMaxVoices`, `kDefaultMsAdpcmCoefs` |
| **File-local statics / globals** | `camelCase` | Prefer function-local `static const` over mutable globals |
| **C ABI / bridge symbols** | `snake_case` + prefix | `dxcac_*` (public C ABI), `dxcap_*` (provider), `Dxca*` wire structs |
| **Preprocessor macros** | `ALL_CAPS` + prefix | `DXCA_*` |

- **ABI and platform exceptions:** COM interface overrides, Win32/DirectSound/
  XAudio2/WASAPI/ASIO/OpenAL/SAPI exports and constants (`DSBCAPS_*`, `AL_*`,
  `X3DAUDIO_*`), CoreAudio/AVFAudio/CoreMotion selectors, and Wine bridge entry
  points keep their upstream spellings.

## C17 And C ABI Headers

Applies to `.c` sources and dual-language `.h` headers (`include/dxca/*.h`,
`src/winedxca/winedxca_bridge_args.h`, `src/winedxca/pe/winedxca_pe.h`):

- Strict C17 portability: use `(void)` for zero-argument prototypes (never empty
  `()`). Do not introduce C23 or Clang-only extensions without C++ guards.
- Header hygiene: `#pragma once` only; any header included from `.c` must use
  `.h` (never `.hpp`) and guard `extern "C"` with `#ifdef __cplusplus`.
- Macro hygiene: parenthesize every macro parameter and wrap multi-statement
  macros in `do { ... } while (0)`. Prefer `static inline` functions over
  function-like macros.
- Alignment and strict aliasing: never cast an unaligned `uint8_t[]` buffer
  directly to a wider struct pointer; declare aligned storage or use `memcpy`.

## Layer Architecture And Unidirectional Dependencies

`dxca` enforces a strict directed acyclic graph (DAG) across layers and domains,
checked automatically by `scripts/check/audit_code_style.py`:

| Layer | Directory | Role | May Depend On | Forbidden From |
|---|---|---|---|---|
| **L0 — Public ABI & Generated** | `include/dxca/`, `src/dxca/generated/` | Dual C17/C++23 ABI headers, `overloaded.hpp`, shared-plane PODs, Lean/TLA+ generated headers & tables | `include/dxca/` (and `id_space.h` -> `generated/id_space.generated.hpp`; `generated/` -> sibling `generated/*` only) | All other `src/` domains, `tests/`, Apple/Darwin/ObjC |
| **L1 — PE-Safe Shared Core** | `src/dxca/config/`, `src/dxca/protocol/` | Cold config parser & centralized `env.hpp`, pure wire/ADPCM/EFX/lifecycle validators | L0 only | `dsp/`, `coreaudio/`, `runtime/`, `tracing/`, `perf/`, `winedxca/`, PE frontends, cross-links between `config/` and `protocol/`, Apple/Darwin/ObjC |
| **L2 — Observability Leaves & RT DSP** | `src/dxca/tracing/`, `src/dxca/perf/`, `src/dxca/dsp/` | Lock-free `RtTraceRing` & private Perfetto drain, metrics table, hard-RT pure-C++ mixer/EFX/HRTF/PCM DSP | L0 (`tracing/`, `perf/`); L0 + `protocol/` (`dsp/`) | `coreaudio/`, `runtime/`, `winedxca/`, PE frontends, cross-links between `tracing/`/`perf/`/`dsp/`, `config/` (for `dsp/`), Apple/Darwin/ObjC, `.mm`/`.m` |
| **L3 — macOS Backend (Sole Apple/Darwin Domain)** | `src/dxca/coreaudio/` | `AUHAL`, CoreMIDI, `DLSSynth`, `CoreMotion`, `AVSpeechSynthesizer`, `mach_thread_qos.{hpp,cpp}` | L0, L1 (`config/`, `protocol/`), `dsp/`, `tracing/`, Apple/Darwin frameworks | `runtime/`, `perf/`, `winedxca/`, PE frontends. `*_rt.{hpp,cpp}` hard-RT units additionally forbid `config/`, `#import`, and `@interface`/`@implementation` |
| **L4 — Unix Orchestrator** | `src/dxca/runtime/` | `AudioSession`, ring pump, epoch reclamation, WAV tap, live status, trace drain | L0, L1, L2, L3 (`coreaudio/`) | `winedxca/`, PE frontends, Apple/Darwin/ObjC, `.mm`/`.m` |
| **L5 — Wine Bridge Split** | `src/winedxca/{winedxca_bridge_args.h,pe,unix}` | Generated bridge args, PE dispatcher (`winedxca.dll`), Unix provider (`winedxca.so`) | `winedxca_bridge_args.h`: L0 only. `pe/`: L0, L1. `unix/`: L0, L1, L2, L3, L4 | `pe/` <-> `unix/` cross-includes; `pe/` -> `dsp/`/`coreaudio/`/`runtime/`/`tracing/`/`perf/`; either -> PE frontends, Apple/Darwin/ObjC, or `.mm`/`.m` |
| **L6 — Isolated PE Frontends** | `src/{asio,avrt,dmusic,dsound,openal,sapi,wasapi,xact,xaudio2}/` | Windows API/COM surfaces lowered to shared protocol & `winedxca.dll` | L0, L1 (`config/`, `protocol/`), `winedxca/pe/` | Any sibling PE frontend (`F != D`), `dsp/`, `coreaudio/`, `runtime/`, `tracing/`, `perf/`, `winedxca/unix/`, Apple/Darwin/ObjC, `.mm`/`.m` |
| **CLI Tools** | `src/tools/` | Standalone developer/monitoring utilities (`dxca_mon.cpp`) | L0, `config/` | `protocol/`, `dsp/`, `coreaudio/`, `runtime/`, `tracing/`, `perf/`, `winedxca/`, PE frontends, Apple/Darwin/ObjC |

**Hard unidirectional rules:**

- **Zero `#include` cycles:** a global 3-color DFS across `include/` and `src/`
  rejects every file-level cycle (`A -> ... -> A`).
- **Zero cross-frontend coupling:** shared codecs or math needed by more than
  one PE frontend (such as MS-ADPCM / IMA-ADPCM decoding) belong in
  `src/dxca/protocol/` (e.g., `dxca/protocol/adpcm_decode.hpp`), never in a
  sibling frontend such as `src/xaudio2/`.
- **Zero upward dependencies:** lower layers never include higher layers.
- **Private `*_internal.hpp` headers:** domain-private only; never included
  with a cross-domain `/` path from another `src/` domain or an unrelated
  `tests/native/<dom>/` domain.
- **Centralized environment lookup:** all direct `std::getenv` / `getenv()`
  calls under `include/` and `src/` are confined to `src/dxca/config/env.hpp`
  (`dxca::config::getenvNonEmpty`). Because `dsp/` and `coreaudio/*_rt.{hpp,cpp}`
  cannot include `dxca/config/`, environment lookups are structurally
  unreachable from hard-RT code.
- **Collision-free include roots (zero `-Isrc`):** `"dxca/..."` maps exclusively
  to `include/dxca/` (public C17/C++23 ABI). Internal `src/dxca/` domains use
  `"generated/..."`, `"config/..."`, `"protocol/..."`, `"dsp/..."`,
  `"coreaudio/..."`, and `"runtime/..."` via `dxca_runtime_root_inc`. Per-
  frontend headers live under dedicated `dxca_<frontend>_inc` roots.
  `include_directories('src')` and reverse-parent `include_directories('../...')`
  are forbidden across all `meson.build` files.
- **No relative parent `#include "../..."`:** use downward domain paths exposed
  from root `meson.build`.
- **Intra-frontend unidirectional DAG shape:** each PE frontend layers strictly
  from pure math/core (`*_math.hpp`, `*_core.hpp`) -> state/types
  (`*_state.{hpp,cpp}`, `*_types.hpp`) -> domain implementation units -> thin
  COM/API DLL entry file with zero incoming `#include` edges.

## Safe C++23 Three-Tier Design Profile

| Tier | Scope | Allowed & Preferred Idioms |
|---|---|---|
| **Tier 1 — ABI / Wire / Hard-RT Audio** | `include/dxca/*.h`, `src/dxca/dsp/`, `src/dxca/coreaudio/*_rt.{hpp,cpp}`, shared rings/tables | POD / flat arrays, `std::array`, `std::span`, `std::bit_cast`, `std::to_underlying`, explicit tag enums, `-fno-exceptions -fno-rtti`, zero heap alloc/free, zero blocking locks, zero syscalls/`getenv`, zero `std::ranges` view pipelines or wide `std::variant` dispatch in render loops. |
| **Tier 2 — Domain / Protocol / Frontends / Validation** | `src/dxca/protocol/`, `src/dxca/config/`, `src/dxca/runtime/`, frontend pure cores | Curated Safe C++23 subset in isolated boundaries: `const` by default, non-owning `std::span` / `std::string_view`, owned `std::unique_ptr` + `std::move`, `std::optional`, `std::expected<T, E>`, `std::variant` + exhaustive `std::visit(dxca::Overloaded{...}, v)` (via `include/dxca/overloaded.hpp`) for closed sum types outside hot loops, `std::bit_cast`, `std::to_underlying`, `concept` / `requires`. |
| **Tier 3 — Concurrency & TLA+/GenMC-Verified Pipelines** | `formal/tla/`, `tests/verification/genmc/`, `SharedControlRing`, `SharedCaptureRing`, `EpochLifetime`, `SeqLock`, `WasapiEventRing`, `AsioDoubleBufferPump`, `MidiInFifo` | Preserve 1:1 correspondence between TLA+/GenMC models and lock-free rings, atomic memory orders, and epoch waterlines; do not replace verified primitives with generic async frameworks. |

### Algebraic Data Types (ADTs)

- **Make illegal states unrepresentable:** model mutually exclusive states,
  outcomes, and phase transitions as invariant-preserving structs, strong IDs,
  and closed sum types (`std::variant`, `std::optional`, `std::expected`,
  `enum class`) instead of loosely coupled booleans or sentinel values.
- **Prefer sum types over inheritance for closed sets** in Tier 2 code.
- **Enforce exhaustiveness and `-fno-exceptions`-safe access at compile time:**
  dispatch `std::variant` with exhaustive `std::visit(dxca::Overloaded{...}, v)`
  (avoid catch-all `[](const auto&)` arms and never use throwing `std::get`),
  check `std::optional` / `std::expected` with `.has_value()` followed by `*x`
  or `.error()` (never throwing `.value()`), and omit `default:` on closed
  `enum class` `switch` statements so `-Wswitch` catches unhandled enumerators.
- **Keep ADTs zero-cost:** keep `std::variant` alternatives small and
  `nothrow`-movable; use POD tagged layouts (`enum class` tag + compact payload)
  across Tier 1 wire records and hard-RT loops.

### General C++ Rules

- **`struct`-first over `class`:**
  - Default to `struct` for passive data/value types: POD/wire records, state
    bags, configuration snapshots, and ADT payload alternatives, using public
    bare `camelCase` fields and no `private:`/`protected:` sections.
  - Reserve `class` for types that enforce invariants via `private:`/`protected:`
    `trailing_` members, own RAII resources/scopes/threads/handles, or implement
    COM/virtual interfaces.
  - Do not mix `private:` sections or `trailing_` data members into a `struct`.
- Preserve flat, data-oriented hot paths; avoid object-heavy wrapper layers.
- Never retain borrowed spans, stack pointers, PE pointers, or ObjC objects past
  the call that received them unless copied into owned storage.
- Do not introduce `throw` sites; exceptions must never cross `extern "C"` or
  COM boundaries.
- Mark `operator bool()` and single-argument converting constructors `explicit`
  (and `noexcept` where applicable).
- Prefer `enum class`, `constexpr`, `static_cast`, and `std::bit_cast` over
  C-style casts and `#define` constants.

## Wine / PE / Unix Boundary

- Four-binary runtime split: frontend PE DLLs (`openal32.dll`, `dsound.dll`,
  `mmdevapi.dll`, `xaudio2_7/9.dll`, etc.) <-> `winedxca.dll` (PE bridge) <->
  `winedxca.so` (Mach-O unixlib). Never collapse this boundary.
- PE code must never include or call CoreAudio, AudioToolbox, CoreMIDI,
  CoreMotion, AVFoundation, AVFAudio, Foundation, Speech, or macOS APIs.
- Cross-boundary records must be little-endian, versioned, bounds-checked,
  8-byte aligned, pointer-free POD, safe for 32-bit WoW64 (`i686` PE -> 64-bit
  `x86_64` or `arm64` unixlib) and `ARM64EC`.
- Hot polling paths (`IDirectSoundBuffer::GetCurrentPosition`, `alGetSourcei`)
  must read `SharedCursorTable` atomics without `wine_unix_call`.
- Never hand-edit `*.generated.{h,hpp,inc,cpp}` files; edit the schema/header/
  Lean/TOML source or generator and rebuild PE and Unix build dirs in lockstep.

## Hard-RT CoreAudio IOProc Rules

Inside the `AUHAL` render/capture callbacks (`auhal_ioproc_rt.cpp`,
`auhal_capture_ioproc_rt.cpp`) and every DSP routine they call (`src/dxca/dsp/`):

- **Zero heap allocation or free** (`new`, `delete`, `malloc`, `free`, growing
  `std::vector`, `std::string`).
- **Zero blocking synchronization** (`std::mutex`, `pthread_mutex_lock`,
  `os_unfair_lock`, condition variables, semaphores).
- **Zero Objective-C messaging, exceptions, RTTI, file I/O, `getenv`, or
  blocking syscalls.**
- **Zero PE memory spinning:** read immutable spans and atomic snapshots only;
  retire resources strictly behind `completedRenderEpoch`.
- All hard-RT static libraries compile with `-fno-exceptions -fno-rtti` and are
  checked by `scripts/check/audit_rt_symbols.py`.

## Observer And Tracing Boundary

- Use external profilers (`xcrun xctrace`, `audiotrace`) with zero source
  changes before adding inline timers, TLS scopes, or log lines.
- **Never add one-off diagnostic opcodes to `include/dxca/audio_c.h`:** any
  change alters `DXCA_WINEDXCA_CALL_ABI_HASH` and breaks PE<->Unix lockstep.
- Diagnostics must not add fields, parameters, or fat return types to hot-path
  signatures.
- The disabled path costs at most one cached/atomic `bool` test.
- Hard-RT tracing emits fixed-width POD events into the bounded lock-free
  `RtTraceRing` only; JSON drain and optional Perfetto SDK linkage remain
  strictly private to `src/dxca/tracing/trace_drain.cpp` (never linked into PE
  binaries).

## CoreAudio / ObjC++ Runtime

- `src/dxca/coreaudio/` is the **sole** domain permitted to `#import` or
  `#include` Apple/macOS audio, motion, speech, Darwin kernel (`<mach/*>`,
  `<dispatch/*>`, `<os/*>`), or Objective-C frameworks (including
  `mach_thread_qos.{hpp,cpp}`), and the **sole** domain permitted to contain
  `.mm`/`.m` files.
- `.mm` targets compile with `-std=c++23 -fobjc-arc -Werror`. Keep ObjC++
  surfaces thin (logic stays in C++ translation units).
- Scope ObjC object creation and enumeration in `@autoreleasepool`.
- Guard version-specific Apple APIs (e.g., `CMHeadphoneMotionManager`,
  `AVSpeechSynthesisVoiceGender`) with `@available` / `API_AVAILABLE` and SDK
  version checks.
- `#import` required Apple frameworks directly rather than relying on
  transitive includes.
- Use C++ function-local `static const` (magic statics) for thread-safe lazy
  initialization.

## Meson And Build Files

- Keep root `meson.build` as a concise top-level router delegating to
  `src/dxca/meson.build`, `src/winedxca/{pe,unix}/meson.build`,
  `src/tools/meson.build`, frontend `src/<name>/meson.build`,
  `tests/meson.build`, and `tests/native/scripts/meson.build`.
- Keep target ownership narrow: DSP RT, protocol RT, trace RT, trace drain,
  metrics, AUHAL IOProcs, runtime, TTS, PE bridge, Unix provider, PE frontends,
  and tests.
- Declare shared downward `include_directories(...)` variables (`dxca_inc`,
  `dxca_runtime_root_inc`, `dxca_winedxca_inc`, `dxca_winedxca_pe_inc`,
  `dxca_<frontend>_inc`, `dxca_all_frontend_incs`, `dxca_test_support_inc`) in
  root `meson.build` before OS branching. Zero `include_directories('src')` and
  zero reverse-parent `include_directories('../...')` (enforced by
  `audit_code_style.py`).
- Add new tests with stable `dxca-` target names and explicit `suite:` tags.
- Represent generated headers/sources as Meson `custom_target`s with explicit
  inputs, outputs, and `depend_files`.

## Tests And Verification

- **Directory topology:** `tests/native/<domain>/` mirrors runtime/frontend
  domains (`asio`, `avrt`, `bench`, `bridge`, `config`, `dmusic`, `dsound`,
  `dsp`, `frontends`, `midi`, `observability`, `openal`, `rt`, `runtime`,
  `sapi`, `scripts`, `support`, `wasapi`, `xact`, `xaudio2`), alongside
  `tests/verification/{property,fuzz,genmc,hunt}/`, `tests/conformance/`, and
  `tests/integration/`.
- **Test domain boundaries (enforced by `audit_code_style.py`):**
  - Pure frontend tests (`asio`, `avrt`, `dsound`, `openal`, `wasapi`, `xact`,
    `xaudio2`) must not include sibling frontends, `dxca/{dsp,coreaudio,runtime}/`,
    `winedxca/unix/`, Apple frameworks, or `.mm`/`.m` files.
  - Core/RT/infra tests (`dsp`, `rt`, `bridge`, `config`, `observability`,
    `support`) must not include `dxca/{coreaudio,runtime}/`, PE frontends,
    Apple frameworks, or `.mm`/`.m` files.
  - `runtime/` tests must not include PE frontends, Apple frameworks, or `.mm`/`.m`.
  - `dmusic/` and `sapi/` tests must not include sibling frontends,
    `dxca/runtime/`, Apple frameworks, or `.mm`/`.m`.
  - `midi/` tests must not include PE frontends.
  - `frontends/` tests must not include `dxca/runtime/`, Apple frameworks, or
    `.mm`/`.m`.
  - No `../` relative `#include` directives anywhere in `tests/`.
  - `*_internal.hpp` headers may only be included by their owning domain.
- **Release-safe assertions:** never use standard `assert()` in `src/` or
  `tests/` (except `tests/verification/genmc/*.c` harnesses); use release-safe
  `DXCA_REQUIRE` / `require()` helpers so checks remain active under `-DNDEBUG`.
- **File naming & registration:**
  - CPU unit specs: `<topic>_spec.cpp`; property specs: `<topic>_prop_spec.cpp`.
  - Python script/audit tests: `tests/native/scripts/test_<subject>.py` (never
    inside `scripts/`).
  - Every `tests/native/**/*_spec.{cpp,mm}`,
    `tests/verification/property/*_spec.{cpp,mm}`, and
    `tests/native/scripts/test_*.py` must be registered in Meson (`audit_code_style.py`).
  - Tag every `test()` with `suite: ['<domain>', ...]` (`'cpu'`, `'audits'`,
    `'scripts'`, `'verification'`).

## Non-`src/` Top-Level Directory Boundaries

| Directory | Owns | Dependency & Hygiene Contract |
|---|---|---|
| `formal/` | Lean 4 (`lean/DxcaCore/`), TLA+ (`tla/`), `MANIFEST.toml` SSOT, `generator/`, `prove.py` | Dev/test-only; never linked into runtime DLL/SO binaries. Emits checked-in `src/dxca/generated/*.generated.{hpp,inc}` and `formal/tla/generated/`. |
| `tests/` | Native domain specs, formal/differential/fuzz/GenMC/hunt harnesses, Wine conformance & integration probes | `src/` must never depend on `tests/`. Every spec and Python test is registered in Meson and `tests/HARNESS_MANIFEST.toml`. |
| `experiments/` | Wild-run `CATALOGUE.toml`, launchers, and A/B runners | Invokes `scripts/` tooling; `src/` and `tests/` never relative-include into `experiments/`. |
| `packaging/` | Packaging templates and install manifests | Consumes built artifacts only. |
| `scripts/` | Build, codegen, audit, profiling, suite, and verification automation | Unit tests belong in `tests/native/scripts/test_*.py`, never inside `scripts/`. |

## Clean-Room LGPL-2.1-or-later License Policy

- `dxca` is strictly **LGPL-2.1-or-later** clean-room. Use
  `// SPDX-License-Identifier: LGPL-2.1-or-later`.
- **Never copy** GPL or unattributed third-party source code from Wine
  (`dlls/dsound`, `dlls/openal32`, `dlls/winecoreaudio.drv`) or OpenAL Soft.
- Use Wine `dlls/dsound/tests/*` and OpenAL 1.1 / `ALC_EXT_EFX` specifications
  strictly as behavioral oracles.

## Review Checklist

Before finishing a code change, check:

- Does the change respect the L0–L6 unidirectional DAG (zero cycles, zero
  cross-frontend includes, zero upward dependencies)?
- Is Apple/ObjC++ usage strictly confined to `src/dxca/coreaudio/` (and zero
  Apple headers or `config/` in `*_rt.{hpp,cpp}` or `src/dxca/dsp/`)?
- Are all `getenv` lookups routed through `dxca::config::getenvNonEmpty` and
  kept off hard-RT paths?
- Does the code respect its C17 / Safe C++23 tier (no exceptions crossing
  `extern "C"`/COM, no heap alloc/locks/syscalls in hard-RT code)?
- Does the code use `struct` for passive data/values (no `private:` or
  `trailing_` members) and reserve `class` for invariants, RAII, and COM?
- Are mutually exclusive states modeled as closed ADTs with exhaustive
  `std::visit` / `-Wswitch`?
- Are conversions explicit, tabs/CRLF/trailing whitespace absent, and shared
  internal helpers declared in headers rather than ad-hoc forward declarations?
- Are Meson `include_directories` strictly downward from root `meson.build`?
- Are new tests registered in Meson using release-safe `DXCA_REQUIRE` /
  `require()` (never `assert()`)?
- Did `dxca-code-style-audit`, `dxca-pe-boundary-audit`,
  `audit_clang_format.py --diff`, and `git diff --check` pass?
