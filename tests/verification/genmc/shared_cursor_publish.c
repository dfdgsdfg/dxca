// SPDX-License-Identifier: LGPL-2.1-or-later
// GenMC C11/RC11 harness for SharedCursorTable publication and PE readers
// (src/dxca/dsp/mixer_rt.cpp::atomicPublishCursor <->
//  openal32.cpp / dsound.cpp / mmdevapi.cpp / xaudio2_engine.hpp / sapi_com.cpp / xactengine.cpp).
//
// Safe mode: notifyEpoch and completedRenderEpoch are both stored with release ordering so
// readers acquiring either epoch observe coherent playByteOffset, buffersProcessed, and voiceState.
// Mutant mode (-DMUTANT_BUG): reproduces pre-fix relaxed notifyEpoch store paired with
// acquire load in OpenAL/DirectSound readers.

#include "genmc_check.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>

static atomic_uint g_play_byte_offset = 0;
static atomic_uint g_buffers_processed = 0;
static atomic_uint g_voice_state = 0;
static atomic_uint g_notify_epoch = 0;
static atomic_uint g_completed_render_epoch = 0;

#ifdef MUTANT_BUG
#define NOTIFY_MO memory_order_relaxed
#else
#define NOTIFY_MO memory_order_release
#endif

static void* rt_writer_thread(void* arg) {
  (void)arg;
  atomic_store_explicit(&g_play_byte_offset, 256u, memory_order_relaxed);
  atomic_store_explicit(&g_buffers_processed, 1u, memory_order_relaxed);
  atomic_store_explicit(&g_voice_state, 1u, memory_order_relaxed);
  atomic_store_explicit(&g_notify_epoch, 1u, NOTIFY_MO);
  atomic_store_explicit(&g_completed_render_epoch, 1u, memory_order_release);
  return NULL;
}

static void* notify_reader_thread(void* arg) {
  (void)arg;
  if (atomic_load_explicit(&g_notify_epoch, memory_order_acquire) >= 1u) {
    unsigned st = atomic_load_explicit(&g_voice_state, memory_order_relaxed);
    unsigned proc = atomic_load_explicit(&g_buffers_processed, memory_order_relaxed);
    unsigned play = atomic_load_explicit(&g_play_byte_offset, memory_order_relaxed);
    GENMC_CHECK(st == 1u && proc == 1u && play == 256u);
  }
  return NULL;
}

static void* epoch_reader_thread(void* arg) {
  (void)arg;
  if (atomic_load_explicit(&g_completed_render_epoch, memory_order_acquire) >= 1u) {
    unsigned ne = atomic_load_explicit(&g_notify_epoch, memory_order_relaxed);
    unsigned st = atomic_load_explicit(&g_voice_state, memory_order_relaxed);
    unsigned play = atomic_load_explicit(&g_play_byte_offset, memory_order_relaxed);
    GENMC_CHECK(ne == 1u && st == 1u && play == 256u);
  }
  return NULL;
}

int main(void) {
  pthread_t t1, t2, t3;
  pthread_create(&t1, NULL, rt_writer_thread, NULL);
  pthread_create(&t2, NULL, notify_reader_thread, NULL);
  pthread_create(&t3, NULL, epoch_reader_thread, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  pthread_join(t3, NULL);
  return 0;
}
