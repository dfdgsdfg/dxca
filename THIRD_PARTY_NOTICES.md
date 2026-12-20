# Third-Party Notices & Disclaimers

**dxca** is an independent, clean-room project licensed under the
**GNU Lesser General Public License v2.1 or later (`LGPL-2.1-or-later`)**
(see [LICENSE](LICENSE)).

Default packaged release binaries (`winedxca.so`, Windows PE DLLs, and
`dxca-mon`) contain **zero vendored third-party source code** and link only
against standard macOS system frameworks and Wine/MinGW PE import libraries.

---

## Optional Development, Profiling & Verification Tools

The following external tools and libraries are **not vendored** in this
repository and are **not linked into default release binaries**. Each remains
subject to its own license when installed and invoked separately by a developer
or user:

| Tool / Library | License | Role in `dxca` | Default Release Inclusion |
| --- | --- | --- | --- |
| **Perfetto** (Google) | Apache-2.0 | Optional host-Unix trace sink (`-Ddxca_perfetto=true`, default `false`); strictly forbidden on the PE side. | Not included |
| **GenMC** (MPI-SWS) | GPL-2.0 | Optional offline C11/RC11 memory-model verifier invoked externally via `tests/verification/genmc/run_genmc.sh`. | Not included |
| **Ephyra** (`tests/verification/fuzz/`, `dxca-ephyra`) | LGPL-2.1-or-later (project-authored) | Offline Rust C ABI protocol fuzzer and TLA+ counterexample replay harness (`-Ddxca_ephyra=true`, default `false`) with zero external crate dependencies. | Not included |
| **Lean 4** | Apache-2.0 | Offline theorem prover and C++23 table/function reflection toolchain (`formal/lean/`, stdlib-only). | Not included |
| **TLA+ / TLC** | MIT | Offline temporal model checker (`formal/tla/`). | Not included |
| **LLVM / Clang / libFuzzer / `llvm-mingw`** | Apache-2.0 with LLVM Exception / ISC | Build, cross-compilation, and offline fuzzing toolchains. | Not included |
| **Wine** | LGPL-2.1-or-later | Host execution environment and behavioral conformance oracle; no Wine source code is copied into `dxca`. | Not included |

---

## Clean-Room & Trademark Disclaimers

- **No affiliation or endorsement:** `dxca` is not affiliated with, endorsed by,
  or sponsored by Microsoft Corporation, Apple Inc., Creative Technology Ltd.,
  Steinberg Media Technologies GmbH, or any third-party game or middleware
  vendor.
- **API & protocol trademarks:**
  - *Windows*, *DirectSound*, *DirectMusic*, *WASAPI*, *WinMM*, *XAudio2*,
    *X3DAudio*, *XAPOFX*, *XACT*, and *SAPI* are trademarks or registered
    trademarks of Microsoft Corporation.
  - *macOS*, *Apple Silicon*, *CoreAudio*, *AudioToolbox*, *CoreMIDI*,
    *CoreMotion*, and *AirPods* are trademarks or registered trademarks of
    Apple Inc.
  - *OpenAL*, *EFX*, and *EAX* are trademarks or registered trademarks of
    Creative Technology Ltd.
  - *ASIO* is a trademark and software of Steinberg Media Technologies GmbH.
    `dxcaasio.dll` is an independent clean-room COM implementation; no
    Steinberg ASIO SDK source code or headers are redistributed.
- **Acoustic references:** References to *KEMAR* in HRTF documentation and code
  describe an analytical closed-form anthropometric HRIR model authored in
  `dxca`; no MIT KEMAR measurement dataset files are redistributed.
- **No warranty:** As stated in Sections 15 and 16 of [LICENSE](LICENSE),
  `dxca` is provided **"AS IS"**, without warranty of any kind, express or
  implied, to the maximum extent permitted by applicable law.
