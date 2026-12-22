// SPDX-License-Identifier: LGPL-2.1-or-later
// Hard real-time AudioSession IOProc entry trampoline and lock-free HeadTracker reader.
// Compiled into dxca_auhal_ioproc_rt_lib (-fno-exceptions -fno-rtti) and strictly audited
// by dxca-rt-symbols-audit (zero heap alloc/free, zero locks, zero syscalls, zero ObjC).
#include "coreaudio/auhal_ioproc_rt.hpp"
#include "coreaudio/head_tracker.hpp"
#include "generated/spatial_ca.generated.hpp"
#include "protocol/wire_validate.hpp"
#include "runtime/audio_session.hpp"

#include <atomic>

namespace dxca::coreaudio {

bool HeadTracker::tryGetQuaternion(float& outW, float& outX, float& outY,
                                   float& outZ) const noexcept DXCA_RT_NONBLOCKING {
  for (int attempt = 0; attempt < 16; ++attempt) {
    const uint32_t s0 = seq_.load(std::memory_order_acquire);
    if ((s0 & 1u) != 0u) {
      continue;
    }
    const float w = quat_[0].load(std::memory_order_relaxed);
    const float x = quat_[1].load(std::memory_order_relaxed);
    const float y = quat_[2].load(std::memory_order_relaxed);
    const float z = quat_[3].load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    const uint32_t s1 = seq_.load(std::memory_order_relaxed);
    if (dxca::protocol::seqReaderAccept(s0, s1)) {
      outW = w;
      outX = x;
      outY = y;
      outZ = z;
      return true;
    }
  }
  return false;
}

void HeadTracker::getQuaternion(float& outW, float& outX, float& outY,
                                float& outZ) const noexcept DXCA_RT_NONBLOCKING {
  if (!tryGetQuaternion(outW, outX, outY, outZ)) {
    outW = 1.0f;
    outX = 0.0f;
    outY = 0.0f;
    outZ = 0.0f;
  }
}

}  // namespace dxca::coreaudio

namespace dxca::runtime {

void AudioSession::rtRenderTrampoline(void* userData, float* outStereo, uint32_t frameCount,
                                      uint32_t sampleRate) noexcept {
  auto* self = static_cast<AudioSession*>(userData);
  if (!self) {
    return;
  }
  if (self->ringHdr_ && self->mixer_) {
    const uint32_t atten = __atomic_load_n(&self->ringHdr_->focusAttenMilli, __ATOMIC_ACQUIRE);
    const uint32_t gainMilli = dxca::generated::spatial_ca::computeFocusGainMilli(atten);
    self->mixer_->setFocusGain(static_cast<float>(gainMilli) * 0.001f);
  }
  if (self->mixer_ && (self->desc_.config.headTrackingMode != 0u || self->headTracker_.active())) {
    float qw = 1.0f;
    float qx = 0.0f;
    float qy = 0.0f;
    float qz = 0.0f;
    if (self->headTracker_.tryGetQuaternion(qw, qx, qy, qz)) {
      self->mixer_->setHeadTrackQuaternion(qw, qx, qy, qz);
    }
  }
  coreaudio::rtRenderSessionStep(
      self->mixer_.get(), outStereo, frameCount, sampleRate, self->cursorTable_,
      self->cursorSlotCount_, &self->renderBlockNsMax_, &self->traceEnabled_, &self->rtTraceRing_);
}

}  // namespace dxca::runtime

extern "C" void dxcaAudioSessionRtRenderTrampoline(void* userData, float* outStereo,
                                                   uint32_t frameCount,
                                                   uint32_t sampleRate) noexcept {
  dxca::runtime::AudioSession::rtRenderTrampoline(userData, outStereo, frameCount, sampleRate);
}
