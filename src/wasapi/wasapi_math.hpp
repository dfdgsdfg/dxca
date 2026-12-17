#pragma once

#include "dxca/shared_planes.h"

#include <algorithm>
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
  if (bufferFrames == 0u || writtenFramesTotal <= playedFramesTotal) {
    return 0u;
  }
  const uint64_t diff = writtenFramesTotal - playedFramesTotal;
  return static_cast<uint32_t>(
      std::min<uint64_t>(diff, static_cast<uint64_t>(bufferFrames)));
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

  void observeCursor(uint64_t rawPlayByteOffset, uint32_t notifyEpoch, bool running) noexcept {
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
    if (playedFramesTotal > writtenFramesTotal) {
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
    if (bufferFrames == 0u || framesWritten == 0u) {
      return;
    }
    writeFramePos = (writeFramePos + framesWritten) % bufferFrames;
    writtenFramesTotal += framesWritten;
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

}  // namespace dxca::wasapi
