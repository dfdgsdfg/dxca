// SPDX-License-Identifier: LGPL-2.1-or-later
// GenMC C11/RC11 harness for epoch-waterline slab reclamation
// (src/dxca/dsp/mixer_rt.cpp::completedRenderEpoch_ <->
//  src/dxca/runtime/audio_session.cpp::reapRetiredSlabs).
//
// Safe mode: RT IOProc publishes completedRenderEpoch with release ordering after finishing
// reads from the retired PCM slab; control thread acquires completedRenderEpoch before freeing.
// Mutant mode (-DMUTANT_BUG): drops epoch publication to relaxed, allowing premature reclaim.

#include "genmc_check.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>

static int g_slab_data = 0;
static atomic_uint_fast64_t g_slab_published = 0;
static atomic_uint_fast64_t g_completed_epoch = 0;

#ifdef MUTANT_BUG
#define EPOCH_MO memory_order_relaxed
#else
#define EPOCH_MO memory_order_release
#endif

static void* control_thread(void* arg) {
  (void)arg;
  // Publish immutable PCM slab for render epoch 1.
  g_slab_data = 77;
  atomic_store_explicit(&g_slab_published, 1ull, memory_order_release);
  // Only reclaim/overwrite slab once completedRenderEpoch passes retirement watermark.
  if (atomic_load_explicit(&g_completed_epoch, memory_order_acquire) >= 1ull) {
    g_slab_data = 88;
  }
  return NULL;
}

static void* rt_ioproc_thread(void* arg) {
  (void)arg;
  if (atomic_load_explicit(&g_slab_published, memory_order_acquire) >= 1ull) {
    int observed = g_slab_data;
    GENMC_CHECK(observed == 77);
    atomic_store_explicit(&g_completed_epoch, 1ull, EPOCH_MO);
  }
  return NULL;
}

int main(void) {
  pthread_t t1, t2;
  pthread_create(&t1, NULL, control_thread, NULL);
  pthread_create(&t2, NULL, rt_ioproc_thread, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  return 0;
}
