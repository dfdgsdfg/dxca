---
type: "Spec Requirements"
title: "ASIO Driver Requirements"
description: "Clean-room LGPL-2.1-or-later COM ASIO driver (dxcaasio.dll) requirements, i386 ABI contract, and shared-memory audio routing."
tags: [specs, asio, requirements]
---

# ASIO Driver Requirements

Defines the clean-room LGPL-2.1-or-later **dxca ASIO** COM driver (`dxcaasio.dll`) exposing low-latency planar PCM I/O to Wine hosts over `winedxca` without proprietary SDK headers.

## 1. COM Registration & i386 ABI

**R-ASIO-1.1** `dxcaasio.dll` MUST expose `DllGetClassObject`, `DllCanUnloadNow`, `DllRegisterServer`, and `DllUnregisterServer`, registering COM class `{D9CA4510-7A21-4E8B-9C31-445843410101}` under `HKLM\SOFTWARE\ASIO\dxca ASIO` (`CLSID` and `Description`).

**R-ASIO-1.2** On 32-bit `i386` PE builds, all 21 ASIO interface methods after `IUnknown` (`init` through `future`) MUST use `__thiscall` (`DXCA_ASIO_THISCALL`) matching Windows host expectations.

**R-ASIO-1.3** `dxcaasio.dll` MUST implement clean-room ASIO types without proprietary third-party headers: `init`, `getDriverName`, `getDriverVersion`, `getErrorMessage`, `getChannels`, `getLatencies`, `getBufferSize`, `canSampleRate`, `getSampleRate`, `setSampleRate`, `getClockSources`, `setClockSource`, `getSamplePosition`, `getChannelInfo`, `createBuffers`, `disposeBuffers`, `start`, `stop`, `controlPanel`, `future`, and `outputReady`.

## 2. Buffering, Format & Hard-RT Isolation

**R-ASIO-2.1** Channel layout MUST expose 2 input channels and 2 output channels using `Int32LSB` (`sampleType = 18`), discrete power-of-two/64-aligned frame sizes (`64`–`2048`, preferred `256`, granularity `64`), and standard rates (`44100`, `48000`, `88200`, `96000` Hz).

**R-ASIO-2.2** Double-buffer `bufferSwitch` / `bufferSwitchTimeInfo` callbacks MUST run on a QPC-paced PE pump thread promoted via `avrt.dll` (`AvSetMmThreadCharacteristicsW`) submitting interleaved `float32` slabs over `SharedPcmPool` and `DXCA_CMD_VOICE_QUEUE_BUFFER` without blocking the host `AUHAL` IOProc.

**R-ASIO-2.3** `dxcaasio.dll::controlPanel()` MUST present a self-contained Win32 settings dialog parented to the host `HWND` supplied via `init(sysHandle)` allowing buffer-frame (`64..2048`) and sample-rate (`44100/48000/88200/96000` Hz) selection persisted under `HKCU\SOFTWARE\dxca\ASIO`, triggering `kAsioMsgResetRequest` (and `sampleRateDidChange` if altered) on confirmation while honoring `DXCA_ASIO_HEADLESS=1` for non-interactive tests.

## 3. Formal Obligations (`F-ASIO-*`)

**F-ASIO-1.1** *(Traces to `R-ASIO-2.1`, `R-ASIO-2.2`)* `AsioDoubleBufferPump` MUST reject `disposeBuffers` while a host `bufferSwitch` callback is active, `encodeSplit64`/`decodeSplit64` MUST round-trip every 64-bit counter without loss, `clampBufferFrames` MUST map arbitrary requests into `[64, 2048]` aligned to `64`, and ASIO Voice/Buffer IDs MUST stay within their disjoint `id_space.h` slices (`DxcaCore.FrontendProtocols`, `DxcaCore.IdSpace`, `AsioDoubleBufferPump.tla`, 9/9 tri-oracle replay). *Exclusions:* Win32 QPC host thread scheduling jitter and `Int32LSB` DAW plugin DSP.

**F-ASIO-2.1** *(Traces to `R-ASIO-2.1`, `R-ASIO-2.2`)* ASIO latency calculation (`computeAsioLatencies`: `inputLatency ∈ [64, 2048]` 64-aligned, `outputLatency = 2 * inputLatency`) and planar `float32 <-> Int32LSB` sample scaling bounds (`asioScaleSampleMilliToInt32 ∈ [-2147483647, +2147483647]`, exact zero preservation) MUST satisfy `DxcaCore.PeripheralSemantics`. *Exclusions:* host DAW plugin internal processing latency.
