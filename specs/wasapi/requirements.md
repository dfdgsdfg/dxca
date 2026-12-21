---
type: "Spec Requirements"
title: "WASAPI Frontend Requirements"
description: "mmdevapi.dll COM surface, shared-mode event-driven buffering, zero-syscall IAudioClock, and CoreAudio hot-switch recovery (Phase 3)."
tags: [specs, wasapi, requirements]
---

# WASAPI Frontend Requirements

Defines contracts for `mmdevapi.dll` (Phase 3), enabling `dxca` to serve modern middleware (`FMOD Studio`, `Wwise`, `FAudio`, `SDL2`) and Wine's `winmm` `waveOut` stack directly over CoreAudio `AUHAL`. Phase 1 remains focused on `openal32.dll`.

## 1. COM Surface & Device Enumeration

**R-WASAPI-1.1** `mmdevapi.dll` MUST expose `IMMDeviceEnumerator`, `IMMDeviceCollection`, `IMMDevice`, `IAudioClient`, `IAudioClient2`, `IAudioClient3`, `IAudioRenderClient`, `IAudioCaptureClient`, `IAudioClock`, `ISimpleAudioVolume`, and `IMMNotificationClient`.

**R-WASAPI-1.2** `IMMDeviceEnumerator::EnumAudioEndpoints` and `GetDefaultAudioEndpoint` MUST report coherent CoreAudio output and capture endpoint metadata (`eRender`, `eCapture`, `eConsole`, `eMultimedia`, `eCommunications`) without requiring PE apps to manage macOS `AudioDeviceID`s directly.

## 2. Shared-Mode Ring, Rate Conversion & Lock-Free Clock

**R-WASAPI-2.1** `IAudioClient::Initialize` MUST support `AUDCLNT_SHAREMODE_SHARED`, `AUDCLNT_STREAMFLAGS_EVENTCALLBACK`, and `AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM` (transparent host sample-rate/format conversion to eliminate macOS 48 kHz / 96 kHz sample-rate crackling).

**R-WASAPI-2.2** `IAudioRenderClient::GetBuffer` and `ReleaseBuffer` MUST map circular slices in `SharedPcmPool` without per-frame heap allocation or synchronous `wine_unix_call` copies.

**R-WASAPI-2.3** `IAudioClient::GetCurrentPadding` and `IAudioClock::GetPosition` MUST read `SharedCursorTable` atomics directly on PE with zero syscalls while preserving monotonic frame-position invariants.

## 3. Device Hot-Switch & Middleware Sink Compatibility

**R-WASAPI-3.1** When virtual default-endpoint routing is active, switching macOS default audio output (speakers <-> AirPods/USB DAC) MUST seamlessly rebind the underlying `AUHAL` stream without returning `AUDCLNT_E_DEVICE_INVALIDATED` or permanently silencing active `IAudioClient` streams.

**R-WASAPI-3.2** `mmdevapi.dll` MUST interoperate cleanly as the audio sink for Wine's `winmm` `waveOut`, `FAudio`, `FMOD Studio`, `Wwise`, and `SDL2`.

## 4. Formal Obligations (`F-WASAPI-*`)

**F-WASAPI-1.1** *(Traces to `R-WASAPI-2.1`, `R-WASAPI-2.2`, `R-WASAPI-2.3`)* `WasapiEventRing` padding (`computeWasapiPaddingFrames`), `hnsToFrames`/`framesToHns` conversion monotonicity, rewind-when-stopped, and event-driven wake signaling MUST preserve `0 <= padding <= bufferFrames` and `EventuallyDrained` progress (`DxcaCore.FrontendProtocols`, `WasapiEventRing.tla`, 9/9 tri-oracle replay), while WASAPI Voice/Buffer IDs MUST stay within their disjoint `id_space.h` slices (`DxcaCore.IdSpace`). *Exclusions:* COM endpoint property-store formatting and CoreAudio hardware clock drift.

**F-WASAPI-2.1** *(Traces to `R-WASAPI-1.1`, `R-WASAPI-2.1`)* WASAPI `ISimpleAudioVolume` / `IChannelAudioVolume` stereo gain and pan lowering (`computeWasapiGainPanMilli`) MUST strictly mute to `(0, 0)` when muted, bound linear gain to `[0, 1000]` milli, and bound pan to `[-1000, 1000]` milli (`DxcaCore.SpatialAndCoreAudio`). *Exclusions:* logarithmic slider perception curve aesthetics.
