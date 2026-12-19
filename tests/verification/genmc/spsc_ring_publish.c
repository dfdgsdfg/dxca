// SPDX-License-Identifier: LGPL-2.1-or-later
// GenMC C11/RC11 harness for SPSC ring slot publication and payload visibility
// (src/dxca/tracing/rt_trace_ring.cpp, src/dxca/dsp/mixer_rt.cpp cmdRing_/tapSamples_,
//  src/dxca/coreaudio/auhal_capture.cpp).
//
// Safe mode: producer publishes writeIdx with release ordering; consumer acquires writeIdx
// before reading payload slots.
// Mutant mode (-DMUTANT_BUG): drops publish store to relaxed, allowing stale/racy slot reads.

#include "genmc_check.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>

static int g_slot_payload[2] = {0, 0};
static atomic_uint g_write_idx = 0;
static atomic_uint g_read_idx = 0;

#ifdef MUTANT_BUG
#define PUBLISH_MO memory_order_relaxed
#else
#define PUBLISH_MO memory_order_release
#endif

static void* producer_thread(void* arg) {
  (void)arg;
  g_slot_payload[0] = 111;
  atomic_store_explicit(&g_write_idx, 1u, PUBLISH_MO);
  g_slot_payload[1] = 222;
  atomic_store_explicit(&g_write_idx, 2u, PUBLISH_MO);
  return NULL;
}

static void* consumer_thread(void* arg) {
  (void)arg;
  unsigned w = atomic_load_explicit(&g_write_idx, memory_order_acquire);
  if (w >= 1u) {
    GENMC_CHECK(g_slot_payload[0] == 111);
    atomic_store_explicit(&g_read_idx, 1u, memory_order_release);
  }
  if (w >= 2u) {
    GENMC_CHECK(g_slot_payload[1] == 222);
    atomic_store_explicit(&g_read_idx, 2u, memory_order_release);
  }
  return NULL;
}

int main(void) {
  pthread_t t1, t2;
  pthread_create(&t1, NULL, producer_thread, NULL);
  pthread_create(&t2, NULL, consumer_thread, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  return 0;
}
