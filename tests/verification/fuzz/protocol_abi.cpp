#include "protocol_abi.h"

#include "protocol/control_ring_state.hpp"
#include "protocol/frontend_protocol_state.hpp"

#include <algorithm>
#include <cstring>

int32_t dxca_ephyra_ring_run_trace(uint32_t capacity, uint8_t allowUnsafeSleep,
                                   const uint8_t* actions, uint32_t actionCount,
                                   DxcaEphyraRunResult* outResult) {
  if (outResult == nullptr || (actionCount > 0u && actions == nullptr)) {
    return -1;
  }
  std::memset(outResult, 0, sizeof(*outResult));
  outResult->ok = 1u;

  dxca::protocol::ControlRingModel model;
  model.capacity = (capacity == 0u) ? 2u : capacity;
  model.allowUnsafeSleep = (allowUnsafeSleep != 0u);

  for (uint32_t i = 0u; i < actionCount; ++i) {
    bool applied = false;
    switch (actions[i]) {
      case DXCA_EP_RING_PROD_WRITE:
        applied = model.prodWrite();
        break;
      case DXCA_EP_RING_PROD_CHECK_DOORBELL:
        applied = model.prodCheckDoorbell();
        break;
      case DXCA_EP_RING_CONS_CONSUME:
        applied = model.consConsume();
        break;
      case DXCA_EP_RING_CONS_TRY_SLEEP:
        applied = model.consTrySleep();
        break;
      case DXCA_EP_RING_CONS_SET_SLEEP:
        applied = model.consSetSleep();
        break;
      case DXCA_EP_RING_CONS_RECHECK:
        applied = model.consRecheck();
        break;
      case DXCA_EP_RING_CONS_WAKE:
        applied = model.consWake();
        break;
      default:
        break;
    }
    if (applied) {
      ++outResult->stepsExecuted;
    }
    if (!model.headTailBounded()) {
      outResult->ok = 0u;
      outResult->violationCode = DXCA_EP_VIOL_RING_BOUNDS;
      outResult->failStep = i;
      break;
    }
    if (!model.noLostWakeup()) {
      outResult->ok = 0u;
      outResult->violationCode = DXCA_EP_VIOL_LOST_WAKEUP;
      outResult->failStep = i;
      break;
    }
  }

  outResult->doorbellWakes = model.doorbellWakes;
  outResult->packetsSent = model.packetsSent;
  return 0;
}

int32_t dxca_ephyra_epoch_run_trace(uint32_t maxEpoch, uint8_t allowUnsafeEarlyReclaim,
                                    uint8_t blockReclaim, const uint8_t* actions,
                                    uint32_t actionCount, DxcaEphyraRunResult* outResult) {
  if (outResult == nullptr || (actionCount > 0u && actions == nullptr)) {
    return -1;
  }
  std::memset(outResult, 0, sizeof(*outResult));
  outResult->ok = 1u;

  dxca::protocol::EpochLifetimeModel model;
  model.maxEpoch = (maxEpoch == 0u) ? 4u : maxEpoch;
  model.allowUnsafeEarlyReclaim = (allowUnsafeEarlyReclaim != 0u);
  model.blockReclaim = (blockReclaim != 0u);

  for (uint32_t i = 0u; i < actionCount; ++i) {
    bool applied = false;
    switch (actions[i]) {
      case DXCA_EP_EPOCH_START_RENDER:
        applied = model.startRender();
        break;
      case DXCA_EP_EPOCH_FINISH_RENDER:
        applied = model.finishRender();
        break;
      case DXCA_EP_EPOCH_RETIRE_SLAB:
        applied = model.retireSlab();
        break;
      case DXCA_EP_EPOCH_RECLAIM_SLAB:
        applied = model.reclaimSlab();
        break;
      default:
        break;
    }
    if (applied) {
      ++outResult->stepsExecuted;
    }
    if (model.slabState == dxca::protocol::SlabState::Retired) {
      outResult->peakPendingSlabs = std::max(outResult->peakPendingSlabs, 1u);
    }
    if (!model.noUseAfterFree()) {
      outResult->ok = 0u;
      outResult->violationCode = DXCA_EP_VIOL_USE_AFTER_FREE;
      outResult->failStep = i;
      break;
    }
  }

  outResult->completedEpoch = model.completedEpoch;
  return 0;
}

int32_t dxca_ephyra_cursor_run_trace(uint32_t bufferBytes, uint32_t leadBytes,
                                     uint8_t allowUnsafeOverlap, const uint8_t* actions,
                                     const uint32_t* args, uint32_t actionCount,
                                     DxcaEphyraRunResult* outResult) {
  if (outResult == nullptr || (actionCount > 0u && actions == nullptr)) {
    return -1;
  }
  std::memset(outResult, 0, sizeof(*outResult));
  outResult->ok = 1u;

  dxca::protocol::CircularCursorModel model;
  model.bufferBytes = (bufferBytes == 0u) ? 4u : bufferBytes;
  model.leadBytes = (leadBytes == 0u) ? 1u : leadBytes;
  model.allowUnsafeOverlap = (allowUnsafeOverlap != 0u);

  for (uint32_t i = 0u; i < actionCount; ++i) {
    bool applied = false;
    const uint32_t arg = (args != nullptr && args[i] > 0u) ? args[i] : 1u;
    switch (actions[i]) {
      case DXCA_EP_CURSOR_ADVANCE_PLAY:
        applied = model.advancePlay();
        break;
      case DXCA_EP_CURSOR_BEGIN_SAFE_LOCK:
        applied = model.beginLockWrite(arg, false);
        break;
      case DXCA_EP_CURSOR_BEGIN_OVERLAP_LOCK:
        applied = model.beginLockWrite(arg, true);
        break;
      case DXCA_EP_CURSOR_END_LOCK:
        applied = model.endLockWrite();
        break;
      default:
        break;
    }
    if (applied) {
      ++outResult->stepsExecuted;
    }
    if (!model.noReadWhileWriteOverlap()) {
      outResult->ok = 0u;
      outResult->violationCode = DXCA_EP_VIOL_CURSOR_OVERLAP;
      outResult->failStep = i;
      break;
    }
  }
  outResult->cursorWraps = model.cursorWraps;
  outResult->safeLockCommits = model.safeLockCommits;
  outResult->rejectedOverlapLocks = model.rejectedOverlapLocks;
  outResult->playCursorBytes = model.playPos;
  return 0;
}

int32_t dxca_ephyra_capture_run_trace(uint32_t capacity, uint32_t maxWrite,
                                      uint8_t allowOverflowCorrupt, const uint8_t* actions,
                                      const uint32_t* args, uint32_t actionCount,
                                      DxcaEphyraRunResult* outResult) {
  if (outResult == nullptr || (actionCount > 0u && actions == nullptr)) {
    return -1;
  }
  std::memset(outResult, 0, sizeof(*outResult));
  outResult->ok = 1u;

  dxca::protocol::CaptureRingModel model;
  model.capacity = (capacity == 0u) ? 4u : capacity;
  model.maxWrite = (maxWrite == 0u) ? 16u : maxWrite;
  model.allowOverflowCorrupt = (allowOverflowCorrupt != 0u);

  for (uint32_t i = 0u; i < actionCount; ++i) {
    bool applied = false;
    const uint32_t arg = (args != nullptr && args[i] > 0u) ? args[i] : 1u;
    switch (actions[i]) {
      case DXCA_EP_CAPTURE_PRODUCE_CHUNK:
        applied = model.produceChunk(arg);
        break;
      case DXCA_EP_CAPTURE_CONSUME_CHUNK:
        applied = model.consumeChunk(arg);
        break;
      default:
        break;
    }
    if (applied) {
      ++outResult->stepsExecuted;
    }
    if (!model.readerNotAheadOfWriter() || !model.noCaptureRingOverflow()) {
      outResult->ok = 0u;
      outResult->violationCode = DXCA_EP_VIOL_CAPTURE_OVERFLOW;
      outResult->failStep = i;
      break;
    }
  }
  outResult->captureOverruns = model.overrunCount;
  outResult->captureWriteOffset = model.writeOffset;
  outResult->captureReadOffset = model.readOffset;
  return 0;
}

int32_t dxca_ephyra_hotswitch_run_trace(uint32_t maxSwitches, uint8_t allowStaleMix,
                                        const uint8_t* actions, uint32_t actionCount,
                                        DxcaEphyraRunResult* outResult) {
  if (outResult == nullptr || (actionCount > 0u && actions == nullptr)) {
    return -1;
  }
  std::memset(outResult, 0, sizeof(*outResult));
  outResult->ok = 1u;

  dxca::protocol::HotSwitchModel model;
  model.maxSwitches = (maxSwitches == 0u) ? 4u : maxSwitches;
  model.allowStaleMix = (allowStaleMix != 0u);

  for (uint32_t i = 0u; i < actionCount; ++i) {
    bool applied = false;
    switch (actions[i]) {
      case DXCA_EP_HS_ENTER_CALLBACK:
        applied = model.enterCallback();
        break;
      case DXCA_EP_HS_EXIT_CALLBACK:
        applied = model.exitCallback();
        break;
      case DXCA_EP_HS_REQUEST_44100:
        applied = model.requestSwitch(44100u);
        break;
      case DXCA_EP_HS_REQUEST_96000:
        applied = model.requestSwitch(96000u);
        break;
      case DXCA_EP_HS_REQUEST_48000:
        applied = model.requestSwitch(48000u);
        break;
      case DXCA_EP_HS_PAUSE_FOR_SWITCH:
        applied = model.pauseForSwitch();
        break;
      case DXCA_EP_HS_COMPLETE_BARRIER:
        applied = model.completeSwitchBarrier();
        break;
      default:
        break;
    }
    if (applied) {
      ++outResult->stepsExecuted;
    }
    if (!model.noStaleRateMix()) {
      outResult->ok = 0u;
      outResult->violationCode = DXCA_EP_VIOL_STALE_RATE_MIX;
      outResult->failStep = i;
      break;
    }
  }
  outResult->hotSwitchReconfigs = model.reconfigCount;
  return 0;
}

int32_t dxca_ephyra_wasapi_run_trace(uint32_t bufferFrames, uint32_t maxTotal,
                                     uint8_t allowUnsafeOverflow, const uint8_t* actions,
                                     uint32_t actionCount, DxcaEphyraRunResult* outResult) {
  if (outResult == nullptr || (actionCount > 0u && actions == nullptr)) {
    return -1;
  }
  std::memset(outResult, 0, sizeof(*outResult));
  outResult->ok = 1u;

  dxca::protocol::WasapiEventRingModel model;
  model.bufferFrames = (bufferFrames == 0u) ? 2u : bufferFrames;
  model.maxTotal = (maxTotal == 0u) ? 16u : maxTotal;
  model.allowUnsafeOverflow = (allowUnsafeOverflow != 0u);

  for (uint32_t i = 0u; i < actionCount; ++i) {
    bool applied = false;
    switch (actions[i]) {
      case DXCA_EP_WASAPI_START:
        applied = model.startStream();
        break;
      case DXCA_EP_WASAPI_STOP:
        applied = model.stopStream();
        break;
      case DXCA_EP_WASAPI_REWIND:
        applied = model.rewindStream();
        break;
      case DXCA_EP_WASAPI_WRITE_FRAMES:
        applied = model.writeFrames();
        break;
      case DXCA_EP_WASAPI_ADVANCE_PLAY:
        applied = model.advancePlay();
        break;
      case DXCA_EP_WASAPI_CONSUME_EVENT:
        applied = model.consumeEvent();
        break;
      default:
        break;
    }
    if (applied) {
      ++outResult->stepsExecuted;
    }
    if (!model.paddingBounded()) {
      outResult->ok = 0u;
      outResult->violationCode = DXCA_EP_VIOL_WASAPI_PADDING;
      outResult->failStep = i;
      break;
    }
  }
  outResult->wasapiEventsSignaled = model.eventsSignaled;
  return 0;
}

int32_t dxca_ephyra_asio_run_trace(uint32_t maxSwitches, uint8_t allowUnsafeDispose,
                                   const uint8_t* actions, uint32_t actionCount,
                                   DxcaEphyraRunResult* outResult) {
  if (outResult == nullptr || (actionCount > 0u && actions == nullptr)) {
    return -1;
  }
  std::memset(outResult, 0, sizeof(*outResult));
  outResult->ok = 1u;

  dxca::protocol::AsioPumpModel model;
  model.maxSwitches = (maxSwitches == 0u) ? 8u : maxSwitches;
  model.allowUnsafeDispose = (allowUnsafeDispose != 0u);

  for (uint32_t i = 0u; i < actionCount; ++i) {
    bool applied = false;
    switch (actions[i]) {
      case DXCA_EP_ASIO_CREATE_BUFFERS:
        applied = model.createBuffers();
        break;
      case DXCA_EP_ASIO_START_PUMP:
        applied = model.startPump();
        break;
      case DXCA_EP_ASIO_BEGIN_SWITCH:
        applied = model.beginBufferSwitch();
        break;
      case DXCA_EP_ASIO_END_SWITCH:
        applied = model.endBufferSwitch();
        break;
      case DXCA_EP_ASIO_STOP_PUMP:
        applied = model.stopPump();
        break;
      case DXCA_EP_ASIO_DISPOSE_BUFFERS:
        applied = model.disposeBuffers();
        break;
      case DXCA_EP_ASIO_FINISH_DISPOSE:
        applied = model.finishDispose();
        break;
      default:
        break;
    }
    if (applied) {
      ++outResult->stepsExecuted;
    }
    if (!model.noUseDuringDispose() || !model.noBufferSwitchRace()) {
      outResult->ok = 0u;
      outResult->violationCode = DXCA_EP_VIOL_ASIO_DISPOSE_RACE;
      outResult->failStep = i;
      break;
    }
  }
  outResult->asioBufferSwitches = model.switchesCompleted;
  return 0;
}

int32_t dxca_ephyra_midi_in_run_trace(uint32_t maxQueue, uint32_t maxEvents,
                                      uint8_t allowUnsafeOverflow, const uint8_t* actions,
                                      uint32_t actionCount, DxcaEphyraRunResult* outResult) {
  if (outResult == nullptr || (actionCount > 0u && actions == nullptr)) {
    return -1;
  }
  std::memset(outResult, 0, sizeof(*outResult));
  outResult->ok = 1u;

  dxca::protocol::MidiInFifoModel model;
  model.maxQueue = (maxQueue == 0u) ? 4u : maxQueue;
  model.maxEvents = (maxEvents == 0u) ? 32u : maxEvents;
  model.allowUnsafeOverflow = (allowUnsafeOverflow != 0u);

  for (uint32_t i = 0u; i < actionCount; ++i) {
    bool applied = false;
    switch (actions[i]) {
      case DXCA_EP_MIDI_START:
        applied = model.startMidi();
        break;
      case DXCA_EP_MIDI_STOP:
        applied = model.stopMidi();
        break;
      case DXCA_EP_MIDI_RESET:
        applied = model.resetMidi();
        break;
      case DXCA_EP_MIDI_INGEST_SHORT:
        applied = model.ingestShort();
        break;
      case DXCA_EP_MIDI_INGEST_SYSEX_START:
        applied = model.ingestSysExStart();
        break;
      case DXCA_EP_MIDI_INGEST_SYSEX_END:
        applied = model.ingestSysExEnd();
        break;
      case DXCA_EP_MIDI_POLL_EVENT:
        applied = model.pollEvent();
        break;
      default:
        break;
    }
    if (applied) {
      ++outResult->stepsExecuted;
    }
    if (!model.queueBounded()) {
      outResult->ok = 0u;
      outResult->violationCode = DXCA_EP_VIOL_MIDI_FIFO_OVERFLOW;
      outResult->failStep = i;
      break;
    }
  }
  outResult->midiEventsDropped = model.droppedCount;
  return 0;
}

int32_t dxca_ephyra_xaudio2_run_trace(uint32_t maxQueue, uint32_t maxProcessed,
                                      uint8_t allowUnsafeDestroy, const uint8_t* actions,
                                      uint32_t actionCount, DxcaEphyraRunResult* outResult) {
  if (outResult == nullptr || (actionCount > 0u && actions == nullptr)) {
    return -1;
  }
  std::memset(outResult, 0, sizeof(*outResult));
  outResult->ok = 1u;

  dxca::protocol::XAudio2GraphModel model;
  model.maxQueue = (maxQueue == 0u) ? 4u : maxQueue;
  model.maxProcessed = (maxProcessed == 0u) ? 32u : maxProcessed;
  model.allowUnsafeDestroy = (allowUnsafeDestroy != 0u);

  for (uint32_t i = 0u; i < actionCount; ++i) {
    bool applied = false;
    switch (actions[i]) {
      case DXCA_EP_XA2_SUBMIT_BUFFER:
        applied = model.submitBuffer();
        break;
      case DXCA_EP_XA2_FLUSH_BUFFERS:
        applied = model.flushBuffers();
        break;
      case DXCA_EP_XA2_ROUTE_SUBMIX:
        applied = model.routeToSubmix();
        break;
      case DXCA_EP_XA2_ROUTE_MASTER:
        applied = model.routeToMaster();
        break;
      case DXCA_EP_XA2_PROCESS_TICK:
        applied = model.processTick();
        break;
      case DXCA_EP_XA2_DESTROY_SUBMIX:
        applied = model.destroySubmix();
        break;
      case DXCA_EP_XA2_DESTROY_SOURCE:
        applied = model.destroySource();
        break;
      default:
        break;
    }
    if (applied) {
      ++outResult->stepsExecuted;
    }
    if (!model.noDanglingSendTarget() || !model.queueDepthBounded()) {
      outResult->ok = 0u;
      outResult->violationCode = DXCA_EP_VIOL_XA2_DANGLING_SEND;
      outResult->failStep = i;
      break;
    }
  }
  outResult->xa2BuffersProcessed = model.processedCount;
  return 0;
}
