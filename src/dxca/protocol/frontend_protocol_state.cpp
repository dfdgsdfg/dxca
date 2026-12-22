// SPDX-License-Identifier: LGPL-2.1-or-later
#include "protocol/frontend_protocol_state.hpp"

#include <cstring>

namespace dxca::protocol {

namespace {
struct CaptureOverrunPolicyRow {
  bool advancesWrite = false;
  bool advancesRead = false;
  bool incrementsOverrun = true;
};

constexpr bool strEqCap(const char* a, const char* b) noexcept {
  while (*a && *b) {
    if (*a != *b) return false;
    ++a;
    ++b;
  }
  return *a == *b;
}

constexpr CaptureOverrunPolicyRow lookupCaptureOverrunPolicy() noexcept {
  CaptureOverrunPolicyRow r{};
#define DXCA_CAPTURE_RING_POLICY(Evt, AdvW, AdvR, IncOv) \
  if (strEqCap(Evt, "ProduceOverrun")) {                 \
    r.advancesWrite = (AdvW);                            \
    r.advancesRead = (AdvR);                             \
    r.incrementsOverrun = (IncOv);                       \
  }
#define DXCA_CAPTURE_RING_OVERFLOW_GUARD(ClampRead)
#include "generated/capture_ring_table.generated.inc"
#undef DXCA_CAPTURE_RING_OVERFLOW_GUARD
#undef DXCA_CAPTURE_RING_POLICY
  return r;
}
}  // namespace

bool CaptureRingModel::produceChunk(uint32_t n) noexcept {
  if (!active || n == 0u || n > capacity || writeOffset + n > maxWrite) {
    return false;
  }
  const uint32_t nextW = writeOffset + n;
  const uint32_t usedNext = nextW - readOffset;
  if (usedNext > capacity && !allowOverflowCorrupt) {
    constexpr CaptureOverrunPolicyRow kOverrun = lookupCaptureOverrunPolicy();
    if (kOverrun.advancesWrite) {
      writeOffset = nextW;
      producedBytes += n;
    }
    if (kOverrun.advancesRead) {
      readOffset = nextW - capacity;
    }
    if (kOverrun.incrementsOverrun) {
      ++overrunCount;
    }
  } else {
    writeOffset = nextW;
    producedBytes += n;
  }
  return true;
}

bool CaptureRingModel::consumeChunk(uint32_t n) noexcept {
  if (!active || n == 0u || n > capacity || readOffset + n > writeOffset) {
    return false;
  }
  readOffset += n;
  return true;
}

bool CaptureRingModel::readerNotAheadOfWriter() const noexcept {
  return readOffset <= writeOffset;
}

bool CaptureRingModel::noCaptureRingOverflow() const noexcept {
  return writeOffset >= readOffset && (writeOffset - readOffset) <= capacity;
}

bool HotSwitchModel::enterCallback() noexcept {
  if (!unitRunning || inCallback) {
    return false;
  }
  inCallback = true;
  lastMixedRate = configuredRate;
  return true;
}

bool HotSwitchModel::exitCallback() noexcept {
  if (!inCallback) {
    return false;
  }
  inCallback = false;
  return true;
}

bool HotSwitchModel::requestSwitch(uint32_t rate) noexcept {
  if (rate == 0u || rate == configuredRate || reconfigCount >= maxSwitches) {
    return false;
  }
  pendingRate = rate;
  if (allowStaleMix) {
    configuredRate = rate;
    ++reconfigCount;
  }
  return true;
}

bool HotSwitchModel::pauseForSwitch() noexcept {
  if (pendingRate == configuredRate || !unitRunning || inCallback) {
    return false;
  }
  unitRunning = false;
  return true;
}

bool HotSwitchModel::completeSwitchBarrier() noexcept {
  if (pendingRate == configuredRate || inCallback) {
    return false;
  }
  unitRunning = true;
  configuredRate = pendingRate;
  lastMixedRate = pendingRate;
  ++reconfigCount;
  return true;
}

bool HotSwitchModel::noStaleRateMix() const noexcept {
  return !inCallback || lastMixedRate == configuredRate;
}

bool WasapiEventRingModel::startStream() noexcept {
  if (running) {
    return false;
  }
  running = true;
  return true;
}

bool WasapiEventRingModel::stopStream() noexcept {
  if (!running) {
    return false;
  }
  running = false;
  return true;
}

bool WasapiEventRingModel::rewindStream() noexcept {
  if (running) {
    return false;
  }
  written = 0u;
  played = 0u;
  eventSignaled = false;
  return true;
}

bool WasapiEventRingModel::writeFrames() noexcept {
  if (written >= maxTotal) {
    return false;
  }
  if (!allowUnsafeOverflow && (written < played || (written - played) >= bufferFrames)) {
    return false;
  }
  ++written;
  return true;
}

bool WasapiEventRingModel::advancePlay() noexcept {
  if (!running || played >= maxTotal) {
    return false;
  }
  const uint32_t nextPlayed = played + 1u;
  played = nextPlayed;
  if (nextPlayed > written) {
    written = nextPlayed;
  }
  eventSignaled = true;
  ++eventsSignaled;
  return true;
}

bool WasapiEventRingModel::consumeEvent() noexcept {
  if (!eventSignaled) {
    return false;
  }
  eventSignaled = false;
  return true;
}

bool WasapiEventRingModel::paddingBounded() const noexcept {
  return written >= played && (written - played) <= bufferFrames;
}

bool AsioPumpModel::createBuffers() noexcept {
  if (pumpState != AsioPumpState::Idle) {
    return false;
  }
  pumpState = AsioPumpState::Prepared;
  activeBuf = 0u;
  hostBuf = 0u;
  return true;
}

bool AsioPumpModel::startPump() noexcept {
  if (pumpState != AsioPumpState::Prepared || hostInCallback) {
    return false;
  }
  pumpState = AsioPumpState::Running;
  return true;
}

bool AsioPumpModel::beginBufferSwitch() noexcept {
  if (pumpState != AsioPumpState::Running || hostInCallback || switchesCompleted >= maxSwitches) {
    return false;
  }
  const uint32_t nextBuf = 1u - activeBuf;
  activeBuf = nextBuf;
  hostBuf = nextBuf;
  hostInCallback = true;
  return true;
}

bool AsioPumpModel::endBufferSwitch() noexcept {
  if (!hostInCallback) {
    return false;
  }
  hostInCallback = false;
  if (switchesCompleted < maxSwitches) {
    ++switchesCompleted;
  }
  return true;
}

bool AsioPumpModel::stopPump() noexcept {
  if (pumpState != AsioPumpState::Running || hostInCallback) {
    return false;
  }
  pumpState = AsioPumpState::Prepared;
  return true;
}

bool AsioPumpModel::disposeBuffers() noexcept {
  if (pumpState != AsioPumpState::Prepared && pumpState != AsioPumpState::Running) {
    return false;
  }
  if (!allowUnsafeDispose && (pumpState != AsioPumpState::Prepared || hostInCallback)) {
    return false;
  }
  pumpState = AsioPumpState::Disposing;
  return true;
}

bool AsioPumpModel::finishDispose() noexcept {
  if (pumpState != AsioPumpState::Disposing || hostInCallback) {
    return false;
  }
  pumpState = AsioPumpState::Idle;
  return true;
}

bool AsioPumpModel::noUseDuringDispose() const noexcept {
  return !(pumpState == AsioPumpState::Disposing && hostInCallback);
}

bool AsioPumpModel::noBufferSwitchRace() const noexcept {
  return !hostInCallback || hostBuf == activeBuf;
}

bool MidiInFifoModel::startMidi() noexcept {
  if (started) {
    return false;
  }
  started = true;
  return true;
}

bool MidiInFifoModel::stopMidi() noexcept {
  if (!started) {
    return false;
  }
  started = false;
  return true;
}

bool MidiInFifoModel::resetMidi() noexcept {
  queueLen = 0u;
  inSysEx = false;
  return true;
}

bool MidiInFifoModel::ingestShort() noexcept {
  if (!started || totalIngested >= maxEvents) {
    return false;
  }
  ++totalIngested;
  if (queueLen == maxQueue && !allowUnsafeOverflow) {
    ++droppedCount;
  } else {
    ++queueLen;
  }
  return true;
}

bool MidiInFifoModel::ingestSysExStart() noexcept {
  if (!started || inSysEx) {
    return false;
  }
  inSysEx = true;
  return true;
}

bool MidiInFifoModel::ingestSysExEnd() noexcept {
  if (!started || !inSysEx || totalIngested >= maxEvents) {
    return false;
  }
  inSysEx = false;
  ++totalIngested;
  if (queueLen == maxQueue && !allowUnsafeOverflow) {
    ++droppedCount;
  } else {
    ++queueLen;
  }
  return true;
}

bool MidiInFifoModel::pollEvent() noexcept {
  if (queueLen == 0u) {
    return false;
  }
  --queueLen;
  return true;
}

bool MidiInFifoModel::queueBounded() const noexcept {
  return queueLen <= maxQueue;
}

bool XAudio2GraphModel::submitBuffer() noexcept {
  if (sourceState != Xa2VoiceState::Active || queued >= maxQueue) {
    return false;
  }
  ++queued;
  return true;
}

bool XAudio2GraphModel::flushBuffers() noexcept {
  if (sourceState != Xa2VoiceState::Active || queued == 0u) {
    return false;
  }
  queued = 0u;
  return true;
}

bool XAudio2GraphModel::routeToSubmix() noexcept {
  if (sourceState != Xa2VoiceState::Active || submixState != Xa2VoiceState::Active ||
      routesToSubmix) {
    return false;
  }
  routesToSubmix = true;
  return true;
}

bool XAudio2GraphModel::routeToMaster() noexcept {
  if (sourceState != Xa2VoiceState::Active || !routesToSubmix) {
    return false;
  }
  routesToSubmix = false;
  return true;
}

bool XAudio2GraphModel::processTick() noexcept {
  if (sourceState != Xa2VoiceState::Active || queued == 0u || processedCount >= maxProcessed) {
    return false;
  }
  --queued;
  ++processedCount;
  return true;
}

bool XAudio2GraphModel::destroySubmix() noexcept {
  if (submixState != Xa2VoiceState::Active) {
    return false;
  }
  if (!allowUnsafeDestroy && sourceState != Xa2VoiceState::Destroyed && routesToSubmix) {
    return false;
  }
  submixState = Xa2VoiceState::Destroyed;
  return true;
}

bool XAudio2GraphModel::destroySource() noexcept {
  if (sourceState != Xa2VoiceState::Active) {
    return false;
  }
  sourceState = Xa2VoiceState::Destroyed;
  queued = 0u;
  routesToSubmix = false;
  return true;
}

bool XAudio2GraphModel::noDanglingSendTarget() const noexcept {
  return !(sourceState == Xa2VoiceState::Active && routesToSubmix &&
           submixState == Xa2VoiceState::Destroyed);
}

bool XAudio2GraphModel::queueDepthBounded() const noexcept {
  return queued <= maxQueue;
}

}  // namespace dxca::protocol
