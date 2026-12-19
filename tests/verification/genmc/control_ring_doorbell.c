// SPDX-License-Identifier: LGPL-2.1-or-later
// GenMC C11/RC11 harness for SharedControlRing doorbell Store-Buffering barrier
// (src/winedxca/pe/winedxca_bridge.cpp::submitPacketLocked <->
//  src/dxca/runtime/audio_session.cpp::controlThreadLoop / tryEnterControlSleep).
//
// Safe mode: Producer publishes writeOffset with seq_cst before seq_cst load of doorbellState,
// pairing symmetrically with Consumer's seq_cst store(SLEEPING) + seq_cst load(writeOffset).
// Mutant mode (-DMUTANT_BUG): reproduces pre-fix release store on writeOffset, permitting
// RC11 / x86-TSO store-buffer lost wakeup (Consumer sleeps while Producer skips doorbell).

#include "genmc_check.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#define DOORBELL_AWAKE 1u
#define DOORBELL_SLEEPING 2u

static int g_packet_payload = 0;
static atomic_uint g_write_offset = 0;
static atomic_uint g_doorbell_state = DOORBELL_AWAKE;
static atomic_bool g_rang_doorbell = false;
static atomic_bool g_consumer_slept = false;

#ifdef MUTANT_BUG
#define WRITE_OFF_MO memory_order_release
#else
#define WRITE_OFF_MO memory_order_seq_cst
#endif

static void* producer_thread(void* arg) {
  (void)arg;
  g_packet_payload = 0xD4CA;
  atomic_store_explicit(&g_write_offset, 1u, WRITE_OFF_MO);
  if (atomic_load_explicit(&g_doorbell_state, memory_order_seq_cst) != DOORBELL_AWAKE) {
    atomic_store_explicit(&g_rang_doorbell, true, memory_order_release);
  }
  return NULL;
}

static void* consumer_thread(void* arg) {
  (void)arg;
  atomic_store_explicit(&g_doorbell_state, DOORBELL_SLEEPING, memory_order_seq_cst);
  unsigned w = atomic_load_explicit(&g_write_offset, memory_order_seq_cst);
  if (w == 0u) {
    atomic_store_explicit(&g_consumer_slept, true, memory_order_release);
  } else {
    GENMC_CHECK(g_packet_payload == 0xD4CA);
  }
  return NULL;
}

int main(void) {
  pthread_t t1, t2;
  pthread_create(&t1, NULL, producer_thread, NULL);
  pthread_create(&t2, NULL, consumer_thread, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  bool slept = atomic_load_explicit(&g_consumer_slept, memory_order_acquire);
  bool rang = atomic_load_explicit(&g_rang_doorbell, memory_order_acquire);
  GENMC_CHECK(!(slept && !rang));
  return 0;
}
