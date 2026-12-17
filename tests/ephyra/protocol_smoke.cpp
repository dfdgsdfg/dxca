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

  return 0;
}
