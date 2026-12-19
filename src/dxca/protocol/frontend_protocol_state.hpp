// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BACK-1.2, F-WASAPI-1.1, F-ASIO-1.1, F-WINMM-1.1, F-XA2-1.1 | lean: DxcaCore.VoiceAndSwitch, DxcaCore.FrontendProtocols | tla: AudioHotSwitch.tla, WasapiEventRing.tla, AsioDoubleBufferPump.tla, MidiInFifo.tla, XAudio2VoiceGraph.tla
#pragma once

#include <cstdint>

namespace dxca::protocol {

// 1-to-1 mirror of SharedCaptureRing.tla
struct CaptureRingModel {
  uint32_t capacity = 4u;
  uint32_t maxWrite = 16u;
  uint32_t writeOffset = 0u;
  uint32_t readOffset = 0u;
  uint32_t overrunCount = 0u;
  uint32_t producedBytes = 0u;
  bool active = true;
  bool allowOverflowCorrupt = false;

  bool produceChunk(uint32_t n) noexcept;
  bool consumeChunk(uint32_t n) noexcept;

  bool readerNotAheadOfWriter() const noexcept;
  bool noCaptureRingOverflow() const noexcept;
};

// 1-to-1 mirror of AudioHotSwitch.tla
struct HotSwitchModel {
  uint32_t maxSwitches = 4u;
  bool unitRunning = true;
  uint32_t configuredRate = 48000u;
  uint32_t pendingRate = 48000u;
  uint32_t reconfigCount = 0u;
  uint32_t lastMixedRate = 48000u;
  bool inCallback = false;
  bool allowStaleMix = false;

  bool enterCallback() noexcept;
  bool exitCallback() noexcept;
  bool requestSwitch(uint32_t rate) noexcept;
  bool pauseForSwitch() noexcept;
  bool completeSwitchBarrier() noexcept;

  bool noStaleRateMix() const noexcept;
};

// 1-to-1 mirror of WasapiEventRing.tla
struct WasapiEventRingModel {
  uint32_t bufferFrames = 2u;
  uint32_t maxTotal = 16u;
  uint32_t written = 0u;
  uint32_t played = 0u;
  bool running = false;
  bool eventSignaled = false;
  bool allowUnsafeOverflow = false;
  uint32_t eventsSignaled = 0u;

  bool startStream() noexcept;
  bool stopStream() noexcept;
  bool rewindStream() noexcept;
  bool writeFrames() noexcept;
  bool advancePlay() noexcept;
  bool consumeEvent() noexcept;

  bool paddingBounded() const noexcept;
};

enum class AsioPumpState : uint8_t {
  Idle = 0u,
  Prepared = 1u,
  Running = 2u,
  Disposing = 3u,
};

// 1-to-1 mirror of AsioDoubleBufferPump.tla
struct AsioPumpModel {
  uint32_t maxSwitches = 8u;
  AsioPumpState pumpState = AsioPumpState::Idle;
  uint32_t activeBuf = 0u;
  bool hostInCallback = false;
  uint32_t hostBuf = 0u;
  uint32_t switchesCompleted = 0u;
  bool allowUnsafeDispose = false;

  bool createBuffers() noexcept;
  bool startPump() noexcept;
  bool beginBufferSwitch() noexcept;
  bool endBufferSwitch() noexcept;
  bool stopPump() noexcept;
  bool disposeBuffers() noexcept;
  bool finishDispose() noexcept;

  bool noUseDuringDispose() const noexcept;
  bool noBufferSwitchRace() const noexcept;
};

// 1-to-1 mirror of MidiInFifo.tla
struct MidiInFifoModel {
  uint32_t maxQueue = 4u;
  uint32_t maxEvents = 32u;
  bool started = false;
  uint32_t queueLen = 0u;
  bool inSysEx = false;
  uint32_t droppedCount = 0u;
  uint32_t totalIngested = 0u;
  bool allowUnsafeOverflow = false;

  bool startMidi() noexcept;
  bool stopMidi() noexcept;
  bool resetMidi() noexcept;
  bool ingestShort() noexcept;
  bool ingestSysExStart() noexcept;
  bool ingestSysExEnd() noexcept;
  bool pollEvent() noexcept;

  bool queueBounded() const noexcept;
};

enum class Xa2VoiceState : uint8_t {
  Active = 0u,
  Destroyed = 1u,
};

// 1-to-1 mirror of XAudio2VoiceGraph.tla
struct XAudio2GraphModel {
  uint32_t maxQueue = 4u;
  uint32_t maxProcessed = 32u;
  Xa2VoiceState sourceState = Xa2VoiceState::Active;
  Xa2VoiceState submixState = Xa2VoiceState::Active;
  bool routesToSubmix = false;
  uint32_t queued = 0u;
  uint32_t processedCount = 0u;
  bool allowUnsafeDestroy = false;

  bool submitBuffer() noexcept;
  bool flushBuffers() noexcept;
  bool routeToSubmix() noexcept;
  bool routeToMaster() noexcept;
  bool processTick() noexcept;
  bool destroySubmix() noexcept;
  bool destroySource() noexcept;

  bool noDanglingSendTarget() const noexcept;
  bool queueDepthBounded() const noexcept;
};

}  // namespace dxca::protocol
