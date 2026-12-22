// @formal-binding: F-WASAPI-1.1, F-WASAPI-2.1 | lean: DxcaCore.FrontendProtocols, DxcaCore.SpatialAndCoreAudio | tla: WasapiEventRing.tla
#pragma once

#include "dxca/generated/frontend_math.generated.hpp"
#include "dxca/generated/spatial_ca.generated.hpp"
#include "dxca/shared_planes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace dxca::wasapi {

inline constexpr uint64_t kHnsPerSecond = 10000000ULL;

struct WasapiRingTableRow {
  const char* fromState;
  const char* event;
  const char* nextState;
  bool allowed;
  bool resetsCursors;
};

inline constexpr WasapiRingTableRow kWasapiRingTransitions[] = {
#define DXCA_WASAPI_RING_TRANSITION(FromSt, Evt, NextSt, Allow, Resets) \
  {FromSt, Evt, NextSt, Allow, Resets},
#define DXCA_WASAPI_RING_GUARD(ReqPad)
#include "dxca/generated/wasapi_event_ring_table.generated.inc"
#undef DXCA_WASAPI_RING_GUARD
#undef DXCA_WASAPI_RING_TRANSITION
};

inline bool stepWasapiRingLifecycle(bool running,
                                    const char* event,
                                    bool& outNextRunning,
                                    bool& outResetsCursors) noexcept {
  const char* cur = running ? "Running" : "Stopped";
  for (const auto& r : kWasapiRingTransitions) {
    if (std::strcmp(r.fromState, cur) == 0 && std::strcmp(r.event, event) == 0) {
      outNextRunning = (std::strcmp(r.nextState, "Running") == 0);
      outResetsCursors = r.resetsCursors;
      return r.allowed;
    }
  }
  outNextRunning = running;
  outResetsCursors = false;
  return false;
}

inline uint32_t hnsToFrames(int64_t hns, uint32_t sampleRate) noexcept {
  if (hns <= 0 || sampleRate == 0u) {
    return 0u;
  }
  return dxca::generated::frontend_math::hnsToFrames(static_cast<uint64_t>(hns), sampleRate);
}

inline int64_t framesToHns(uint64_t frames, uint32_t sampleRate) noexcept {
  return dxca::generated::frontend_math::framesToHns(frames, sampleRate);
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
    bool nextRun = false;
    bool resets = false;
    (void)stepWasapiRingLifecycle(false, "RewindStream", nextRun, resets);
    if (resets) {
      writeFramePos = 0u;
      writtenFramesTotal = 0u;
      playedFramesTotal = 0u;
      lastPlayFrame = 0u;
      hasStartedSample = false;
    }
  }

  void onStart(uint32_t inStartLifecycleSeq) noexcept {
    bool nextRun = false;
    bool resets = false;
    (void)stepWasapiRingLifecycle(false, "StartStream", nextRun, resets);
    startLifecycleSeq = inStartLifecycleSeq;
    hasStartedSample = false;
  }

  void onStop() noexcept {
    bool nextRun = false;
    bool resets = false;
    (void)stepWasapiRingLifecycle(true, "StopStream", nextRun, resets);
    hasStartedSample = false;
  }

  void observeCursor(uint64_t rawPlayByteOffset,
                     uint32_t notifyEpoch,
                     bool running,
                     bool writeLocked = false) noexcept {
    const auto step = dxca::generated::frontend_math::wasapiObserveCursor(
        bufferFrames, blockAlign, writeFramePos, lastPlayFrame,
        writtenFramesTotal, playedFramesTotal, rawPlayByteOffset,
        notifyEpoch, startLifecycleSeq, running, writeLocked);
    if (!step.updated) {
      return;
    }
    hasStartedSample = true;
    lastPlayFrame = static_cast<uint32_t>(step.nextLastPlayFrame);
    playedFramesTotal = step.nextPlayedTotal;
    writtenFramesTotal = step.nextWrittenTotal;
    writeFramePos = static_cast<uint32_t>(step.nextWriteFramePos);
  }

  uint32_t currentPaddingFrames() const noexcept {
    return computeWasapiPaddingFrames(writtenFramesTotal, playedFramesTotal, bufferFrames);
  }

  uint32_t availableWriteFrames() const noexcept {
    const uint32_t padding = currentPaddingFrames();
    return (bufferFrames > padding) ? (bufferFrames - padding) : 0u;
  }

  void onReleaseWrite(uint32_t framesWritten) noexcept {
    const auto step = dxca::generated::frontend_math::wasapiReleaseWrite(
        bufferFrames, writeFramePos, lastPlayFrame, framesWritten,
        writtenFramesTotal, playedFramesTotal);
    writeFramePos = static_cast<uint32_t>(step.nextWriteFramePos);
    writtenFramesTotal = step.nextWrittenTotal;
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
  auto toMilli = [](float v) noexcept -> uint32_t {
    if (!std::isfinite(v) || v <= 0.0f) return 0u;
    const float c = std::clamp(v, 0.0f, 1.0f);
    return static_cast<uint32_t>(std::lround(c * 1000.0f));
  };
  const uint32_t masterM = toMilli(masterVol);
  const bool hasCh = (channels > 0u && chVols != nullptr);
  uint32_t peakM = 0u;
  uint32_t leftM = 0u;
  uint32_t rightM = 0u;
  if (hasCh) {
    for (uint32_t i = 0u; i < channels; ++i) {
      peakM = std::max(peakM, toMilli(chVols[i]));
    }
    leftM = toMilli(chVols[0]);
    if (channels >= 2u) {
      rightM = toMilli(chVols[1]);
    }
  }
  const auto gp = dxca::generated::spatial_ca::computeWasapiGainPanMilli(
      masterM, peakM, leftM, rightM, hasCh, channels == 1u, muted);
  outGain = static_cast<float>(gp.gainMilli) * 0.001f;
  outPan = static_cast<float>(gp.panMilli) * 0.001f;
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
  if (!std::isfinite(targetRate) || targetRate < 100.0f || targetRate > 200000.0f || baseRate == 0u) {
    return 0.0f;
  }
  const uint64_t rateMilli = static_cast<uint64_t>(std::llround(static_cast<double>(targetRate) * 1000.0));
  const uint32_t ratioMicro = dxca::generated::spatial_ca::computeWasapiPitchRatioMicro(rateMilli, baseRate);
  return static_cast<float>(ratioMicro) * 1.0e-6f;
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
