// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-OAL-1.1, F-OAL-2.1 | lean: DxcaCore.OpenAlAndDspBounds, DxcaCore.IdSpace, DxcaCore.EfxSchema, DxcaCore.EaxLowering | tla: EaxDeferredCommit.tla, LockHierarchy.tla
#pragma once

#include "generated/efx_schema.generated.hpp"
#include "generated/frontend_math.generated.hpp"
#include "generated/pcm_format.generated.hpp"
#include "protocol/efx_ir.hpp"

#include <cmath>
#include <cstdint>

namespace dxca::openal {

inline bool validateObjectId(uint32_t id, uint32_t base, uint32_t count) noexcept {
  return dxca::generated::frontend_math::validateOalObjectId(id, base, count);
}

inline uint32_t validateGenCount(int32_t n, int32_t avail, bool hasPtr) noexcept {
  return dxca::generated::frontend_math::validateOalGenCount(n, avail, hasPtr);
}

inline uint32_t stepAttachRef(uint32_t attachedCount, bool isAttach) noexcept {
  return dxca::generated::frontend_math::stepOalAttachRef(attachedCount, isAttach);
}

inline uint32_t validateDeleteBuffer(uint32_t bid, uint32_t base, uint32_t count,
                                     uint32_t attachedCount, bool allocated) noexcept {
  return dxca::generated::frontend_math::validateOalDeleteBuffer(bid, base, count, attachedCount,
                                                                 allocated);
}

inline uint32_t validateDeleteResource(uint32_t id, uint32_t base, uint32_t count, bool allocated,
                                       bool inUse) noexcept {
  return dxca::generated::frontend_math::validateOalDeleteResource(id, base, count, allocated,
                                                                   inUse);
}

inline uint32_t latchError(uint32_t currentErr, uint32_t newErr) noexcept {
  return dxca::generated::frontend_math::latchOalError(currentErr, newErr);
}

inline dxca::generated::frontend_math::OalDeviceOpenFlat stepDeviceOpen(bool alreadyOpen,
                                                                        bool openOk) noexcept {
  return dxca::generated::frontend_math::stepOalDeviceOpen(alreadyOpen, openOk);
}

inline bool validateCaptureOpen(int32_t freq, int32_t bufferSize, bool formatValid,
                                bool nameValid) noexcept {
  return dxca::generated::frontend_math::validateOalCaptureOpen(freq, bufferSize, formatValid,
                                                                nameValid);
}

inline uint32_t computeCaptureAvailableSamples(uint64_t writeOff, uint64_t readOff,
                                               uint32_t ringCap, uint32_t bpf) noexcept {
  return dxca::generated::frontend_math::computeOalCaptureAvailableSamples(writeOff, readOff,
                                                                           ringCap, bpf);
}

inline dxca::generated::frontend_math::OalCaptureReadFlat stepCaptureSamples(
    uint64_t writeOff, uint64_t readOff, uint32_t ringCap, uint32_t bpf,
    uint32_t reqSamples) noexcept {
  return dxca::generated::frontend_math::stepOalCaptureSamples(writeOff, readOff, ringCap, bpf,
                                                               reqSamples);
}

inline uint32_t loopbackChannelCount(uint32_t chEnum) noexcept {
  return dxca::generated::frontend_math::oalLoopbackChannelCount(chEnum);
}

inline bool isValidLoopbackType(uint32_t typeEnum) noexcept {
  return dxca::generated::frontend_math::isValidOalLoopbackType(typeEnum);
}

inline bool validateLoopbackFormat(int32_t freq, uint32_t chEnum, uint32_t typeEnum) noexcept {
  return dxca::generated::frontend_math::validateOalLoopbackFormat(freq, chEnum, typeEnum);
}

inline dxca::generated::frontend_math::OalAdpcmFrameFlat validateAdpcmBlockAlign(
    bool isMsAdpcm, uint32_t channels, uint32_t unpackAlign) noexcept {
  return dxca::generated::frontend_math::validateOalAdpcmBlockAlign(isMsAdpcm, channels,
                                                                    unpackAlign);
}

inline uint32_t validateBufferDataArgs(int32_t size, int32_t freq, bool hasData, bool formatValid,
                                       uint32_t bpf) noexcept {
  return dxca::generated::frontend_math::validateOalBufferDataArgs(size, freq, hasData, formatValid,
                                                                   bpf);
}

inline uint32_t validateLoopPoints(uint32_t attachedCount, int32_t loopStart, int32_t loopEnd,
                                   uint32_t frameCount) noexcept {
  return dxca::generated::frontend_math::validateOalLoopPoints(attachedCount, loopStart, loopEnd,
                                                               frameCount);
}

inline dxca::generated::frontend_math::OalDistModelFlat mapDistanceModel(
    uint32_t alModel) noexcept {
  return dxca::generated::frontend_math::oalMapDistanceModel(alModel);
}

inline uint32_t mapVoiceState(uint32_t dxcaState) noexcept {
  return dxca::generated::frontend_math::oalMapVoiceState(dxcaState);
}

inline uint32_t stepSourceState(uint32_t curState, uint32_t op, bool hasAudio) noexcept {
  return dxca::generated::frontend_math::stepOalSourceState(curState, op, hasAudio);
}

inline uint32_t validateSourceBufferBind(uint32_t curState, uint32_t bid, uint32_t base,
                                         uint32_t count, bool allocated) noexcept {
  return dxca::generated::frontend_math::validateOalSourceBufferBind(curState, bid, base, count,
                                                                     allocated);
}

inline uint32_t validateQueueBuffers(bool queueMode, uint32_t staticBid, uint32_t fifoCount,
                                     uint32_t nb, uint32_t cap) noexcept {
  return dxca::generated::frontend_math::validateOalQueueBuffers(queueMode, staticBid, fifoCount,
                                                                 nb, cap);
}

inline uint32_t computeProcessedCount(bool isLoopback, uint32_t loopbackQueueIdx,
                                      uint32_t fifoCount, uint32_t doneSeq, uint32_t lastSeq,
                                      uint32_t rtProcessed, bool optimisticStop,
                                      uint32_t optStopSeq, uint32_t unqueuedTotal) noexcept {
  return dxca::generated::frontend_math::computeOalProcessedCount(
      isLoopback, loopbackQueueIdx, fifoCount, doneSeq, lastSeq, rtProcessed, optimisticStop,
      optStopSeq, unqueuedTotal);
}

inline uint32_t resolveSourceState(bool isLoopback, uint32_t expectedState, uint32_t doneSeq,
                                   uint32_t lastSeq, uint32_t rtVoiceState) noexcept {
  return dxca::generated::frontend_math::resolveOalSourceState(isLoopback, expectedState, doneSeq,
                                                               lastSeq, rtVoiceState);
}

inline dxca::generated::frontend_math::OalLoopSpanFlat resolveLoopbackLoopSpan(
    bool queueMode, uint32_t loopStart, uint32_t loopEnd, uint32_t frameCount) noexcept {
  return dxca::generated::frontend_math::resolveOalLoopbackLoopSpan(queueMode, loopStart, loopEnd,
                                                                    frameCount);
}

inline dxca::generated::frontend_math::OalReadPairFlat stepLoopbackReadIndices(
    uint32_t framePos, uint32_t frameCount) noexcept {
  return dxca::generated::frontend_math::stepOalLoopbackReadIndices(framePos, frameCount);
}

inline dxca::generated::frontend_math::OalLoopbackStepFlat stepLoopback(
    uint32_t fifoCount, uint32_t queueIdx, uint64_t framePos, bool seekPending, uint32_t op,
    uint64_t arg) noexcept {
  return dxca::generated::frontend_math::oalLoopbackStep(fifoCount, queueIdx, framePos, seekPending,
                                                         op, arg);
}

inline bool validateSourceScalarMilli(uint32_t kind, int64_t valMilli) noexcept {
  return dxca::generated::frontend_math::validateOalSourceScalarMilli(kind, valMilli);
}

inline bool validateListenerScalarMilli(uint32_t kind, int64_t valMilli) noexcept {
  return dxca::generated::frontend_math::validateOalListenerScalarMilli(kind, valMilli);
}

enum class SourceScalarKind : uint32_t {
  NonNeg = 0u,
  Positive = 1u,
  Unit01 = 2u,
  Angle360 = 3u,
  Range0To10 = 4u,
  Resampler0To2 = 5u,
  Spatialize0To2 = 6u,
};

enum class ListenerScalarKind : uint32_t {
  NonNeg = 0u,
  Positive = 1u,
};

inline bool validateSourceFloat(uint32_t kind, float value) noexcept {
  if (!std::isfinite(value)) return false;
  if (kind == 1u) {
    if (value <= 0.0f) return false;
    if (value < 1.0e-3f) return validateSourceScalarMilli(1u, 1);
  }
  if (kind == 0u && value < 0.0f) return false;
  if (kind == 2u && (value < 0.0f || value > 1.0f)) return false;
  if (kind == 3u && (value < 0.0f || value > 360.0f)) return false;
  if (kind == 4u && (value < 0.0f || value > 10.0f)) return false;
  return validateSourceScalarMilli(kind, dxca::efx_ir::quantizeFiniteI64(value, 1000.0, -1));
}

inline bool validateListenerFloat(uint32_t kind, float value) noexcept {
  if (!std::isfinite(value)) return false;
  if (kind == 1u) {
    if (value <= 0.0f) return false;
    if (value < 1.0e-3f) return validateListenerScalarMilli(1u, 1);
  }
  if (kind == 0u && value < 0.0f) return false;
  return validateListenerScalarMilli(kind, dxca::efx_ir::quantizeFiniteI64(value, 1000.0, -1));
}

inline bool validateEffectType(uint32_t alType) noexcept {
  return dxca::generated::frontend_math::validateOalEffectType(alType);
}

inline dxca::generated::frontend_math::OalEffectIntStepFlat validateEffectIntParam(
    uint32_t effType, uint32_t param, int32_t val) noexcept {
  return dxca::generated::frontend_math::validateOalEffectIntParam(effType, param, val);
}

inline uint32_t validateFilterParam(uint32_t filterType, uint32_t param, float value) noexcept {
  // Always delegate enum-before-value precedence to Lean SSOT (pass -1 for non-finite/OOB values).
  const int64_t valMilli = (!std::isfinite(value) || value < 0.0f || value > 1.0f)
                               ? -1
                               : dxca::efx_ir::quantizeFiniteI64(value, 1000.0, -1);
  return dxca::generated::frontend_math::validateOalFilterParam(filterType, param, valMilli);
}

inline bool validateAuxSlotGain(float value) noexcept {
  if (!std::isfinite(value) || value < 0.0f || value > 1.0f) return false;
  return dxca::generated::frontend_math::validateOalAuxSlotGainMilli(
      dxca::efx_ir::quantizeFiniteI64(value, 1000.0, -1));
}

inline bool validateFilterType(uint32_t alType) noexcept {
  return dxca::generated::frontend_math::validateOalFilterType(alType);
}

inline bool validateBoolInt(int32_t v) noexcept {
  return dxca::generated::frontend_math::validateOalBoolInt(v);
}

inline uint32_t validateEffectFloatParamMicro(uint32_t effType, uint32_t param,
                                              int64_t valMicro) noexcept {
  return dxca::generated::frontend_math::validateOalEffectFloatParamMicro(effType, param, valMicro);
}

inline uint32_t validateEffectFloatParam(uint32_t effType, uint32_t param, float value) noexcept {
  // Enum-before-value precedence handled by Lean: non-finite/extreme values map to INT64_MIN/2 sentinel.
  constexpr int64_t kInvalidMicro = -1000000000000LL;
  int64_t valMicro = kInvalidMicro;
  if (std::isfinite(value) && value >= -1.0e6f && value <= 1.0e6f) {
    valMicro = static_cast<int64_t>(std::llround(static_cast<double>(value) * 1000000.0));
  }
  return dxca::generated::frontend_math::validateOalEffectFloatParamMicro(effType, param, valMicro);
}

inline int64_t sanitizeDedicatedGainMilli(int64_t gainMilli) noexcept {
  return dxca::generated::frontend_math::sanitizeOalDedicatedGainMilli(gainMilli);
}

inline float sanitizeDedicatedGain(float gain) noexcept {
  if (!std::isfinite(gain)) return 0.0f;
  const int64_t m = dxca::efx_ir::quantizeFiniteI64(gain, 1000.0, 0);
  return static_cast<float>(static_cast<double>(sanitizeDedicatedGainMilli(m)) / 1000.0);
}

inline dxca::generated::frontend_math::OalCaptureRunFlat stepCaptureRunState(
    bool running, bool startOp) noexcept {
  return dxca::generated::frontend_math::stepOalCaptureRunState(running, startOp);
}

inline uint32_t mapCaptureFormat(uint32_t alFmt) noexcept {
  return dxca::generated::frontend_math::mapOalCaptureFormat(alFmt);
}

inline bool validateLoopbackRenderArgs(uint32_t samples, uint32_t dstCh) noexcept {
  return dxca::generated::frontend_math::validateOalLoopbackRenderArgs(samples, dstCh);
}

inline dxca::generated::frontend_math::OalLoopAdvFlat stepLoopbackAdvance(uint64_t posMilli,
                                                                          uint64_t stepMilli,
                                                                          uint64_t loopStartMilli,
                                                                          uint64_t loopEndMilli,
                                                                          bool looping) noexcept {
  return dxca::generated::frontend_math::stepOalLoopbackAdvance(posMilli, stepMilli, loopStartMilli,
                                                                loopEndMilli, looping);
}

inline dxca::generated::frontend_math::OalDevicePauseFlat stepDevicePause(bool paused,
                                                                          bool pauseOp) noexcept {
  return dxca::generated::frontend_math::stepOalDevicePause(paused, pauseOp);
}

inline bool validateLoopbackContextAttrs(bool hasFreq, bool hasCh, bool hasType, int32_t freq,
                                         uint32_t chEnum, uint32_t typeEnum) noexcept {
  return dxca::generated::frontend_math::validateOalLoopbackContextAttrs(hasFreq, hasCh, hasType,
                                                                         freq, chEnum, typeEnum);
}

inline uint32_t validateSourceBufferBindStream(uint32_t curState, uint32_t bid, uint32_t base,
                                               uint32_t count, bool allocated, bool queueMode,
                                               uint32_t fifoCount) noexcept {
  return dxca::generated::frontend_math::validateOalSourceBufferBindStream(
      curState, bid, base, count, allocated, queueMode, fifoCount);
}

inline uint32_t validateSeekTarget(bool hasBuf, uint64_t targetFrame,
                                   uint64_t totalFrames) noexcept {
  return dxca::generated::frontend_math::validateOalSeekTarget(hasBuf, targetFrame, totalFrames);
}

inline uint64_t packSoftLatencyQ32(uint64_t whole, uint64_t fracQ32) noexcept {
  return dxca::generated::frontend_math::packOalSoftLatencyQ32(whole, fracQ32);
}

inline uint32_t validateMaxVoices(uint32_t cfgMax, uint32_t openalCap) noexcept {
  return dxca::generated::frontend_math::validateOalMaxVoices(cfgMax, openalCap);
}

inline bool validateAdpcmDecodedBytes(uint64_t sampleCount) noexcept {
  return dxca::generated::frontend_math::validateOalAdpcmDecodedBytes(sampleCount);
}

inline dxca::generated::frontend_math::OalQueueShadowFlat stepQueueShadow(
    uint32_t op, uint32_t fifoCount, uint32_t nextSeq, uint32_t unqueuedTotal, bool optimisticStop,
    uint32_t optStopSeq, bool unixQueueCleared, uint32_t arg) noexcept {
  return dxca::generated::frontend_math::stepOalQueueShadow(
      op, fifoCount, nextSeq, unqueuedTotal, optimisticStop, optStopSeq, unixQueueCleared, arg);
}

inline uint32_t validateEax45SlotSubOp(uint32_t sub, bool locked, bool sameEffect,
                                       int32_t lockVal) noexcept {
  return dxca::generated::frontend_math::validateOalEax45SlotSubOp(sub, locked, sameEffect,
                                                                   lockVal);
}

inline bool shouldForceReattachEaxSlot(uint32_t curSlotId, bool eaxRoomMuted) noexcept {
  return dxca::generated::frontend_math::shouldForceReattachEaxSlot(curSlotId, eaxRoomMuted);
}

inline uint32_t computeEaxSendProductMilli(uint32_t sendMilli, uint32_t roomMilli) noexcept {
  return dxca::generated::frontend_math::computeOalEaxSendProductMilli(sendMilli, roomMilli);
}

inline uint32_t resolveEffectGuidKind(uint32_t guidCode) noexcept {
  return dxca::generated::frontend_math::resolveOalEffectGuidKind(guidCode);
}

inline bool shouldEmitBatch(bool isLoopback) noexcept {
  return dxca::generated::frontend_math::shouldEmitOalBatch(isLoopback);
}

inline uint32_t validateBatchCount(int32_t n, bool hasPtr) noexcept {
  return dxca::generated::frontend_math::validateOalBatchCount(n, hasPtr);
}

}  // namespace dxca::openal
