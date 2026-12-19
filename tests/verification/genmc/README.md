# Opt-In GenMC C11/RC11 Memory-Model Verification (`tests/verification/genmc/`)

Bounded stateless model-checking harnesses for **dxca**'s lock-free C/C++11
concurrency primitives under C11/RC11 (`relaxed` / `acquire` / `release` /
`seq_cst`).

Complements:
- **Lean 4** (`formal/lean/DxcaCore/`): unbounded arithmetic, wire bounds, and
  index proofs.
- **TLA+ / TLC** (`formal/tla/`): abstract protocol interleaving safety &
  weak-fair progress under sequential consistency.
- **GenMC** (`tests/verification/genmc/`): weak-memory-order soundness of the
  actual atomic operations (`LDAR`/`STLR`/`DMB` lowering on ARM64 and
  Store-Load ordering on x86/x64).

## Harnesses

| Harness | Production source | Verified property | `-DMUTANT_BUG` negative control |
|---|---|---|---|
| `control_ring_doorbell.c` | `src/winedxca/pe/winedxca_bridge.cpp`, `src/dxca/runtime/audio_session.cpp` | Zero Store-Buffering lost wakeup between `writeOffset` publish and `doorbellState` sleep recheck | Drops `writeOffset` store from `seq_cst` to `release` |
| `mixer_seqlock.c` | `src/dxca/dsp/mixer_rt.cpp`, `src/dxca/coreaudio/head_tracker_coremotion.mm`, `include/dxca/live_status.h` | Torn-free SeqLock reads under concurrent writer updates | Drops writer release fence and reader acquire fence |
| `shared_cursor_publish.c` | `src/dxca/dsp/mixer_rt.cpp::atomicPublishCursor`, PE frontend readers | Readers acquiring `notifyEpoch` or `completedRenderEpoch` observe coherent cursor fields | Drops `notifyEpoch` store to `relaxed` |
| `spsc_ring_publish.c` | `src/dxca/tracing/rt_trace_ring.cpp`, `src/dxca/dsp/mixer_rt.cpp`, `src/dxca/coreaudio/auhal_capture.cpp` | SPSC payload visibility across `writeIdx` publish/acquire | Drops publish store to `relaxed` |
| `epoch_reclaim_waterline.c` | `src/dxca/dsp/mixer_rt.cpp::completedRenderEpoch_`, `src/dxca/runtime/audio_session.cpp::reapRetiredSlabs` | `completedRenderEpoch` release/acquire prevents premature reclamation of in-flight PCM slab | Drops epoch publish store to `relaxed` |

## Running

```sh
# With GenMC installed (exhaustive RC11 verification + -DMUTANT_BUG negative controls):
bash tests/verification/genmc/run_genmc.sh

# CI strict mode (fails if genmc binary is missing):
bash tests/verification/genmc/run_genmc.sh --strict

# Without GenMC installed (compile + native pthread smoke check on all 5 harnesses):
bash tests/verification/genmc/run_genmc.sh --compile-only
```
