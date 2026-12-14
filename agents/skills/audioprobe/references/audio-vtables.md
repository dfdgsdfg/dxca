# Audio COM Vtable Slot Reference

Method slot indices (`slot`, 32-bit x86 `+4 * slot`, 64-bit x64 `+8 * slot`) verified against standard Windows DirectSound / WASAPI / XAudio2 COM declarations. All interfaces inherit `IUnknown` (`0: QueryInterface`, `1: AddRef`, `2: Release`).

## DirectSound (`dsound.h`)

### `IDirectSound8`

| Slot | x86 | x64 | Method |
|---|---|---|---|
| 0–2 | `0x00–0x08` | `0x00–0x10` | `QueryInterface`, `AddRef`, `Release` |
| 3 | `0x0c` | `0x18` | `CreateSoundBuffer` |
| 4 | `0x10` | `0x20` | `GetCaps` |
| 5 | `0x14` | `0x28` | `DuplicateSoundBuffer` |
| 6 | `0x18` | `0x30` | `SetCooperativeLevel` |
| 7 | `0x1c` | `0x38` | `Compact` |
| 8 | `0x20` | `0x40` | `GetSpeakerConfig` |
| 9 | `0x24` | `0x48` | `SetSpeakerConfig` |
| 10 | `0x28` | `0x50` | `Initialize` |
| 11 | `0x2c` | `0x58` | `VerifyCertification` |

### `IDirectSoundBuffer8`

| Slot | x86 | x64 | Method |
|---|---|---|---|
| 3 | `0x0c` | `0x18` | `GetCaps` |
| 4 | `0x10` | `0x20` | `GetCurrentPosition` |
| 5 | `0x14` | `0x28` | `GetFormat` |
| 6 | `0x18` | `0x30` | `GetVolume` |
| 7 | `0x1c` | `0x38` | `GetPan` |
| 8 | `0x20` | `0x40` | `GetFrequency` |
| 9 | `0x24` | `0x48` | `GetStatus` |
| 10 | `0x28` | `0x50` | `Initialize` |
| 11 | `0x2c` | `0x58` | `Lock` |
| 12 | `0x30` | `0x60` | `Play` |
| 13 | `0x34` | `0x68` | `SetCurrentPosition` |
| 14 | `0x38` | `0x70` | `SetFormat` |
| 15 | `0x3c` | `0x78` | `SetVolume` |
| 16 | `0x40` | `0x80` | `SetPan` |
| 17 | `0x44` | `0x88` | `SetFrequency` |
| 18 | `0x48` | `0x90` | `Stop` |
| 19 | `0x4c` | `0x98` | `Unlock` |
| 20 | `0x50` | `0xa0` | `Restore` |
| 21 | `0x54` | `0xa8` | `SetFX` |
| 22 | `0x58` | `0xb0` | `AcquireResources` |
| 23 | `0x5c` | `0xb8` | `GetObjectInPath` |

### `IDirectSound3DListener` (`0..18`) & `IDirectSound3DBuffer` (`0..16`) & `IDirectSoundNotify` / `IKsPropertySet`

- `IDirectSound3DListener`: `3 GetAllParameters`, `4 GetDistanceFactor`, `5 GetDopplerFactor`, `6 GetOrientation`, `7 GetPosition`, `8 GetRolloffFactor`, `9 GetVelocity`, `10 SetAllParameters`, `11 SetDistanceFactor`, `12 SetDopplerFactor`, `13 SetOrientation`, `14 SetPosition`, `15 SetRolloffFactor`, `16 SetVelocity`, `17 CommitDeferredSettings`.
- `IDirectSound3DBuffer`: `3 GetAllParameters`, `4 GetConeAngles`, `5 GetConeOrientation`, `6 GetConeOutsideVolume`, `7 GetMaxDistance`, `8 GetMinDistance`, `9 GetMode`, `10 GetPosition`, `11 GetVelocity`, `12 SetAllParameters`, `13 SetConeAngles`, `14 SetConeOrientation`, `15 SetConeOutsideVolume`, `16 SetMaxDistance`, `17 SetMinDistance`, `18 SetMode`, `19 SetPosition`, `20 SetVelocity`.
- `IDirectSoundNotify`: `3 SetNotificationPositions`.
- `IKsPropertySet`: `3 Set`, `4 Get`, `5 QuerySupport`.
- `IDirectSoundCapture8`: `3 CreateCaptureBuffer`, `4 GetCaps`, `5 Initialize`.
- `IDirectSoundCaptureBuffer8`: `3 GetCaps`, `4 GetCurrentPosition`, `5 GetFormat`, `6 GetStatus`, `7 Initialize`, `8 Lock`, `9 Start`, `10 Stop`, `11 Unlock`, `12 GetObjectInPath`, `13 GetFXStatus`.

## WASAPI (`mmdeviceapi.h`, `audioclient.h`)

- `IMMDeviceEnumerator`: `3 EnumAudioEndpoints`, `4 GetDefaultAudioEndpoint`, `5 GetDevice`, `6 RegisterEndpointNotificationCallback`, `7 UnregisterEndpointNotificationCallback`.
- `IAudioClient`: `3 Initialize`, `4 GetBufferSize`, `5 GetStreamLatency`, `6 GetCurrentPadding`, `7 IsFormatSupported`, `8 GetMixFormat`, `9 GetDevicePeriod`, `10 Start`, `11 Stop`, `12 Reset`, `13 SetEventHandle`, `14 GetService`.
- `IAudioRenderClient`: `3 GetBuffer`, `4 ReleaseBuffer`.
- `IAudioCaptureClient`: `3 GetBuffer`, `4 ReleaseBuffer`, `5 GetNextPacketSize`.
- `IAudioClock`: `3 GetFrequency`, `4 GetPosition`, `5 GetCharacteristics`.

## XAudio2 (`xaudio2.h` 2.7 / 2.9)

- `IXAudio2`: `3 RegisterForCallbacks`, `4 UnregisterForCallbacks`, `5 CreateSourceVoice`, `6 CreateSubmixVoice`, `7 CreateMasteringVoice`, `8 StartEngine`, `9 StopEngine`, `10 CommitChanges`, `11 GetPerformanceData`, `12 SetDebugConfiguration`.
- `IXAudio2SourceVoice` (after `IXAudio2Voice` base slots `0..18`): `19 Start`, `20 Stop`, `21 SubmitSourceBuffer`, `22 FlushSourceBuffers`, `23 Discontinuity`, `24 ExitLoop`, `25 GetState`, `26 SetFrequencyRatio`, `27 GetFrequencyRatio`, `28 SetSourceSampleRate`.
