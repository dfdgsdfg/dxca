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

enum DxcaEphyraCaptureAction {
  DXCA_EP_CAPTURE_PRODUCE_CHUNK = 0u,
  DXCA_EP_CAPTURE_CONSUME_CHUNK = 1u,
};

enum DxcaEphyraHotSwitchAction {
  DXCA_EP_HS_ENTER_CALLBACK = 0u,
  DXCA_EP_HS_EXIT_CALLBACK = 1u,
  DXCA_EP_HS_REQUEST_44100 = 2u,
  DXCA_EP_HS_REQUEST_96000 = 3u,
  DXCA_EP_HS_REQUEST_48000 = 4u,
  DXCA_EP_HS_PAUSE_FOR_SWITCH = 5u,
  DXCA_EP_HS_COMPLETE_BARRIER = 6u,
};

enum DxcaEphyraWasapiAction {
  DXCA_EP_WASAPI_START = 0u,
  DXCA_EP_WASAPI_STOP = 1u,
  DXCA_EP_WASAPI_REWIND = 2u,
  DXCA_EP_WASAPI_WRITE_FRAMES = 3u,
  DXCA_EP_WASAPI_ADVANCE_PLAY = 4u,
  DXCA_EP_WASAPI_CONSUME_EVENT = 5u,
};

enum DxcaEphyraAsioAction {
  DXCA_EP_ASIO_CREATE_BUFFERS = 0u,
  DXCA_EP_ASIO_START_PUMP = 1u,
  DXCA_EP_ASIO_BEGIN_SWITCH = 2u,
  DXCA_EP_ASIO_END_SWITCH = 3u,
  DXCA_EP_ASIO_STOP_PUMP = 4u,
  DXCA_EP_ASIO_DISPOSE_BUFFERS = 5u,
  DXCA_EP_ASIO_FINISH_DISPOSE = 6u,
};

enum DxcaEphyraMidiInAction {
  DXCA_EP_MIDI_START = 0u,
  DXCA_EP_MIDI_STOP = 1u,
  DXCA_EP_MIDI_RESET = 2u,
  DXCA_EP_MIDI_INGEST_SHORT = 3u,
  DXCA_EP_MIDI_INGEST_SYSEX_START = 4u,
  DXCA_EP_MIDI_INGEST_SYSEX_END = 5u,
  DXCA_EP_MIDI_POLL_EVENT = 6u,
};

enum DxcaEphyraXAudio2Action {
  DXCA_EP_XA2_SUBMIT_BUFFER = 0u,
  DXCA_EP_XA2_FLUSH_BUFFERS = 1u,
  DXCA_EP_XA2_ROUTE_SUBMIX = 2u,
  DXCA_EP_XA2_ROUTE_MASTER = 3u,
  DXCA_EP_XA2_PROCESS_TICK = 4u,
  DXCA_EP_XA2_DESTROY_SUBMIX = 5u,
  DXCA_EP_XA2_DESTROY_SOURCE = 6u,
};

enum DxcaEphyraViolationCode {
  DXCA_EP_OK = 0u,
  DXCA_EP_VIOL_RING_BOUNDS = 1u,
  DXCA_EP_VIOL_LOST_WAKEUP = 2u,
  DXCA_EP_VIOL_USE_AFTER_FREE = 3u,
  DXCA_EP_VIOL_CURSOR_OVERLAP = 4u,
  DXCA_EP_VIOL_CAPTURE_OVERFLOW = 5u,
  DXCA_EP_VIOL_STALE_RATE_MIX = 6u,
  DXCA_EP_VIOL_WASAPI_PADDING = 7u,
  DXCA_EP_VIOL_ASIO_DISPOSE_RACE = 8u,
  DXCA_EP_VIOL_MIDI_FIFO_OVERFLOW = 9u,
  DXCA_EP_VIOL_XA2_DANGLING_SEND = 10u,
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
  uint32_t captureOverruns;
  uint32_t hotSwitchReconfigs;
  uint32_t wasapiEventsSignaled;
  uint32_t asioBufferSwitches;
  uint32_t midiEventsDropped;
  uint32_t xa2BuffersProcessed;
  uint32_t captureWriteOffset;
  uint32_t captureReadOffset;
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

int32_t dxca_ephyra_capture_run_trace(uint32_t capacity, uint32_t maxWrite,
                                      uint8_t allowOverflowCorrupt, const uint8_t* actions,
                                      const uint32_t* args, uint32_t actionCount,
                                      DxcaEphyraRunResult* outResult);

int32_t dxca_ephyra_hotswitch_run_trace(uint32_t maxSwitches, uint8_t allowStaleMix,
                                        const uint8_t* actions, uint32_t actionCount,
                                        DxcaEphyraRunResult* outResult);

int32_t dxca_ephyra_wasapi_run_trace(uint32_t bufferFrames, uint32_t maxTotal,
                                     uint8_t allowUnsafeOverflow, const uint8_t* actions,
                                     uint32_t actionCount, DxcaEphyraRunResult* outResult);

int32_t dxca_ephyra_asio_run_trace(uint32_t maxSwitches, uint8_t allowUnsafeDispose,
                                   const uint8_t* actions, uint32_t actionCount,
                                   DxcaEphyraRunResult* outResult);

int32_t dxca_ephyra_midi_in_run_trace(uint32_t maxQueue, uint32_t maxEvents,
                                      uint8_t allowUnsafeOverflow, const uint8_t* actions,
                                      uint32_t actionCount, DxcaEphyraRunResult* outResult);

int32_t dxca_ephyra_xaudio2_run_trace(uint32_t maxQueue, uint32_t maxProcessed,
                                      uint8_t allowUnsafeDestroy, const uint8_t* actions,
                                      uint32_t actionCount, DxcaEphyraRunResult* outResult);

#ifdef __cplusplus
}
#endif
