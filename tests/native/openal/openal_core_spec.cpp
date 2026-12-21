// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dxca/id_space.h"
#include "openal/openal_math.hpp"
#include "pbt_harness.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "openal_core_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

}  // namespace

int main() {
  using namespace dxca::openal;

  // 1. Object ID partition bounds (disjoint user OpenAL vs EAX-reserved slots/effects/filters).
  if (!check(!validateObjectId(0u, DXCA_OPENAL_BUFFER_BASE, DXCA_OPENAL_BUFFER_COUNT) &&
                 validateObjectId(DXCA_OPENAL_BUFFER_BASE, DXCA_OPENAL_BUFFER_BASE,
                                  DXCA_OPENAL_BUFFER_COUNT) &&
                 validateObjectId(DXCA_OPENAL_BUFFER_BASE + DXCA_OPENAL_BUFFER_COUNT - 1u,
                                  DXCA_OPENAL_BUFFER_BASE, DXCA_OPENAL_BUFFER_COUNT) &&
                 !validateObjectId(DXCA_OPENAL_BUFFER_BASE + DXCA_OPENAL_BUFFER_COUNT,
                                   DXCA_OPENAL_BUFFER_BASE, DXCA_OPENAL_BUFFER_COUNT) &&
                 !validateObjectId(DXCA_OPENAL_EAX_AUX_SLOT_BASE, DXCA_OPENAL_AUX_SLOT_BASE,
                                   DXCA_OPENAL_AUX_SLOT_COUNT) &&
                 !validateObjectId(DXCA_OPENAL_EAX_EFFECT_BASE, DXCA_OPENAL_EFFECT_BASE,
                                   DXCA_OPENAL_EFFECT_COUNT) &&
                 !validateObjectId(DXCA_OPENAL_EAX_FILTER_BASE, DXCA_OPENAL_FILTER_BASE,
                                   DXCA_OPENAL_FILTER_COUNT),
             "object ID partition check failed")) {
    return 1;
  }

  // 2. Gen count validation (neg, zero, null ptr, OOM, ok).
  if (!check(validateGenCount(-1, 16, true) == 1u &&
                 validateGenCount(0, 0, false) == 0u &&
                 validateGenCount(1, 16, false) == 1u &&
                 validateGenCount(17, 16, true) == 2u &&
                 validateGenCount(16, 16, true) == 0u,
             "validateGenCount mismatch")) {
    return 1;
  }

  // 3. Attach refcount saturation / non-underflow & delete guards.
  if (!check(stepAttachRef(0u, false) == 0u &&
                 stepAttachRef(0u, true) == 1u &&
                 stepAttachRef(stepAttachRef(5u, true), false) == 5u &&
                 validateDeleteBuffer(0u, 1u, 64u, 0u, false) == 1u &&
                 validateDeleteBuffer(65u, 1u, 64u, 0u, true) == 2u &&
                 validateDeleteBuffer(5u, 1u, 64u, 0u, false) == 2u &&
                 validateDeleteBuffer(5u, 1u, 64u, 1u, true) == 3u &&
                 validateDeleteBuffer(5u, 1u, 64u, 0u, true) == 0u &&
                 validateDeleteResource(0u, 1u, 4u, false, false) == 1u &&
                 validateDeleteResource(5u, 1u, 4u, true, false) == 1u &&
                 validateDeleteResource(2u, 1u, 4u, false, false) == 1u &&
                 validateDeleteResource(2u, 1u, 4u, true, true) == 2u &&
                 validateDeleteResource(2u, 1u, 4u, true, false) == 0u,
             "attach/delete resource guard mismatch")) {
    return 1;
  }

  // 4. First-error latching & singleton device open idempotence.
  if (!check(latchError(0u, 0xA001u) == 0xA001u &&
                 latchError(0xA001u, 0xA003u) == 0xA001u &&
                 latchError(0u, 0u) == 0u,
             "first-error latch mismatch")) {
    return 1;
  }
  {
    const auto d0 = stepDeviceOpen(false, true);
    const auto d1 = stepDeviceOpen(false, false);
    const auto d2 = stepDeviceOpen(true, false);
    if (!check(d0.ok && d0.callSessionOpen && d0.nextOpen &&
                   !d1.ok && !d1.callSessionOpen && !d1.nextOpen &&
                   d2.ok && !d2.callSessionOpen && d2.nextOpen,
               "stepDeviceOpen mismatch")) {
      return 1;
    }
  }

  // 5. Capture open validation & overrun-aligned available/step parity.
  if (!check(validateCaptureOpen(48000, 1024, true, true) &&
                 !validateCaptureOpen(0, 1024, true, true) &&
                 !validateCaptureOpen(48000, 0, true, true) &&
                 !validateCaptureOpen(48000, 1024, false, true) &&
                 !validateCaptureOpen(48000, 1024, true, false),
             "validateCaptureOpen mismatch")) {
    return 1;
  }
  {
    // Overrun case: writeOff - readOff > ringCap; read aligns to (writeOff - ringCap) rounded up to bpf.
    const uint64_t w = 5000ull;
    const uint64_t r = 100ull;
    const uint32_t cap = 1024u;
    const uint32_t bpf = 4u;
    const uint32_t avail = computeCaptureAvailableSamples(w, r, cap, bpf);
    const auto stepOk = stepCaptureSamples(w, r, cap, bpf, avail);
    const auto stepFail = stepCaptureSamples(w, r, cap, bpf, avail + 1u);
    if (!check(avail == 256u &&
                   stepOk.ok &&
                   stepOk.firstLen + stepOk.secondLen == avail * bpf &&
                   stepOk.nextReadOff == stepOk.alignedReadOff + avail * bpf &&
                   stepOk.nextReadOff <= w &&
                   !stepFail.ok,
               "capture overrun available/step parity mismatch")) {
      return 1;
    }
  }

  // 6. Loopback format & ADPCM uint16_t overflow guard.
  if (!check(loopbackChannelCount(0x1500u) == 1u &&
                 loopbackChannelCount(0x1501u) == 2u &&
                 loopbackChannelCount(0x1503u) == 4u &&
                 loopbackChannelCount(0x1504u) == 6u &&
                 loopbackChannelCount(0x1506u) == 8u &&
                 loopbackChannelCount(0x15FFu) == 0u &&
                 isValidLoopbackType(0x1400u) &&
                 isValidLoopbackType(0x1402u) &&
                 isValidLoopbackType(0x1406u) &&
                 !isValidLoopbackType(0x1407u) &&
                 validateLoopbackFormat(48000, 0x1501u, 0x1406u) &&
                 !validateLoopbackFormat(0, 0x1501u, 0x1406u),
             "loopback format validation mismatch")) {
    return 1;
  }
  {
    const auto imaOk = validateAdpcmBlockAlign(false, 2u, 65u);
    const auto imaBad = validateAdpcmBlockAlign(false, 3u, 65u);
    const auto msOk = validateAdpcmBlockAlign(true, 2u, 500u);
    const auto msOverflow = validateAdpcmBlockAlign(true, 2u, 100000u);
    const auto imaOverflow = validateAdpcmBlockAlign(false, 2u, 200000u);
    if (!check(imaOk.valid && imaOk.samplesPerBlock == 65u && imaOk.blockAlign == 72u &&
                   !imaBad.valid &&
                   msOk.valid && msOk.samplesPerBlock == 500u && msOk.blockAlign == 512u &&
                   !msOverflow.valid && !imaOverflow.valid,
               "ADPCM block align guard mismatch")) {
      return 1;
    }
  }

  // 7. BufferData args, loop points, distance model, voice state & source state transitions.
  if (!check(validateBufferDataArgs(1024, 48000, true, true, 4u) == 0u &&
                 validateBufferDataArgs(0, 48000, false, true, 4u) == 0u &&
                 validateBufferDataArgs(1024, 48000, false, true, 4u) == 1u &&
                 validateBufferDataArgs(1023, 48000, true, true, 4u) == 1u &&
                 validateBufferDataArgs(1024, 0, true, true, 4u) == 1u &&
                 validateBufferDataArgs(1024, 48000, true, false, 4u) == 2u &&
                 validateLoopPoints(0u, 10, 100, 200u) == 0u &&
                 validateLoopPoints(1u, 10, 100, 200u) == 1u &&
                 validateLoopPoints(0u, 100, 100, 200u) == 2u &&
                 validateLoopPoints(0u, 0, 201, 200u) == 2u,
             "buffer data / loop points mismatch")) {
    return 1;
  }
  {
    const auto dm0 = mapDistanceModel(0u);
    const auto dm2 = mapDistanceModel(0xD002u);
    const auto dmBad = mapDistanceModel(0xD099u);
    if (!check(dm0.valid && dm0.dxcaModel == 0u &&
                   dm2.valid && dm2.dxcaModel == 2u &&
                   !dmBad.valid &&
                   mapVoiceState(0u) == 0x1011u &&
                   mapVoiceState(1u) == 0x1012u &&
                   mapVoiceState(2u) == 0x1013u &&
                   mapVoiceState(3u) == 0x1014u &&
                   stepSourceState(0x1011u, 0u, true) == 0x1012u &&
                   stepSourceState(0x1011u, 0u, false) == 0x1014u &&
                   stepSourceState(0x1012u, 1u, true) == 0x1014u &&
                   stepSourceState(0x1011u, 1u, true) == 0x1014u &&
                   stepSourceState(0x1012u, 2u, true) == 0x1013u &&
                   stepSourceState(0x1014u, 2u, true) == 0x1014u &&
                   stepSourceState(0x1014u, 3u, true) == 0x1011u,
               "distance model / source state machine mismatch")) {
      return 1;
    }
  }

  // 8. Source buffer bind, queue buffers, processed count, resolveSourceState, loopback rewind/span.
  if (!check(validateSourceBufferBind(0x1012u, 1u, 1u, 64u, true) == 2u &&
                 validateSourceBufferBind(0x1013u, 1u, 1u, 64u, true) == 2u &&
                 validateSourceBufferBind(0x1014u, 0u, 1u, 64u, false) == 0u &&
                 validateSourceBufferBind(0x1011u, 1u, 1u, 64u, true) == 0u &&
                 validateSourceBufferBind(0x1011u, 99u, 1u, 64u, true) == 1u &&
                 validateQueueBuffers(false, 5u, 0u, 1u, 128u) == 1u &&
                 validateQueueBuffers(true, 0u, 120u, 9u, 128u) == 2u &&
                 validateQueueBuffers(true, 0u, 120u, 8u, 128u) == 0u &&
                 computeProcessedCount(true, 10u, 6u, 0u, 0u, 0u, false, 0u, 0u) == 6u &&
                 resolveSourceState(true, 0x1012u, 0u, 5u, 3u) == 0x1012u &&
                 resolveSourceState(false, 0x1012u, 3u, 5u, 3u) == 0x1012u &&
                 resolveSourceState(false, 0x1012u, 5u, 5u, 3u) == 0x1014u,
             "source bind / queue / processed / resolveSourceState mismatch")) {
    return 1;
  }
  {
    const auto rew = stepLoopback(4u, 2u, 1234ull, true, 5u, 0ull);
    const auto spanStatic = resolveLoopbackLoopSpan(false, 10u, 50u, 100u);
    const auto spanQueue = resolveLoopbackLoopSpan(true, 10u, 50u, 100u);
    const auto rp = stepLoopbackReadIndices(99u, 100u);
    if (!check(rew.fifoCount == 4u && rew.queueIdx == 0u && rew.framePos == 0ull &&
                   !rew.seekPending &&
                   spanStatic.startPos == 10u && spanStatic.endPos == 50u &&
                   spanStatic.span == 40u &&
                   spanQueue.startPos == 0u && spanQueue.endPos == 100u && spanQueue.span == 100u &&
                   rp.idx0 == 99u && rp.idx1 == 99u,
               "loopback rewind / loop span / read pair mismatch")) {
      return 1;
    }
  }

  // 9. Source/listener scalar validators, EFX effect/filter/aux slot validators.
  if (!check(validateSourceFloat(0u, 0.0f) && !validateSourceFloat(0u, -0.01f) &&
                 validateSourceFloat(1u, 1e-5f) && !validateSourceFloat(1u, 0.0f) &&
                 validateSourceFloat(2u, 1.0f) && !validateSourceFloat(2u, 1.01f) &&
                 validateSourceFloat(3u, 360.0f) && !validateSourceFloat(3u, 360.5f) &&
                 validateSourceFloat(4u, 10.0f) && !validateSourceFloat(4u, 10.1f) &&
                 !validateSourceFloat(0u, std::numeric_limits<float>::quiet_NaN()) &&
                 validateListenerFloat(0u, 0.5f) && !validateListenerFloat(0u, -0.1f) &&
                 validateListenerFloat(1u, 343.3f) && !validateListenerFloat(1u, 0.0f) &&
                 validateEffectType(0x0000u) && validateEffectType(0x8000u) &&
                 validateEffectType(0x000Cu) && !validateEffectType(0x000Du) &&
                 validateEffectIntParam(0x0008u, 0x0001u, 12).code == 0u &&
                 validateEffectIntParam(0x0008u, 0x0001u, 13).code == 2u &&
                 validateEffectIntParam(0x0007u, 0x0002u, -24).code == 0u &&
                 validateEffectIntParam(0x0007u, 0x0002u, 25).code == 2u &&
                 validateEffectIntParam(0x0007u, 0x0002u, -12).clampedVal == -12 &&
                 validateFilterParam(0x0001u, 0x0001u, 0.5f) == 0u &&
                 validateFilterParam(0x0001u, 0x0001u, 1.2f) == 1u &&
                 validateFilterParam(0x0001u, 0x0003u, 0.5f) == 2u &&
                 validateFilterParam(0x0000u, 0x0001u, 2.0f) == 2u &&
                 validateFilterParam(0x0002u, 0x0002u, 0.5f) == 0u &&
                 validateFilterParam(0x0003u, 0x0003u, 0.5f) == 0u &&
                 validateAuxSlotGain(0.75f) && !validateAuxSlotGain(-0.01f) &&
                 !validateAuxSlotGain(1.01f) &&
                 !validateAuxSlotGain(std::numeric_limits<float>::infinity()),
             "source/listener/EFX parameter validation mismatch")) {
    return 1;
  }

  // 9b. Batch 2 residual guards: EFX float table, filter type, bool int, pause/capture/queue FSMs,
  // loopback O(1) wrap, 32-bit render overflow, EAX slot lock & mute preservation.
  if (!check(validateFilterType(0u) && validateFilterType(3u) && !validateFilterType(4u) &&
                 validateBoolInt(0) && validateBoolInt(1) && !validateBoolInt(2) &&
                 !validateBoolInt(-1) &&
                 validateEffectFloatParam(0x0001u, 0x0005u, 1.49f) == 0u &&
                 validateEffectFloatParam(0x0001u, 0x0005u, -1.0f) == 2u &&
                 validateEffectFloatParam(0x0000u, 0x0001u, -1.0f) == 1u &&
                 validateEffectFloatParam(0x000Au, 0x0004u, 0.00003f) == 0u &&
                 validateEffectFloatParam(0x000Au, 0x0004u, 0.00001f) == 2u &&
                 validateEffectFloatParam(0x9000u, 0x0001u, 1.0f) == 0u &&
                 validateEffectFloatParam(0x9000u, 0x0001u, -0.5f) == 2u &&
                 sanitizeDedicatedGain(-5.0f) == 0.0f &&
                 sanitizeDedicatedGain(2000.0f) == 1000.0f &&
                 sanitizeDedicatedGain(std::numeric_limits<float>::quiet_NaN()) == 0.0f &&
                 stepCaptureRunState(false, true).shouldEmit &&
                 !stepCaptureRunState(true, true).shouldEmit &&
                 stepCaptureRunState(true, false).shouldEmit &&
                 !stepCaptureRunState(false, false).shouldEmit &&
                 mapCaptureFormat(0x1100u) == 1u && mapCaptureFormat(0x10011u) == 6u &&
                 mapCaptureFormat(0x9999u) == 0u &&
                 validateLoopbackRenderArgs(48000u, 8u) &&
                 !validateLoopbackRenderArgs(536870912u, 8u) &&
                 !validateLoopbackRenderArgs(1024u, 0u) &&
                 stepDevicePause(false, true).shouldTransition &&
                 !stepDevicePause(true, true).shouldTransition &&
                 stepDevicePause(true, false).shouldTransition &&
                 !stepDevicePause(false, false).shouldTransition &&
                 validateLoopbackContextAttrs(true, true, true, 48000, 0x1501u, 0x1406u) &&
                 !validateLoopbackContextAttrs(false, true, true, 48000, 0x1501u, 0x1406u) &&
                 validateSourceBufferBindStream(0x1014u, 1u, 1u, 64u, true, true, 2u) == 2u &&
                 validateSourceBufferBindStream(0x1014u, 0u, 1u, 64u, false, true, 2u) == 0u &&
                 validateSeekTarget(false, 100u, 0u) == 1u &&
                 validateSeekTarget(true, 100u, 50u) == 2u &&
                 validateSeekTarget(true, 50u, 50u) == 0u &&
                 packSoftLatencyQ32(0xFFFFFFFFull, 0x1234u) < 9223372036854775808ull &&
                 validateMaxVoices(32u, 64u) == 32u &&
                 validateMaxVoices(4u, 64u) == 64u &&
                 validateMaxVoices(128u, 64u) == 64u &&
                 validateAdpcmDecodedBytes(1000000u) &&
                 !validateAdpcmDecodedBytes(2000000000ull) &&
                 validateEax45SlotSubOp(1u, true, false, 0) == 1u &&
                 validateEax45SlotSubOp(2u, true, false, 0) == 1u &&
                 validateEax45SlotSubOp(2u, true, true, 0) == 0u &&
                 validateEax45SlotSubOp(4u, false, true, 2) == 2u &&
                 !shouldForceReattachEaxSlot(0u, true) &&
                 shouldForceReattachEaxSlot(0u, false) &&
                 computeEaxSendProductMilli(500u, 500u) == 250u &&
                 computeEaxSendProductMilli(5000u, 5000u) == 1000u &&
                 resolveEffectGuidKind(1u) == 12u &&
                 resolveEffectGuidKind(13u) == 0u &&
                 !shouldEmitBatch(true) && shouldEmitBatch(false) &&
                 validateBatchCount(-1, true) == 2u &&
                 validateBatchCount(0, false) == 1u &&
                 validateBatchCount(1, false) == 2u &&
                 validateBatchCount(2, true) == 0u,
             "Batch 2 OpenAL residual guard mismatch")) {
    return 1;
  }
  {
    // Queue shadow FSM: Stop followed by Queue preserves optimisticStopSeq!
    const auto s1 = stepQueueShadow(1u, 3u, 10u, 7u, false, 0u, false, 0u);
    const auto s2 = stepQueueShadow(0u, static_cast<uint32_t>(s1.fifoCount),
                                    static_cast<uint32_t>(s1.nextSeq),
                                    static_cast<uint32_t>(s1.unqueuedTotal), s1.optimisticStop,
                                    static_cast<uint32_t>(s1.optimisticStopSeq),
                                    s1.unixQueueCleared, 2u);
    const auto adv = stepLoopbackAdvance(5000ull, 999999999999ull, 1000ull, 10000ull, true);
    if (!check(s2.optimisticStop && s2.optimisticStopSeq == 10u && s2.fifoCount == 5u &&
                   adv.wrapped && !adv.reachedEnd &&
                   adv.nextPosMilli >= 1000ull && adv.nextPosMilli < 10000ull,
               "queue shadow stop+queue or O(1) loopback advance mismatch")) {
      return 1;
    }
  }

  // 10. Randomized PBT invariants across capture, loopback, and processed count.
  dxca::test::SplitMix64 rng(0x4F414C3131ULL);
  for (int i = 0; i < 200; ++i) {
    const uint32_t bpf = 4u;
    const uint32_t cap = bpf * (16u + rng.range(0u, 512u));
    const uint64_t r = rng.range(0u, 4096u);
    const uint64_t w = r + rng.range(0u, cap * 2u);
    const uint32_t avail = computeCaptureAvailableSamples(w, r, cap, bpf);
    const auto okStep = stepCaptureSamples(w, r, cap, bpf, avail);
    const auto overStep = stepCaptureSamples(w, r, cap, bpf, avail + 1u);
    if (avail == 0u) {
      if (!check(!okStep.ok && !overStep.ok, "PBT zero-avail capture step should not read")) {
        return 1;
      }
    } else if (!check(okStep.ok &&
                          okStep.firstLen + okStep.secondLen == avail * bpf &&
                          okStep.nextReadOff <= w &&
                          !overStep.ok,
                      "PBT capture overrun invariant violated")) {
      return 1;
    }
    const uint32_t fc = 1u + rng.range(0u, 2048u);
    const uint32_t pos = rng.range(0u, fc + 64u);
    const auto rp = stepLoopbackReadIndices(pos, fc);
    if (!check(rp.idx0 < fc && rp.idx1 < fc, "PBT loopback read indices out of bounds")) {
      return 1;
    }
    const uint32_t fifo = rng.range(0u, 128u);
    const uint32_t proc = computeProcessedCount((i & 1) != 0, rng.range(0u, 256u), fifo,
                                                rng.range(0u, 200u), rng.range(0u, 200u),
                                                rng.range(0u, 256u), (i & 2) != 0,
                                                rng.range(0u, 200u), rng.range(0u, 200u));
    if (!check(proc <= fifo, "PBT processed count exceeded fifoCount")) {
      return 1;
    }
  }

  std::printf("openal_core_spec: PASS\n");
  return 0;
}
