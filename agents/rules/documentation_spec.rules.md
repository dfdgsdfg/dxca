---
description: dxca spec authoring router and shared contracts for layout, requirement IDs, RFC 2119 language, and open questions
paths:
  - "specs/**/*.md"
globs: "specs/**/*.md"
alwaysApply: false
---

# dxca Spec Authoring

Specs describe durable behavior, architecture, compatibility contracts, verified open gaps, and accepted architectural decisions (`specs/**/*.md`). They are not work logs, delivery checklists, or release diaries. Implementation sequencing belongs in gitignored `plan.md` files.

## Read by Artifact

| Artifact / Task | Rule | Owns |
|---|---|---|
| Requirements & design (`requirements.md`, `spec.md`) | [documentation_spec_design.rules.md](documentation_spec_design.rules.md) | arc42 + C4 structure, Trade-offs/Pros & Cons, RT/DOD invariants, verification, benchmarks |
| Open gaps (`gap.md`) | [documentation_spec_gap.rules.md](documentation_spec_gap.rules.md) | Active spec-vs-implementation divergence, evidence, resolution conditions |
| Decision log (`log.md`) | [documentation_spec_decisions.rules.md](documentation_spec_decisions.rules.md) | ADR threshold, append-only `## [YYYY-MM-DD] decision | ...` entries, `Supersedes` |
| Execution plans (`plan.md`, `*.plan.md`) | [documentation_spec_planning.rules.md](documentation_spec_planning.rules.md) | Local-only task DAG, file-conflict matrix, per-batch verification gates |

## Spec Layout

| Topic | Role |
|---|---|
| `specs/architecture/` | Project-wide 4-binary split, unified DSP IR, 3-plane shared memory, ARM64/WoW64 readiness |
| `specs/bridge/` | `winedxca.dll` / `winedxca.so` `wine_unix_call` ABI, codegen, ABI-hash handshake, WoW64 shared pools |
| `specs/backend/` | CoreAudio `AUHAL` driver, hard-RT IOProc, epoch reclamation, unified DSP mixer/resampler/3D/EFX-EAX |
| `specs/openal/` | `openal32.dll` OpenAL 1.1 + `ALC_EXT_EFX` + capture + Phase 1 CoP qualification |
| `specs/dsound/` | `dsound.dll` DirectSound 8 COM, circular buffers, DS3D, `IDirectSoundNotify`, EAX 1.0–5.0, capture |
| `specs/wasapi/` | `mmdevapi.dll` WASAPI shared-mode ring, `IAudioClock`, hot-switch, capture (Phase 3) |
| `specs/xaudio2/` | `xaudio2_7`/`2_9` & `x3daudio1_7` COM, voice graph, callbacks, XAPO reverb (Phase 4) |
| `specs/winmm/` | `waveOut` delegation via WASAPI and isolated `DLSSynth` MIDI offload (Phase 4) |
| `specs/configuration/` | `dxca.conf`, `DXCA_*` precedence, per-app profiles, cold POD config snapshot |
| `specs/deploy/` | Wine builtin vs app-local staging for Rosetta `x86_64` and native `arm64` Wine, `install_name` hygiene |
| `specs/tests/` | Native offline PCM oracle, PBT/Ephyra drivers, Wine `dsound` conformance oracle, wild qualification |
| `specs/tracing/` | RT bounded trace ring (`RtTraceRing`), Chrome/Perfetto JSON drain, clock correlation |
| `specs/verification/` | Meta-only formal verification policy, 5-stage loop, tri-oracle binding, reflection hygiene, and RT-audit contracts (`R-VERIF-*`) |
| `specs/benchmarks/` | `dxca-bench` DSP CPU budget, zero-syscall hot polling budget, CoP A/B qualification |

Standard filenames inside a topic are `requirements.md`, `spec.md`, `gap.md`, and `log.md`. Durable `specs/**/*.md` documents (excluding `specs/README.md`, `plan.md`, and `*.plan.md`) **MUST** carry YAML frontmatter with exact keys `type`, `title`, `description`, and `tags` (`type` in `Spec`, `Spec Requirements`, `Spec Gap`, `Spec Log`, `Spec Index`, `Spec Gap Index`). `scripts/check/audit_specs_hygiene.py --strict-gaps` enforces this contract.

## Requirement IDs

| Area | Prefix |
|---|---|
| Whole-project architecture | `R-ARCH-*` |
| PE/Unix bridge & shared memory | `R-BRG-*` |
| CoreAudio `AUHAL` & DSP backend | `R-BACK-*` |
| OpenAL 1.1 + EFX frontend | `R-OAL-*` |
| DirectSound 8 + DS3D + EAX frontend | `R-DS-*` |
| WASAPI (`mmdevapi`) frontend | `R-WASAPI-*` |
| XAudio2 (`2_7`/`2_9`) frontend | `R-XA2-*` |
| WinMM audio & MIDI | `R-WINMM-*` |
| Runtime configuration | `R-CFG-*` |
| Deployment & staging | `R-DEPLOY-*` |
| Tests & conformance | `R-TEST-*` |
| Tracing & observability | `R-TRACE-*` |
| Verification meta-policy & RT-safety | `R-VERIF-*` |
| Benchmarks & regression gates | `R-BENCH-*` |

### Domain Formal Obligation IDs (`F-<DOMAIN>-<N>.<M>`)

Machine-checked formal proof and reflection obligations owned by a domain spec MUST use the independent **`F-<DOMAIN>-<N>.<M>`** prefix rather than overloading functional `R-*` or appending domain contracts to `specs/verification/` (`R-VERIF-5.1`):

| Domain | Functional Prefix | Formal Obligation Prefix |
|---|---|---|
| Bridge & shared planes | `R-BRG-*` | `F-BRG-*` |
| CoreAudio & DSP backend | `R-BACK-*` | `F-BACK-*` |
| OpenAL frontend | `R-OAL-*` | `F-OAL-*` |
| DirectSound frontend | `R-DS-*` | `F-DS-*` |
| WASAPI frontend | `R-WASAPI-*` | `F-WASAPI-*` |
| XAudio2 frontend | `R-XA2-*` | `F-XA2-*` |
| WinMM / MIDI | `R-WINMM-*` | `F-WINMM-*` |
| ASIO driver | `R-ASIO-*` | `F-ASIO-*` |
| DirectMusic frontend | `R-DMUS-*` | `F-DMUS-*` |
| XACT frontend | `R-XACT-*` | `F-XACT-*` |
| SAPI TTS frontend | `R-SAPI-*` | `F-SAPI-*` |
| Runtime configuration | `R-CFG-*` | `F-CFG-*` |
| Tracing & observability | `R-TRACE-*` | `F-TRACE-*` |

Every `F-<DOMAIN>-*` clause MUST trace to its functional `R-*` requirement(s), declare its proof/reflection artifact (`DxcaCore.*`, TLA+ model, or `*.generated.hpp`), and state explicit exclusions.

- State one observable contract per ID and state the compatibility scope.
- Keep IDs stable. When retiring an obsolete requirement ID, never reuse its number: prefix its body with `*(Retired <date>. ID retained, not reused.)*` and record a `log.md` ADR if it meets the decision threshold.

## Normative Language (RFC 2119)

- Uppercase `MUST`, `MUST NOT`, `SHOULD`, `SHOULD NOT`, and `MAY` are normative assertions and belong in `requirements.md` and `spec.md`.
- `gap.md` and `log.md` **MUST NOT** introduce new normative requirements.

## Open Questions & TBD Markers

Unresolved architecture or compatibility choices belong in an `## Open Questions` section in `requirements.md` or `spec.md` with stable `Q-*` IDs (`Q-BACK-*`, `Q-OAL-*`, `Q-DS-*`, etc.), carrying options (optional), blocked IDs, and a required `Resolve when:` trigger (never an assignee or date). Mark undecided inline contracts `TBD(Q-...)`.

## Workflow

1. Update `requirements.md` when behavior or compatibility scope changes.
2. Update `spec.md` when ownership, data layout, ABI, ordering, or failure behavior changes.
3. Update `specs/<topic>/gap.md` for verified partial or missing work/evidence.
4. Append a `specs/<topic>/log.md` entry only if an accepted choice meets the [decision threshold](documentation_spec_decisions.rules.md#decision-threshold).
5. Run `bash scripts/run_python.sh scripts/check/audit_specs_hygiene.py --strict-gaps` and `git diff --check`.
