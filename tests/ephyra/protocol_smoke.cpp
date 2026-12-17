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

  return 0;
}
