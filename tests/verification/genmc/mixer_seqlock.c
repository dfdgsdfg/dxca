// SPDX-License-Identifier: LGPL-2.1-or-later
// GenMC C11/RC11 harness for MixerRt head-tracking SeqLock, HeadTracker SeqLock,
// and DxcaLiveStatusSnapshot SeqLock
// (src/dxca/dsp/mixer_rt.cpp, src/dxca/coreaudio/head_tracker_coremotion.mm,
//  include/dxca/live_status.h).
//
// Safe mode: writer uses relaxed odd seq store + release fence before relaxed payload stores,
// then release even seq store; reader acquires s1, reads relaxed payload, issues acquire fence,
// and reloads relaxed s2.
// Mutant mode (-DMUTANT_BUG): reproduces pre-fix missing fences (release store on odd seq with
// no fence after, acquire load on s2 with no fence before), permitting torn reads under RC11.

#include "genmc_check.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>

static atomic_uint g_seq = 0;
static atomic_int g_w = 1;
static atomic_int g_x = 10;

static void* writer_thread(void* arg) {
  (void)arg;
#ifdef MUTANT_BUG
  atomic_store_explicit(&g_seq, 1u, memory_order_release);
  atomic_store_explicit(&g_w, 2, memory_order_relaxed);
  atomic_store_explicit(&g_x, 20, memory_order_release);
  atomic_store_explicit(&g_seq, 2u, memory_order_release);
#else
  atomic_store_explicit(&g_seq, 1u, memory_order_relaxed);
  atomic_thread_fence(memory_order_release);
  atomic_store_explicit(&g_w, 2, memory_order_relaxed);
  atomic_store_explicit(&g_x, 20, memory_order_relaxed);
  atomic_store_explicit(&g_seq, 2u, memory_order_release);
#endif
  return NULL;
}

static void* reader_thread(void* arg) {
  (void)arg;
  unsigned s1 = atomic_load_explicit(&g_seq, memory_order_acquire);
  if ((s1 & 1u) != 0u) {
    return NULL;
  }
  int w = atomic_load_explicit(&g_w, memory_order_relaxed);
  int x = atomic_load_explicit(&g_x, memory_order_relaxed);
#ifdef MUTANT_BUG
  unsigned s2 = atomic_load_explicit(&g_seq, memory_order_acquire);
#else
  atomic_thread_fence(memory_order_acquire);
  unsigned s2 = atomic_load_explicit(&g_seq, memory_order_relaxed);
#endif
  if (s1 == s2) {
    GENMC_CHECK(x == w * 10);
  }
  return NULL;
}

int main(void) {
  pthread_t t1, t2;
  pthread_create(&t1, NULL, writer_thread, NULL);
  pthread_create(&t2, NULL, reader_thread, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  return 0;
}
