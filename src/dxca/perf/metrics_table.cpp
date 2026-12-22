#include "dxca/metrics.h"

#include <cstddef>

namespace {

#define DXCA_COUNTER_ENTRY(FIELD)                                       \
  DxcaCounterDesc {                                                     \
    #FIELD, static_cast<uint32_t>(offsetof(DxcaMetricsCounters, FIELD)) \
  }

const DxcaCounterDesc kDxcaCounterTable[] = {
    DXCA_COUNTER_ENTRY(bridge_unix_calls),   DXCA_COUNTER_ENTRY(ring_packets_sent),
    DXCA_COUNTER_ENTRY(doorbell_wakes),      DXCA_COUNTER_ENTRY(cursor_atomic_polls),
    DXCA_COUNTER_ENTRY(rt_underruns),        DXCA_COUNTER_ENTRY(epoch_reclaimed_slabs),
    DXCA_COUNTER_ENTRY(capture_overruns),    DXCA_COUNTER_ENTRY(render_block_ns_max),
    DXCA_COUNTER_ENTRY(control_ring_stalls), DXCA_COUNTER_ENTRY(control_ring_coalesced),
};

#undef DXCA_COUNTER_ENTRY

}  // namespace

const DxcaCounterDesc* dxcaGetCounterTable(uint32_t* outCount) {
  if (outCount != nullptr) {
    *outCount = static_cast<uint32_t>(sizeof(kDxcaCounterTable) / sizeof(kDxcaCounterTable[0]));
  }
  return kDxcaCounterTable;
}
