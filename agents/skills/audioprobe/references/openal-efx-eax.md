# OpenAL 1.1, EFX & EAX 2.0 Reference Tables

Unlike DirectSound, WASAPI, and XAudio2 ([audio COM vtables](audio-vtables.md)), OpenAL (`OpenAL32.dll`, `wrap_oal.dll`, `soft_oal.dll`) uses a **flat C ABI** (`__cdecl` on both 32-bit x86 and 64-bit x64) plus dynamic function resolution via `alGetProcAddress` / `alcGetProcAddress`.

## Dispatch & Probe Model

- **Static IAT imports**: core `al*` and `alc*` symbols live directly in the DLL import table (`PeImage.parse_iat_slots()` maps exact IAT VAs).
- **Dynamic extension pointers**: `ALC_EXT_EFX` entry points (`alGenEffects`, `alGenFilters`, `alGenAuxiliaryEffectSlots`, etc.), `ALC_EXT_THREAD_LOCAL_CONTEXT` (`alcSetThreadContext`), and **EAX 2.0** (`EAXSet`, `EAXGet`) are normally fetched via `alGetProcAddress("...")` / `alcGetProcAddress(dev, "...")` after checking `alIsExtensionPresent` / `alcIsExtensionPresent`.
- **X-Ray 1.6 (`xrSound.dll`) quirks**:
  - Imports optional `OpenAL32.dll` data export `?pLog@@3P6AXPAD@ZA` at load time (`dxca` exports this symbol).
  - Probes `"ALC_EXT_EFX"` via **`alIsExtensionPresent`** (as well as `"EAX2.0"`..`"EAX5.0"` and `"EAX_RAM"`), not only `alcIsExtensionPresent`.
  - Passes count `4` (thinking byte size instead of element count `1`) to `alcGetIntegerv(dev, ALC_MAJOR_VERSION / ALC_MINOR_VERSION, 4, &val)`.
  - Calls `alSourceStop` + `alSourcei(src, AL_BUFFER, 0)` to reset streaming sources cleanly to `AL_INITIAL` before immediate `alBufferData` refill.
  - Passes `-z` (OpenAL right-handed coordinate flip) to `alSource3f(AL_POSITION)` and `alListenerfv(AL_ORIENTATION)`.

---

## Core `AL` Enum Constants

| Hex | Name | Usage |
|---|---|---|
| `0x0202` | `AL_SOURCE_RELATIVE` | Source `bool` (`alSourcei`) |
| `0x1001` | `AL_CONE_INNER_ANGLE` | Source scalar (`deg`) |
| `0x1002` | `AL_CONE_OUTER_ANGLE` | Source scalar (`deg`) |
| `0x1003` | `AL_PITCH` | Source `float` |
| `0x1004` | `AL_POSITION` | Listener / Source `3f`/`fv` |
| `0x1005` | `AL_DIRECTION` | Source `3f`/`fv` |
| `0x1006` | `AL_VELOCITY` | Listener / Source `3f`/`fv` |
| `0x1007` | `AL_LOOPING` | Source `bool` (`alSourcei`) |
| `0x1009` | `AL_BUFFER` | Source attached buffer (`0` detaches) |
| `0x100A` | `AL_GAIN` | Listener / Source `float` |
| `0x100D` | `AL_MIN_GAIN` | Source `float` `[0..1]` |
| `0x100E` | `AL_MAX_GAIN` | Source `float` `[0..1]` |
| `0x100F` | `AL_ORIENTATION` | Listener 6-float `at[3], up[3]` |
| `0x1010` | `AL_SOURCE_STATE` | Query (`alGetSourcei`) |
| `0x1011`..`0x1014` | `AL_INITIAL`, `AL_PLAYING`, `AL_PAUSED`, `AL_STOPPED` | Returned source state enums |
| `0x1015` / `0x1016` | `AL_BUFFERS_QUEUED` / `AL_BUFFERS_PROCESSED` | Streaming queue queries |
| `0x1020` / `0x1021` | `AL_REFERENCE_DISTANCE` / `AL_ROLLOFF_FACTOR` | Attenuation parameters |
| `0x1022` / `0x1023` | `AL_CONE_OUTER_GAIN` / `AL_MAX_DISTANCE` | Cone / Attenuation parameters |
| `0x1024`..`0x1026` | `AL_SEC_OFFSET`, `AL_SAMPLE_OFFSET`, `AL_BYTE_OFFSET` | Source cursor seek/query |
| `0x1027` | `AL_SOURCE_TYPE` (`0x1028 STATIC`, `0x1029 STREAMING`, `0x1030 UNDETERMINED`) | Query source mode |
| `0x1100`..`0x1103` | `AL_FORMAT_MONO8/16`, `AL_FORMAT_STEREO8/16` | Core PCM formats |
| `0x10010` / `0x10011` | `AL_FORMAT_MONO_FLOAT32` / `AL_FORMAT_STEREO_FLOAT32` | `AL_EXT_FLOAT32` |
| `0x1204`..`0x1212` | `QUAD8..32`, `REAR8..32`, `51CHN8..32`, `61CHN8..32`, `71CHN8..32` | `AL_EXT_MCFORMATS` |
| `0x2001`..`0x2004` | `AL_FREQUENCY`, `AL_BITS`, `AL_CHANNELS`, `AL_SIZE` | `alGetBufferi` queries |
| `0xA001`..`0xA005` | `AL_INVALID_NAME/ENUM/VALUE/OPERATION`, `AL_OUT_OF_MEMORY` | `alGetError()` |
| `0xB001`..`0xB004` | `AL_VENDOR`, `AL_VERSION`, `AL_RENDERER`, `AL_EXTENSIONS` | `alGetString()` |
| `0xC000` / `0xC001` / `0xC003` | `AL_DOPPLER_FACTOR`, `AL_DOPPLER_VELOCITY`, `AL_SPEED_OF_SOUND` | Global kinematics |
| `0xD000`..`0xD006` | `AL_DISTANCE_MODEL` + 6 model enums (`INVERSE`..`EXPONENT_CLAMPED`) | Global attenuation |

## `ALC` Enum Constants

| Hex | Name | Usage |
|---|---|---|
| `0x1000` / `0x1001` | `ALC_MAJOR_VERSION` / `ALC_MINOR_VERSION` | `alcGetIntegerv` |
| `0x1002` / `0x1003` | `ALC_ATTRIBUTES_SIZE` / `ALC_ALL_ATTRIBUTES` | `alcGetIntegerv` |
| `0x1004`..`0x1006` | `ALC_DEFAULT_DEVICE_SPECIFIER`, `ALC_DEVICE_SPECIFIER`, `ALC_EXTENSIONS` | `alcGetString` (`ALC_ENUMERATION_EXT`) |
| `0x1012` / `0x1013` | `ALC_DEFAULT_ALL_DEVICES_SPECIFIER` / `ALC_ALL_DEVICES_SPECIFIER` | `ALC_ENUMERATE_ALL_EXT` |
| `0x0310`..`0x0313` | `ALC_CAPTURE_DEVICE_SPECIFIER`, `ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER`, `ALC_CAPTURE_SAMPLES`, `ALC_CONNECTED` | `ALC_EXT_CAPTURE` / connection state |
| `0x20001`..`0x20003` | `ALC_EFX_MAJOR_VERSION`, `ALC_EFX_MINOR_VERSION`, `ALC_MAX_AUXILIARY_SENDS` | `ALC_EXT_EFX` device queries |

## `ALC_EXT_EFX` Enum Constants

| Hex | Name | Usage |
|---|---|---|
| `0x20004`..`0x20009` | `AL_METERS_PER_UNIT`, `AL_DIRECT_FILTER`, `AL_AUXILIARY_SEND_FILTER`, `AL_AIR_ABSORPTION_FACTOR`, `AL_ROOM_ROLLOFF_FACTOR`, `AL_CONE_OUTER_GAINHF` | Listener / Source EFX params |
| `0x8001` | `AL_EFFECT_TYPE` / `AL_FILTER_TYPE` | Object type param |
| `0x0001` / `0x8000` | `AL_EFFECT_REVERB` / `AL_EFFECT_EAXREVERB` | Supported reverb effects (`0x0000 NULL`) |
| `0x0001`..`0x0003` | `AL_FILTER_LOWPASS` / `HIGHPASS` / `BANDPASS` | Filter types (`0x0000 NULL`) |
| `0x0001`..`0x0003` (slot) | `AL_EFFECTSLOT_EFFECT`, `AL_EFFECTSLOT_GAIN`, `AL_EFFECTSLOT_AUXILIARY_SEND_AUTO` | Auxiliary Effect Slot params |
| `0x0001`..`0x000D` (reverb) | `AL_REVERB_DENSITY` .. `AL_REVERB_DECAY_HFLIMIT` | Standard EFX Reverb params |
| `0x0001`..`0x0017` (eaxreverb) | `AL_EAXREVERB_DENSITY` .. `AL_EAXREVERB_DECAY_HFLIMIT` | EAX Reverb params |

## `EAX 2.0` (`EAXSet` / `EAXGet`) Reference

- **Property Set GUIDs**:
  - `DSPROPSETID_EAX20_ListenerProperties`: `{0306A6A8-B224-11d2-99E5-0000E8D8C722}`
  - `DSPROPSETID_EAX20_BufferProperties`: `{0306A6A7-B224-11d2-99E5-0000E8D8C722}`
- **Deferred bit**: `0x80000000` OR'd into `property` defers application until a commit call with `baseProp == 0` (`DSPROPERTY_EAXLISTENER_NONE` / `COMMITDEFERREDSETTINGS`).
- **Listener properties (`baseProp = 0..15`)**: `0 NONE`, `1 ALLPARAMETERS` (56B), `2 ROOM` (`int32` mB), `3 ROOMHF` (`int32` mB), `4 ROOMROLLOFFFACTOR` (`float`), `5 DECAYTIME` (`float` s), `6 DECAYHFRATIO` (`float`), `7 REFLECTIONS` (`int32` mB), `8 REFLECTIONSDELAY` (`float` s), `9 REVERB` (`int32` mB), `10 REVERBDELAY` (`float` s), `11 ENVIRONMENT` (`uint32`), `12 ENVIRONMENTSIZE` (`float` m), `13 ENVIRONMENTDIFFUSION` (`float`), `14 AIRABSORPTIONHF` (`float` mB), `15 FLAGS` (`uint32`).
- **Buffer properties (`baseProp = 0..14`)**: `0 NONE`, `1 ALLPARAMETERS` (52B), `2 DIRECT`, `3 DIRECTHF`, `4 ROOM`, `5 ROOMHF`, `6 ROOMROLLOFFFACTOR`, `7 OBSTRUCTION`, `8 OBSTRUCTIONLFRATIO`, `9 OCCLUSION`, `10 OCCLUSIONLFRATIO`, `11 OCCLUSIONROOMRATIO`, `12 OUTSIDEVOLUMEHF`, `13 AIRABSORPTIONFACTOR`, `14 FLAGS`.
