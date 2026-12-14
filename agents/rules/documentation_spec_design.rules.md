---
description: Technical spec and requirements authoring rules — arc42, C4 views, Trade-offs/Pros & Cons, RT-audio/DOD, Wine oracle, verification, and benchmarks
paths:
  - "specs/**/spec.md"
  - "specs/**/requirements.md"
globs: "specs/**/{spec,requirements}.md"
alwaysApply: false
---

# Spec & Requirements Authoring (`requirements.md` / `spec.md`)

Read [documentation_spec.rules.md](documentation_spec.rules.md) alongside this rule.

`requirements.md` defines **what** must hold (`R-*` contracts, compatibility scope, acceptance obligations). `spec.md` explains **how** the chosen design satisfies those requirements (ownership, boundaries, runtime ordering, failure policy, verification mapping).

## Architecture Documentation (`arc42` + `C4`)

Organize `spec.md` using a tailored arc42 + C4 structure:

| Section | Focus |
|---|---|
| `Overview` | Dominant approach, links to `requirements.md`, `log.md`, and `gap.md` |
| `Context & Boundaries` | PE / Unix / CoreAudio boundary, external consumers (`Wine`, `CoreAudio`, `AudioToolbox`), owned contracts |
| `Constraints & Solution Strategy` | Key design choices responding to `R-*`, hard-RT IOProc, and DOD constraints |
| `Building Blocks` | Module responsibilities, C4 component diagram when clarifying ownership |
| `Runtime Behavior` | Dynamic Mermaid diagrams (`sequenceDiagram`, `stateDiagram-v2`, `flowchart LR`) for ordering, concurrency, device hot-switch, and failure policy |
| `Verification` | Concrete mapping from `R-*` to Meson native specs, offline PCM oracle, TLA+ models, or Wine conformance targets |
| `Trade-offs / Pros & Cons` | Optional comparison when one design beat plausible alternatives |

Cite future uncreated paths in inline backticks (e.g., `` `src/dxca/dsp/` ``) rather than broken relative Markdown links. Never cite `path:LINE`.

## Real-Time Audio & DOD Rules

Specs touching hot paths **MUST** preserve the dxca PE/Unix/CoreAudio split:

- Hot cursor/status reads (`IDirectSoundBuffer::GetCurrentPosition`, `alGetSourcei`) read lock-free atomics from `SharedCursorTable` rather than issuing per-poll `wine_unix_call` round-trips.
- Wire records **MUST** be little-endian, versioned, bounds-checked, 8-byte aligned POD, free of COM pointers, Objective-C pointers, Unix pointers, or allocator-owned containers.
- The CoreAudio `AUHAL` IOProc **MUST NOT** allocate/free heap memory, block on mutexes, send Objective-C messages, issue blocking syscalls, or spin-wait on PE threads.
- Express PCM conversion, resampling, 3D attenuation/Doppler, and EFX/EAX reverb as deterministic CPU transforms (`renderBlock()`) testable offline without audio hardware.

## Wine & OpenAL Behavioral Oracles

- Wine `dlls/dsound/tests/*` and OpenAL 1.1 / `ALC_EXT_EFX` specifications are **behavioral oracles**, not implementation-structure requirements.
- Never copy GPL or unattributed third-party code into dxca LGPL-2.1-or-later files.
