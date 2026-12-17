#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct DxcaMetricsCounters {
  uint64_t bridge_unix_calls;
  uint64_t ring_packets_sent;
  uint64_t doorbell_wakes;
  uint64_t cursor_atomic_polls;
  uint64_t rt_underruns;
  uint64_t epoch_reclaimed_slabs;
  uint64_t capture_overruns;
  uint64_t render_block_ns_max;
  uint64_t control_ring_stalls;
  uint64_t control_ring_coalesced;
} DxcaMetricsCounters;

typedef struct DxcaCounterDesc {
  const char* name;
  uint32_t offsetBytes;
} DxcaCounterDesc;

const DxcaCounterDesc* dxcaGetCounterTable(uint32_t* outCount);

#ifdef __cplusplus
}
#endif
