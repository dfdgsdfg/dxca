// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BACK-1.3 | lean: DxcaCore.EpochLifetime, DxcaCore.RtPeripherals | tla: SharedCaptureRing.tla
#include "coreaudio/auhal_capture_ioproc_rt.hpp"

#include "generated/pcm_format.generated.hpp"
#include "protocol/wire_validate.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dxca::coreaudio {

namespace {
constexpr bool strEqCapRt(const char* a, const char* b) noexcept {
  while (*a && *b) {
    if (*a != *b) return false;
    ++a;
    ++b;
  }
  return *a == *b;
}

struct CaptureOverrunPolicyRt {
  bool advancesWrite = false;
  bool advancesRead = false;
  bool incrementsOverrun = true;
  bool guardActive = true;
};

constexpr CaptureOverrunPolicyRt loadCaptureOverrunPolicyRt() noexcept {
  CaptureOverrunPolicyRt p{};
#define DXCA_CAPTURE_RING_POLICY(Evt, AdvW, AdvR, IncOv) \
  if (strEqCapRt(Evt, "ProduceOverrun")) {               \
    p.advancesWrite = (AdvW);                            \
    p.advancesRead = (AdvR);                             \
    p.incrementsOverrun = (IncOv);                       \
  }
#define DXCA_CAPTURE_RING_OVERFLOW_GUARD(ClampRead) p.guardActive = (ClampRead);
#include "generated/capture_ring_table.generated.inc"
#undef DXCA_CAPTURE_RING_OVERFLOW_GUARD
#undef DXCA_CAPTURE_RING_POLICY
  return p;
}

constexpr CaptureOverrunPolicyRt kCaptureOverrunPolicy = loadCaptureOverrunPolicyRt();
static_assert(!kCaptureOverrunPolicy.advancesWrite && !kCaptureOverrunPolicy.advancesRead &&
                  kCaptureOverrunPolicy.incrementsOverrun && kCaptureOverrunPolicy.guardActive,
              "SharedCaptureRing must enforce strict SPSC drop-newest on overrun");
}  // namespace

void rtPushCapturedPcm(DxcaSharedCaptureRingHeader* hdr, uint8_t* ringData, uint32_t capBytes,
                       const uint8_t* bytes, uint32_t byteSize) noexcept DXCA_RT_NONBLOCKING {
  if (!hdr || !ringData || capBytes == 0u || !bytes || byteSize == 0u) {
    return;
  }
  const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_RELAXED);
  const uint64_t r = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_ACQUIRE);
  const auto plan = dxca::protocol::planCaptureRingPush(w, r, capBytes, byteSize);
  if (!plan.valid) {
    return;
  }
  if (plan.overrunDelta > 0u) {
    // Strict lock-free SPSC drop-newest on full (table-bound via capture_ring_table.generated.inc):
    // never overwrite unread bytes that PE may be concurrently copying out of the capture ring.
    if (kCaptureOverrunPolicy.guardActive && kCaptureOverrunPolicy.incrementsOverrun) {
      __atomic_fetch_add(&hdr->overrunCount, plan.overrunDelta, __ATOMIC_RELAXED);
    }
    return;
  }
  const uint8_t* src = bytes + plan.srcSkip;
  std::memcpy(ringData + plan.pos, src, plan.firstLen);
  if (plan.secondLen > 0u) {
    std::memcpy(ringData, src + plan.firstLen, plan.secondLen);
  }
  __atomic_store_n(&hdr->writeByteOffset, plan.nextWriteOff, __ATOMIC_RELEASE);
}

void rtEncodeAndPushFloat(const AuhalCaptureRtBridge* bridge, const float* inFloat, uint32_t frames,
                          uint32_t srcCh) noexcept DXCA_RT_NONBLOCKING {
  if (!bridge || !inFloat || frames == 0u || srcCh == 0u || !bridge->ioEncodedScratch ||
      bridge->ioEncodedScratchBytes == 0u) {
    return;
  }
  const auto spec = dxca::generated::lookupPcmFormat(bridge->sampleFormat);
  const uint32_t dstCh = spec.valid ? spec.inChannels : bridge->channels;
  const uint32_t sampleBits = spec.valid ? spec.sampleBits : 16u;
  const bool isFloat = spec.valid ? spec.isFloat : false;
  const uint32_t sampleBytes = sampleBits / 8u;
  const uint32_t bpf = dstCh * sampleBytes;
  if (dstCh == 0u || sampleBytes == 0u || bpf == 0u) {
    return;
  }

  const uint32_t maxFramesPerChunk = bridge->ioEncodedScratchBytes / bpf;
  if (maxFramesPerChunk == 0u) {
    return;
  }

  auto sampleAt = [inFloat, srcCh, dstCh](uint32_t f, uint32_t c) noexcept -> float {
    float raw = 0.0f;
    if (dstCh == 1u && srcCh >= 2u) {
      const float l = inFloat[f * srcCh];
      const float r = inFloat[f * srcCh + 1u];
      raw = 0.5f * ((std::isfinite(l) ? l : 0.0f) + (std::isfinite(r) ? r : 0.0f));
    } else {
      raw = (srcCh == 1u) ? inFloat[f] : inFloat[f * srcCh + (c < srcCh ? c : 0u)];
    }
    if (!std::isfinite(raw)) {
      return 0.0f;
    }
    return std::clamp(raw, -1.0f, 1.0f);
  };

  uint8_t* dst = bridge->ioEncodedScratch;
  uint32_t frameOff = 0u;
  while (frameOff < frames) {
    const uint32_t chunkFrames = std::min<uint32_t>(frames - frameOff, maxFramesPerChunk);
    size_t bytePos = 0u;
    for (uint32_t f = 0u; f < chunkFrames; ++f) {
      const uint32_t srcFrame = frameOff + f;
      for (uint32_t c = 0u; c < dstCh; ++c) {
        const float s = sampleAt(srcFrame, c);
        if (isFloat && sampleBits == 32u) {
          std::memcpy(dst + bytePos, &s, sizeof(float));
        } else if (!isFloat && sampleBits == 8u) {
          const long v = std::lround(s * 127.0f) + 128L;
          dst[bytePos] = static_cast<uint8_t>(std::clamp(v, 0L, 255L));
        } else if (!isFloat && sampleBits == 24u) {
          const double scaled =
              std::clamp(static_cast<double>(s) * 8388607.0, -8388608.0, 8388607.0);
          const int32_t i24 = static_cast<int32_t>(std::llround(scaled));
          dst[bytePos + 0u] = static_cast<uint8_t>(i24 & 0xFF);
          dst[bytePos + 1u] = static_cast<uint8_t>((i24 >> 8) & 0xFF);
          dst[bytePos + 2u] = static_cast<uint8_t>((i24 >> 16) & 0xFF);
        } else if (!isFloat && sampleBits == 32u) {
          const double scaled =
              std::clamp(static_cast<double>(s) * 2147483647.0, -2147483648.0, 2147483647.0);
          const int32_t i32 = static_cast<int32_t>(std::llround(scaled));
          std::memcpy(dst + bytePos, &i32, sizeof(int32_t));
        } else {
          const long v = std::lround(s * 32767.0f);
          const int16_t i16 = static_cast<int16_t>(std::clamp(v, -32768L, 32767L));
          std::memcpy(dst + bytePos, &i16, sizeof(int16_t));
        }
        bytePos += sampleBytes;
      }
    }
    rtPushCapturedPcm(bridge->hdr, bridge->ringData, bridge->capBytes, dst,
                      static_cast<uint32_t>(bytePos));
    frameOff += chunkFrames;
  }
}

// CoreAudio's AudioUnitRender on the HAL input bus is documented real-time safe when called
// from the input IOProc, but Apple's AudioToolbox header does not carry [[clang::nonblocking]].
inline OSStatus rtAudioUnitRender(AudioUnit unit, AudioUnitRenderActionFlags* ioActionFlags,
                                  const AudioTimeStamp* inTimeStamp, UInt32 inBusNumber,
                                  UInt32 inNumberFrames,
                                  AudioBufferList* ioData) noexcept DXCA_RT_NONBLOCKING {
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfunction-effects"
#endif
  return AudioUnitRender(unit, ioActionFlags, inTimeStamp, inBusNumber, inNumberFrames, ioData);
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
}

}  // namespace dxca::coreaudio

extern "C" OSStatus dxcaAudioHalInputCallback(
    void* inRefCon, AudioUnitRenderActionFlags* ioActionFlags, const AudioTimeStamp* inTimeStamp,
    UInt32 inBusNumber, UInt32 inNumberFrames,
    AudioBufferList* ioData) noexcept DXCA_RT_NONBLOCKING {
  (void)ioData;
  auto* bridge = static_cast<dxca::coreaudio::AuhalCaptureRtBridge*>(inRefCon);
  if (!bridge || !bridge->audioUnit || !bridge->started || !bridge->ioFloatScratch) {
    return noErr;
  }
  AudioUnit unit = static_cast<AudioUnit>(bridge->audioUnit->load(std::memory_order_acquire));
  if (!unit || !bridge->started->load(std::memory_order_acquire)) {
    return noErr;
  }
  const uint32_t frames =
      inNumberFrames < bridge->ioFloatScratchFrames ? inNumberFrames : bridge->ioFloatScratchFrames;
  if (frames == 0u || bridge->hwChannels == 0u) {
    return noErr;
  }
  AudioBufferList abl{};
  abl.mNumberBuffers = 1u;
  abl.mBuffers[0].mNumberChannels = bridge->hwChannels;
  abl.mBuffers[0].mDataByteSize = frames * bridge->hwChannels * sizeof(float);
  abl.mBuffers[0].mData = bridge->ioFloatScratch;

  if (dxca::coreaudio::rtAudioUnitRender(unit, ioActionFlags, inTimeStamp, inBusNumber, frames,
                                         &abl) == noErr) {
    dxca::coreaudio::rtEncodeAndPushFloat(bridge, bridge->ioFloatScratch, frames,
                                          bridge->hwChannels);
  }
  return noErr;
}
