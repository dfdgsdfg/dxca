#include "protocol_abi.h"

#include "dxca/protocol/control_ring_state.hpp"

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
