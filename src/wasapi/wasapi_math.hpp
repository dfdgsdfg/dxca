// @formal-binding: F-WASAPI-1.1 | lean: DxcaCore.FrontendProtocols | tla: WasapiEventRing.tla
#pragma once

#include "dxca/generated/frontend_math.generated.hpp"
#include "dxca/shared_planes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace dxca::wasapi {

inline constexpr uint64_t kHnsPerSecond = 10000000ULL;

inline uint32_t hnsToFrames(int64_t hns, uint32_t sampleRate) noexcept {
  if (hns <= 0 || sampleRate == 0u) {
    return 0u;
  }
  const uint64_t uHns = static_cast<uint64_t>(hns);
  const uint64_t wholeSec = uHns / kHnsPerSecond;
  const uint64_t remHns = uHns % kHnsPerSecond;
  if (wholeSec > (std::numeric_limits<uint64_t>::max() / sampleRate)) {
    return std::numeric_limits<uint32_t>::max();
  }
  const uint64_t wholeFrames = wholeSec * sampleRate;
  const uint64_t remFrames =
      (remHns * sampleRate + (kHnsPerSecond - 1ULL)) / kHnsPerSecond;
  if (wholeFrames > std::numeric_limits<uint64_t>::max() - remFrames) {
    return std::numeric_limits<uint32_t>::max();
  }
  const uint64_t total = wholeFrames + remFrames;
  if (total > std::numeric_limits<uint32_t>::max()) {
    return std::numeric_limits<uint32_t>::max();
  }
  return static_cast<uint32_t>(total);
}

inline int64_t framesToHns(uint64_t frames, uint32_t sampleRate) noexcept {
  if (frames == 0u || sampleRate == 0u) {
    return 0;
  }
  const uint64_t wholeSec = frames / sampleRate;
  const uint64_t remFrames = frames % sampleRate;
  const uint64_t i64Max = static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
  if (wholeSec > i64Max / kHnsPerSecond) {
    return std::numeric_limits<int64_t>::max();
  }
  const uint64_t wholeHns = wholeSec * kHnsPerSecond;
  const uint64_t remHns = (remFrames * kHnsPerSecond) / sampleRate;
  if (wholeHns > i64Max - remHns) {
    return std::numeric_limits<int64_t>::max();
  }
  return static_cast<int64_t>(wholeHns + remHns);
}

inline uint32_t computeWasapiPaddingFrames(uint64_t writtenFramesTotal,
                                           uint64_t playedFramesTotal,
                                           uint32_t bufferFrames) noexcept {
  return dxca::generated::frontend_math::computeWasapiPaddingFrames(writtenFramesTotal,
                                                                    playedFramesTotal,
                                                                    bufferFrames);
}

inline uint64_t computeWasapiClockPosition(uint64_t playedFramesTotal,
                                           uint32_t blockAlign) noexcept {
  return playedFramesTotal * static_cast<uint64_t>(blockAlign);
}

struct WasapiRingTracker {
  uint32_t bufferFrames = 0u;
  uint32_t blockAlign = 0u;
  uint32_t sampleRate = 0u;
  uint32_t writeFramePos = 0u;
  uint64_t writtenFramesTotal = 0u;
  uint64_t playedFramesTotal = 0u;
  uint32_t lastPlayFrame = 0u;
  uint32_t startLifecycleSeq = 0u;
  bool hasStartedSample = false;

  void reset(uint32_t inBufferFrames, uint32_t inBlockAlign, uint32_t inSampleRate) noexcept {
    bufferFrames = inBufferFrames;
    blockAlign = inBlockAlign;
    sampleRate = inSampleRate;
    writeFramePos = 0u;
    writtenFramesTotal = 0u;
    playedFramesTotal = 0u;
    lastPlayFrame = 0u;
    startLifecycleSeq = 0u;
    hasStartedSample = false;
  }

  void rewind() noexcept {
    writeFramePos = 0u;
    writtenFramesTotal = 0u;
    playedFramesTotal = 0u;
    lastPlayFrame = 0u;
    hasStartedSample = false;
  }

  void onStart(uint32_t inStartLifecycleSeq) noexcept {
    startLifecycleSeq = inStartLifecycleSeq;
    hasStartedSample = false;
  }

  void onStop() noexcept {
    hasStartedSample = false;
  }

  void observeCursor(uint64_t rawPlayByteOffset,
                     uint32_t notifyEpoch,
                     bool running,
                     bool writeLocked = false) noexcept {
    if (!running || bufferFrames == 0u || blockAlign == 0u) {
      return;
    }
    if (notifyEpoch < startLifecycleSeq) {
      return;
    }
    const uint32_t curPlayFrame =
        static_cast<uint32_t>((rawPlayByteOffset / blockAlign) % bufferFrames);
    hasStartedSample = true;
    uint32_t delta = 0u;
    if (curPlayFrame >= lastPlayFrame) {
      delta = curPlayFrame - lastPlayFrame;
    } else {
      delta = (bufferFrames - lastPlayFrame) + curPlayFrame;
    }
    lastPlayFrame = curPlayFrame;
    playedFramesTotal += delta;
    if (!writeLocked && playedFramesTotal > writtenFramesTotal) {
      writtenFramesTotal = playedFramesTotal;
      writeFramePos = curPlayFrame;
    }
  }

  uint32_t currentPaddingFrames() const noexcept {
    return computeWasapiPaddingFrames(writtenFramesTotal, playedFramesTotal, bufferFrames);
  }

  uint32_t availableWriteFrames() const noexcept {
    const uint32_t padding = currentPaddingFrames();
    return (bufferFrames > padding) ? (bufferFrames - padding) : 0u;
  }

  void onReleaseWrite(uint32_t framesWritten) noexcept {
    if (bufferFrames == 0u) {
      return;
    }
    if (playedFramesTotal > writtenFramesTotal) {
      // Re-anchor writeFramePos to lastPlayFrame so writeFramePos == writtenFramesTotal % bufferFrames
      // is preserved after a lock-time underrun.
      const uint32_t eff = std::min<uint32_t>(framesWritten, bufferFrames);
      writtenFramesTotal = playedFramesTotal + eff;
      writeFramePos = (lastPlayFrame + eff) % bufferFrames;
      return;
    }
    if (framesWritten == 0u) {
      return;
    }
    const uint32_t eff = std::min<uint32_t>(framesWritten, availableWriteFrames());
    if (eff == 0u) {
      return;
    }
    writeFramePos = (writeFramePos + eff) % bufferFrames;
    writtenFramesTotal += eff;
  }

  uint64_t clockFrequencyBytesPerSec() const noexcept {
    return static_cast<uint64_t>(sampleRate) * static_cast<uint64_t>(blockAlign);
  }

  uint64_t clockPositionBytes() const noexcept {
    return computeWasapiClockPosition(playedFramesTotal, blockAlign);
  }
};

inline void computeStereoGainPan(const float* chVols,
                                   uint32_t channels,
                                   float masterVol,
                                   bool muted,
                                   float& outGain,
                                   float& outPan) noexcept {
  const float m = std::clamp(masterVol, 0.0f, 1.0f);
  if (muted) {
    outGain = 0.0f;
    outPan = 0.0f;
    return;
  }
  if (channels == 0u || !chVols) {
    outGain = m;
    outPan = 0.0f;
    return;
  }
  float peak = 0.0f;
  for (uint32_t i = 0u; i < channels; ++i) {
    peak = std::max(peak, std::clamp(chVols[i], 0.0f, 1.0f));
  }
  outGain = m * peak;
  if (channels == 1u) {
    outPan = 0.0f;
    return;
  }
  const float l = std::clamp(chVols[0], 0.0f, 1.0f);
  const float r = std::clamp(chVols[1], 0.0f, 1.0f);
  const float lrMax = std::max(l, r);
  if (lrMax <= 1.0e-6f) {
    outPan = 0.0f;
  } else {
    outPan = std::clamp((r - l) / lrMax, -1.0f, 1.0f);
  }
}

inline constexpr float kEndpointMinDb = -65.25f;
inline constexpr float kEndpointMaxDb = 0.0f;
inline constexpr float kEndpointStepDb = 1.0f;
inline constexpr uint32_t kEndpointStepCount = 65u;
inline constexpr uint32_t kAudClntStreamFlagsLoopback = 0x00020000u;

inline float scalarToDb(float scalar) noexcept {
  const float s = std::clamp(scalar, 0.0f, 1.0f);
  if (s <= 0.0f) {
    return kEndpointMinDb;
  }
  if (s >= 1.0f) {
    return kEndpointMaxDb;
  }
  return kEndpointMinDb * (1.0f - std::pow(s, 0.25f));
}

inline float dbToScalar(float db) noexcept {
  const float clamped = std::clamp(db, kEndpointMinDb, kEndpointMaxDb);
  if (clamped <= kEndpointMinDb) {
    return 0.0f;
  }
  if (clamped >= kEndpointMaxDb) {
    return 1.0f;
  }
  const float t = std::clamp(1.0f - (clamped / kEndpointMinDb), 0.0f, 1.0f);
  return std::clamp(t * t * t * t, 0.0f, 1.0f);
}

inline float volumeStepToScalar(uint32_t step, uint32_t stepCount) noexcept {
  if (stepCount <= 1u) {
    return 1.0f;
  }
  const uint32_t clamped = std::min(step, stepCount - 1u);
  return static_cast<float>(clamped) / static_cast<float>(stepCount - 1u);
}

inline uint32_t scalarToVolumeStep(float scalar, uint32_t stepCount) noexcept {
  if (stepCount <= 1u) {
    return 0u;
  }
  const float s = std::clamp(scalar, 0.0f, 1.0f);
  const long idx = std::lround(s * static_cast<float>(stepCount - 1u));
  return static_cast<uint32_t>(std::clamp<long>(idx, 0L, static_cast<long>(stepCount - 1u)));
}

inline bool isValidLoopbackRequest(bool isRenderEndpoint, uint32_t streamFlags) noexcept {
  return isRenderEndpoint && (streamFlags & kAudClntStreamFlagsLoopback) != 0u;
}

inline float computeSampleRatePitchRatio(float targetRate, uint32_t baseRate) noexcept {
  if (targetRate < 100.0f || targetRate > 200000.0f || baseRate == 0u) {
    return 0.0f;
  }
  return std::clamp(targetRate / static_cast<float>(baseRate), 0.0625f, 16.0f);
}

inline void spatialObjectTypeToPosition(uint32_t objTypeMask,
                                        float& outX,
                                        float& outY,
                                        float& outZ) noexcept {
  // AudioObjectType bit masks mapped to canonical right-handed OpenAL/WASAPI speaker directions.
  switch (objTypeMask) {
    case 0x2u:     // FrontLeft
      outX = -0.7071f; outY = 0.0f; outZ = -0.7071f; return;
    case 0x4u:     // FrontRight
      outX = 0.7071f; outY = 0.0f; outZ = -0.7071f; return;
    case 0x8u:     // FrontCenter
    case 0x10u:    // LowFrequency
      outX = 0.0f; outY = 0.0f; outZ = -1.0f; return;
    case 0x20u:    // SideLeft
      outX = -1.0f; outY = 0.0f; outZ = 0.0f; return;
    case 0x40u:    // SideRight
      outX = 1.0f; outY = 0.0f; outZ = 0.0f; return;
    case 0x80u:    // BackLeft
      outX = -0.7071f; outY = 0.0f; outZ = 0.7071f; return;
    case 0x100u:   // BackRight
      outX = 0.7071f; outY = 0.0f; outZ = 0.7071f; return;
    case 0x200u:   // TopFrontLeft
      outX = -0.577f; outY = 0.577f; outZ = -0.577f; return;
    case 0x400u:   // TopFrontRight
      outX = 0.577f; outY = 0.577f; outZ = -0.577f; return;
    case 0x800u:   // TopBackLeft
      outX = -0.577f; outY = 0.577f; outZ = 0.577f; return;
    case 0x1000u:  // TopBackRight
      outX = 0.577f; outY = 0.577f; outZ = 0.577f; return;
    case 0x20000u: // BackCenter
      outX = 0.0f; outY = 0.0f; outZ = 1.0f; return;
    default:
      outX = 0.0f; outY = 0.0f; outZ = -1.0f; return;
  }
}

}  // namespace dxca::wasapi
