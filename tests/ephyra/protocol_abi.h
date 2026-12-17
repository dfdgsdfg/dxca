#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum DxcaEphyraRingAction {
  DXCA_EP_RING_PROD_WRITE = 0u,
  DXCA_EP_RING_PROD_CHECK_DOORBELL = 1u,
  DXCA_EP_RING_CONS_CONSUME = 2u,
  DXCA_EP_RING_CONS_TRY_SLEEP = 3u,
  DXCA_EP_RING_CONS_SET_SLEEP = 4u,
  DXCA_EP_RING_CONS_RECHECK = 5u,
  DXCA_EP_RING_CONS_WAKE = 6u,
};

enum DxcaEphyraEpochAction {
  DXCA_EP_EPOCH_START_RENDER = 0u,
  DXCA_EP_EPOCH_FINISH_RENDER = 1u,
  DXCA_EP_EPOCH_RETIRE_SLAB = 2u,
  DXCA_EP_EPOCH_RECLAIM_SLAB = 3u,
};

enum DxcaEphyraCursorAction {
  DXCA_EP_CURSOR_ADVANCE_PLAY = 0u,
  DXCA_EP_CURSOR_BEGIN_SAFE_LOCK = 1u,
  DXCA_EP_CURSOR_BEGIN_OVERLAP_LOCK = 2u,
  DXCA_EP_CURSOR_END_LOCK = 3u,
};

enum DxcaEphyraViolationCode {
  DXCA_EP_OK = 0u,
  DXCA_EP_VIOL_RING_BOUNDS = 1u,
  DXCA_EP_VIOL_LOST_WAKEUP = 2u,
  DXCA_EP_VIOL_USE_AFTER_FREE = 3u,
  DXCA_EP_VIOL_CURSOR_OVERLAP = 4u,
};

typedef struct DxcaEphyraRunResult {
  uint32_t ok;
  uint32_t violationCode;
  uint32_t failStep;
  uint32_t stepsExecuted;
  uint32_t doorbellWakes;
  uint32_t packetsSent;
  uint32_t peakPendingSlabs;
  uint32_t completedEpoch;
  uint32_t cursorWraps;
  uint32_t safeLockCommits;
  uint32_t rejectedOverlapLocks;
  uint32_t playCursorBytes;
} DxcaEphyraRunResult;

int32_t dxca_ephyra_ring_run_trace(uint32_t capacity, uint8_t allowUnsafeSleep,
                                   const uint8_t* actions, uint32_t actionCount,
                                   DxcaEphyraRunResult* outResult);

int32_t dxca_ephyra_epoch_run_trace(uint32_t maxEpoch, uint8_t allowUnsafeEarlyReclaim,
                                    uint8_t blockReclaim, const uint8_t* actions,
                                    uint32_t actionCount, DxcaEphyraRunResult* outResult);

int32_t dxca_ephyra_cursor_run_trace(uint32_t bufferBytes, uint32_t leadBytes,
                                     uint8_t allowUnsafeOverlap, const uint8_t* actions,
                                     const uint32_t* args, uint32_t actionCount,
                                     DxcaEphyraRunResult* outResult);

#ifdef __cplusplus
}
#endif
