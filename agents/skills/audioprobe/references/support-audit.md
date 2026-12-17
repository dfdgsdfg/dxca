# Target-App Audio Support Audit Workflow

Use this workflow when auditing a real Windows title (for example *S.T.A.L.K.E.R.: Call of Pripyat*, or future Phase 2 DirectSound titles) against `dxca`'s PE frontend, shared-plane bridge, and CoreAudio `AUHAL` / `MixerRt` implementation.

## Step 1: Preflight and owning-module inventory

1. Run `probe_pe_audio.py preflight --json` on the `.exe` and sibling engine/middleware DLLs.
2. Check architecture (`PE32` x86 vs `PE32+` x64), section entropy (`>= 7.2` warns packed), and which binary actually imports `OpenAL32.dll`, `dsound.dll`, `winmm.dll`, `mmdevapi.dll`, or `xaudio2_*.dll`.

## Step 2: Import, extension, and GUID support audit

1. For OpenAL titles, run `probe_pe_audio.py audit-openal <binary> --json`:
   - Confirm `missingImports` is empty against `src/openal/openal32.def` (check custom exports like X-Ray `?pLog@@3P6AXPAD@ZA`).
   - Inspect `probedExtensions` (`ALC_ENUMERATION_EXT`, `ALC_EXT_EFX`, `EAX2.0`, `EAX_RAM`) and `guids` (`DSPROPSETID_EAX20_Listener`, etc.).
2. For DirectSound/WASAPI/XAudio2 titles, run `scan-audio --json` and inspect COM interface creation + `vtable` calls via `decode-slot`.

## Step 3: Call-site & state-machine audit vs `dxca`

1. Trace each high-risk lifecycle path with `xref` and annotated `disasm`:
   - **Device enumeration**: check whether the engine compares `alcGetString(dev, ALC_DEVICE_SPECIFIER)` back against the requested device name, rejects `"Generic Hardware"`, or calls `alcGetIntegerv` with unusual counts.
   - **Streaming queue lifecycle**: check `alSourceQueueBuffers`, `alSourceUnqueueBuffers`, `alSourceStop` + `alSourcei(AL_BUFFER, 0)` detach behavior, `AL_SOURCE_STATE` transitions (`AL_INITIAL` vs `AL_STOPPED`), and underrun restart logic.
   - **EAX / EFX probing**: verify whether extensions are queried via `alIsExtensionPresent` vs `alcIsExtensionPresent`, how `EAXGet`/`EAXSet` test round-trips work (`immediate` vs `0x80000000` deferred), and how `NaN` / out-of-range parameters are handled.
2. Cross-check every discovered behavior across `dxca`'s layers:
   - PE frontend (`src/openal/` or future `src/dsound/`)
   - Shared-plane POD wire (`include/dxca/shared_planes.h`, `src/winedxca/`)
   - Unix DSP / session runtime (`src/dxca/runtime/audio_session.cpp`, `src/dxca/dsp/mixer_rt.cpp`)

## Step 4: Runtime cross-validation and clean-room PBT locking

Static inspection only proves reachability; always correlate and lock behaviors cleanly:
1. Verify live runtime execution under Wine (`DXCA_METRICS=1`, `DXCA_EAX=1`, `DXCA_TAP_WAV_PATH`, `xctrace`) checking `rt_underruns=0`, `control_ring_stalls=0`, and non-silent audio/tail output.
2. Convert discovered API usage patterns into clean-room behavioral PBT generators in `tests/native/` (`AudioSession::createSteppable`) and `tests/integration/` (PE integration executables) so regressions are caught automatically before wild runs.
3. Classify findings as:
   - **Confirmed defect** -> fix cleanly + add regression check.
   - **Confirmed capability/path mismatch** -> align caps/extension strings or document gap.
   - **Supported and verified** -> record call sites & runtime metrics in `specs/<domain>/log.md`.
   - **Static-only / unreached** -> note clearly without claiming runtime coverage.
