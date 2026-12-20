#include "protocol_abi.h"

#include <array>
#include <cstdint>

int main(void) {
  const std::array<uint8_t, 5> ringActions = {
      DXCA_EP_RING_CONS_TRY_SLEEP,
      DXCA_EP_RING_PROD_WRITE,
      DXCA_EP_RING_PROD_CHECK_DOORBELL,
      DXCA_EP_RING_CONS_SET_SLEEP,
      DXCA_EP_RING_CONS_RECHECK,
  };
  DxcaEphyraRunResult safeRes{};
  if (dxca_ephyra_ring_run_trace(2u, 0u, ringActions.data(),
                                 static_cast<uint32_t>(ringActions.size()), &safeRes) != 0) {
    return 1;
  }
  if (safeRes.ok != 1u || safeRes.violationCode != DXCA_EP_OK) {
    return 1;
  }

  DxcaEphyraRunResult mutantRes{};
  if (dxca_ephyra_ring_run_trace(2u, 1u, ringActions.data(),
                                 static_cast<uint32_t>(ringActions.size()), &mutantRes) != 0) {
    return 1;
  }
  if (mutantRes.ok != 0u || mutantRes.violationCode != DXCA_EP_VIOL_LOST_WAKEUP) {
    return 1;
  }

  // EpochLifetimeModel
  const std::array<uint8_t, 5> epochActions = {
      DXCA_EP_EPOCH_START_RENDER,
      DXCA_EP_EPOCH_RETIRE_SLAB,
      DXCA_EP_EPOCH_RECLAIM_SLAB,
      DXCA_EP_EPOCH_FINISH_RENDER,
      DXCA_EP_EPOCH_RECLAIM_SLAB,
  };
  DxcaEphyraRunResult epochSafe{};
  DxcaEphyraRunResult epochMut{};
  if (dxca_ephyra_epoch_run_trace(8u, 0u, 0u, epochActions.data(), 5u, &epochSafe) != 0 ||
      epochSafe.ok != 1u || epochSafe.violationCode != DXCA_EP_OK) {
    return 1;
  }
  if (dxca_ephyra_epoch_run_trace(8u, 1u, 0u, epochActions.data(), 5u, &epochMut) != 0 ||
      epochMut.ok != 0u || epochMut.violationCode != DXCA_EP_VIOL_USE_AFTER_FREE) {
    return 1;
  }

  const std::array<uint8_t, 8> cursorActions = {
      DXCA_EP_CURSOR_BEGIN_SAFE_LOCK, DXCA_EP_CURSOR_ADVANCE_PLAY,
      DXCA_EP_CURSOR_END_LOCK,        DXCA_EP_CURSOR_BEGIN_OVERLAP_LOCK,
      DXCA_EP_CURSOR_ADVANCE_PLAY,    DXCA_EP_CURSOR_ADVANCE_PLAY,
      DXCA_EP_CURSOR_ADVANCE_PLAY,    DXCA_EP_CURSOR_ADVANCE_PLAY,
  };
  const std::array<uint32_t, 8> cursorArgs = {1u, 1u, 1u, 1u, 1u, 1u, 1u, 1u};
  DxcaEphyraRunResult cursorSafe{};
  if (dxca_ephyra_cursor_run_trace(4u, 1u, 0u, cursorActions.data(), cursorArgs.data(),
                                   static_cast<uint32_t>(cursorActions.size()), &cursorSafe) != 0) {
    return 1;
  }
  if (cursorSafe.ok != 1u || cursorSafe.violationCode != DXCA_EP_OK ||
      cursorSafe.safeLockCommits != 1u || cursorSafe.rejectedOverlapLocks != 1u ||
      cursorSafe.cursorWraps != 1u) {
    return 1;
  }

  DxcaEphyraRunResult cursorMutant{};
  if (dxca_ephyra_cursor_run_trace(4u, 1u, 1u, cursorActions.data(), cursorArgs.data(),
                                   static_cast<uint32_t>(cursorActions.size()),
                                   &cursorMutant) != 0) {
    return 1;
  }
  if (cursorMutant.ok != 0u || cursorMutant.violationCode != DXCA_EP_VIOL_CURSOR_OVERLAP) {
    return 1;
  }

  // CaptureRingModel
  const std::array<uint8_t, 3> capActions = {
      DXCA_EP_CAPTURE_PRODUCE_CHUNK,
      DXCA_EP_CAPTURE_PRODUCE_CHUNK,
      DXCA_EP_CAPTURE_CONSUME_CHUNK,
  };
  const std::array<uint32_t, 3> capArgs = {4u, 2u, 2u};
  DxcaEphyraRunResult capSafe{};
  DxcaEphyraRunResult capMut{};
  if (dxca_ephyra_capture_run_trace(4u, 8u, 0u, capActions.data(), capArgs.data(), 3u, &capSafe) !=
          0 ||
      capSafe.ok != 1u || capSafe.captureOverruns != 1u) {
    return 1;
  }
  if (dxca_ephyra_capture_run_trace(4u, 8u, 1u, capActions.data(), capArgs.data(), 3u, &capMut) !=
          0 ||
      capMut.ok != 0u || capMut.violationCode != DXCA_EP_VIOL_CAPTURE_OVERFLOW) {
    return 1;
  }

  // HotSwitchModel
  const std::array<uint8_t, 3> hsActions = {
      DXCA_EP_HS_ENTER_CALLBACK,
      DXCA_EP_HS_REQUEST_44100,
      DXCA_EP_HS_EXIT_CALLBACK,
  };
  DxcaEphyraRunResult hsSafe{};
  DxcaEphyraRunResult hsMut{};
  if (dxca_ephyra_hotswitch_run_trace(2u, 0u, hsActions.data(), 3u, &hsSafe) != 0 ||
      hsSafe.ok != 1u) {
    return 1;
  }
  if (dxca_ephyra_hotswitch_run_trace(2u, 1u, hsActions.data(), 3u, &hsMut) != 0 ||
      hsMut.ok != 0u || hsMut.violationCode != DXCA_EP_VIOL_STALE_RATE_MIX) {
    return 1;
  }

  // WasapiEventRingModel
  const std::array<uint8_t, 3> wasapiActions = {
      DXCA_EP_WASAPI_WRITE_FRAMES,
      DXCA_EP_WASAPI_WRITE_FRAMES,
      DXCA_EP_WASAPI_WRITE_FRAMES,
  };
  DxcaEphyraRunResult wasapiSafe{};
  DxcaEphyraRunResult wasapiMut{};
  if (dxca_ephyra_wasapi_run_trace(2u, 4u, 0u, wasapiActions.data(), 3u, &wasapiSafe) != 0 ||
      wasapiSafe.ok != 1u) {
    return 1;
  }
  if (dxca_ephyra_wasapi_run_trace(2u, 4u, 1u, wasapiActions.data(), 3u, &wasapiMut) != 0 ||
      wasapiMut.ok != 0u || wasapiMut.violationCode != DXCA_EP_VIOL_WASAPI_PADDING) {
    return 1;
  }

  // AsioPumpModel
  const std::array<uint8_t, 4> asioActions = {
      DXCA_EP_ASIO_CREATE_BUFFERS,
      DXCA_EP_ASIO_START_PUMP,
      DXCA_EP_ASIO_BEGIN_SWITCH,
      DXCA_EP_ASIO_DISPOSE_BUFFERS,
  };
  DxcaEphyraRunResult asioSafe{};
  DxcaEphyraRunResult asioMut{};
  if (dxca_ephyra_asio_run_trace(2u, 0u, asioActions.data(), 4u, &asioSafe) != 0 ||
      asioSafe.ok != 1u) {
    return 1;
  }
  if (dxca_ephyra_asio_run_trace(2u, 1u, asioActions.data(), 4u, &asioMut) != 0 ||
      asioMut.ok != 0u || asioMut.violationCode != DXCA_EP_VIOL_ASIO_DISPOSE_RACE) {
    return 1;
  }

  // MidiInFifoModel
  const std::array<uint8_t, 4> midiActions = {
      DXCA_EP_MIDI_START,
      DXCA_EP_MIDI_INGEST_SHORT,
      DXCA_EP_MIDI_INGEST_SHORT,
      DXCA_EP_MIDI_INGEST_SHORT,
  };
  DxcaEphyraRunResult midiSafe{};
  DxcaEphyraRunResult midiMut{};
  if (dxca_ephyra_midi_in_run_trace(2u, 4u, 0u, midiActions.data(), 4u, &midiSafe) != 0 ||
      midiSafe.ok != 1u || midiSafe.midiEventsDropped != 1u) {
    return 1;
  }
  if (dxca_ephyra_midi_in_run_trace(2u, 4u, 1u, midiActions.data(), 4u, &midiMut) != 0 ||
      midiMut.ok != 0u || midiMut.violationCode != DXCA_EP_VIOL_MIDI_FIFO_OVERFLOW) {
    return 1;
  }

  // XAudio2GraphModel
  const std::array<uint8_t, 2> xa2Actions = {
      DXCA_EP_XA2_ROUTE_SUBMIX,
      DXCA_EP_XA2_DESTROY_SUBMIX,
  };
  DxcaEphyraRunResult xa2Safe{};
  DxcaEphyraRunResult xa2Mut{};
  if (dxca_ephyra_xaudio2_run_trace(2u, 2u, 0u, xa2Actions.data(), 2u, &xa2Safe) != 0 ||
      xa2Safe.ok != 1u) {
    return 1;
  }
  if (dxca_ephyra_xaudio2_run_trace(2u, 2u, 1u, xa2Actions.data(), 2u, &xa2Mut) != 0 ||
      xa2Mut.ok != 0u || xa2Mut.violationCode != DXCA_EP_VIOL_XA2_DANGLING_SEND) {
    return 1;
  }

  return 0;
}
