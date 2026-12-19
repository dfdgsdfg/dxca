---
description: Verification and correctness discipline for real-time audio DSP, lock-free shared rings, cursors, and CoreAudio AUHAL
paths:
  - "src/**/*"
  - "tests/**/*"
  - "specs/verification/**/*"
  - "specs/backend/**/*"
globs: "{src,tests}/**/*.{h,hpp,c,cpp,mm}"
alwaysApply: false
---

# Real-Time Audio Verification & Correctness (`verification_audio.rules.md`)

Changes to `SharedControlRing`, `SharedPcmPool`, `SharedCursorTable`, epoch reclamation, DSP mixing/resampling, or CoreAudio `AUHAL` lifecycle **MUST** satisfy all four layers below rather than relying on wild game audio listening alone:

1. **Deterministic offline PCM oracle (`renderBlock`):**
   Every DSP transform (format conversion, resampler, 3D attenuation/Doppler, EFX/EAX reverb, limiter, circular stream wrap) **MUST** run through a pure CPU `renderBlock()` path with no CoreAudio hardware dependency, verified in `tests/native/` via RMS, peak, SNR, and frequency/phase assertions.
2. **Hard-RT IOProc safety audit:**
   The `AUHAL` render callback and its transitive DSP callees **MUST** pass allocation/lock/ObjC symbol audits and debug `dxca_rt_alloc_guard` checks (zero `malloc`/`free`, zero blocking locks, zero `objc_msgSend`, zero syscalls).
3. **Epoch-waterline lifetime safety:**
   Unix control threads **MUST NOT** free or reuse PCM slabs, voice descriptors, or effect buffers while `currentRetiredEpoch > completedRenderEpoch`.
4. **Closed-loop tri-oracle formal binding ([formal.rules.md](formal.rules.md), [verification.rules.md](verification.rules.md)):**
   Discrete protocol, boundary-validator, ID-partition, DAG, SeqLock, and index-math changes **MUST** stay bound across the closed loop `Lean 4 (DxcaCore) <-> C++ (src/dxca/protocol/, wire_validate.hpp, generated/) <-> TLA+ (safety/liveness/counterexample) <-> Ephyra/Temporal Hunters`, carrying `@formal-binding` and passing `dxca-verify-lean-core`, `dxca-core-lean-differential-spec`, `verify_tla_prop_binding.py`, `hunt_ephyra.py`, and `hunt_temporal.py`.
