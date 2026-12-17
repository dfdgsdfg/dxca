#pragma once

#include "dxca/shared_planes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dxca::dsound {

inline constexpr int32_t kDsbVolumeMin = -10000;
inline constexpr int32_t kDsbVolumeMax = 0;
inline constexpr int32_t kDsbPanLeft = -10000;
inline constexpr int32_t kDsbPanRight = 10000;

inline float dsoundVolumeMbToGain(int32_t mb) noexcept {
  if (mb <= kDsbVolumeMin) {
    return 0.0f;
  }
  if (mb >= kDsbVolumeMax) {
    return 1.0f;
  }
  return std::pow(10.0f, static_cast<float>(mb) / 2000.0f);
}

inline float dsoundPanMbToNormalized(int32_t mb) noexcept {
  if (mb == 0) {
    return 0.0f;
  }
  if (mb <= kDsbPanLeft) {
    return -1.0f;
  }
  if (mb >= kDsbPanRight) {
    return 1.0f;
  }
  if (mb < 0) {
    return -std::clamp(1.0f - dsoundVolumeMbToGain(mb), 0.0f, 1.0f);
  }
  return std::clamp(1.0f - dsoundVolumeMbToGain(-mb), 0.0f, 1.0f);
}

inline bool computeCircularLockSlices(uint32_t bufBytes,
                                      uint32_t offset,
                                      uint32_t reqBytes,
                                      bool entireBuffer,
                                      uint32_t* outOff1,
                                      uint32_t* outLen1,
                                      uint32_t* outOff2,
                                      uint32_t* outLen2) noexcept {
  if (bufBytes == 0u || !outOff1 || !outLen1 || !outOff2 || !outLen2) {
    return false;
  }
  if (entireBuffer) {
    *outOff1 = 0u;
    *outLen1 = bufBytes;
    *outOff2 = 0u;
    *outLen2 = 0u;
    return true;
  }
  if (offset >= bufBytes || reqBytes == 0u || reqBytes > bufBytes) {
    return false;
  }
  const uint32_t tail = bufBytes - offset;
  if (reqBytes <= tail) {
    *outOff1 = offset;
    *outLen1 = reqBytes;
    *outOff2 = 0u;
    *outLen2 = 0u;
  } else {
    *outOff1 = offset;
    *outLen1 = tail;
    *outOff2 = 0u;
    *outLen2 = reqBytes - tail;
  }
  return true;
}

inline bool circularOffsetCrossed(uint32_t prevPos,
                                  uint32_t curPos,
                                  uint32_t targetPos,
                                  uint32_t bufBytes) noexcept {
  if (bufBytes == 0u || targetPos >= bufBytes) {
    return false;
  }
  const uint32_t p = prevPos % bufBytes;
  const uint32_t c = curPos % bufBytes;
  if (p == c) {
    return false;
  }
  if (p < c) {
    return targetPos > p && targetPos <= c;
  }
  return targetPos > p || targetPos <= c;
}

inline uint32_t waveFormatToDxcaFormat(uint16_t formatTag,
                                       uint16_t channels,
                                       uint16_t bitsPerSample,
                                       bool isIeeeFloat) noexcept {
  constexpr uint16_t kTagPcm = 1u;
  constexpr uint16_t kTagFloat = 3u;
  constexpr uint16_t kTagExtensible = 0xFFFEu;

  if (formatTag == kTagFloat) {
    isIeeeFloat = true;
  } else if (!isIeeeFloat && formatTag != kTagPcm && formatTag != kTagExtensible) {
    return 0u;
  }

  if (isIeeeFloat) {
    if (bitsPerSample != 32u) {
      return 0u;
    }
    switch (channels) {
      case 1u:
        return DXCA_FMT_MONO_F32;
      case 2u:
        return DXCA_FMT_STEREO_F32;
      case 4u:
        return DXCA_FMT_QUAD_F32;
      case 6u:
        return DXCA_FMT_51CHN_F32;
      case 7u:
        return DXCA_FMT_61CHN_F32;
      case 8u:
        return DXCA_FMT_71CHN_F32;
      default:
        return 0u;
    }
  }

  if (bitsPerSample == 8u) {
    switch (channels) {
      case 1u:
        return DXCA_FMT_MONO8;
      case 2u:
        return DXCA_FMT_STEREO8;
      case 4u:
        return DXCA_FMT_QUAD8;
      case 6u:
        return DXCA_FMT_51CHN8;
      case 7u:
        return DXCA_FMT_61CHN8;
      case 8u:
        return DXCA_FMT_71CHN8;
      default:
        return 0u;
    }
  }
  if (bitsPerSample == 16u) {
    switch (channels) {
      case 1u:
        return DXCA_FMT_MONO16;
      case 2u:
        return DXCA_FMT_STEREO16;
      case 4u:
        return DXCA_FMT_QUAD16;
      case 6u:
        return DXCA_FMT_51CHN16;
      case 7u:
        return DXCA_FMT_61CHN16;
      case 8u:
        return DXCA_FMT_71CHN16;
      default:
        return 0u;
    }
  }
  if (bitsPerSample == 24u) {
    return channels == 1u ? DXCA_FMT_MONO24 : (channels == 2u ? DXCA_FMT_STEREO24 : 0u);
  }
  if (bitsPerSample == 32u) {
    return channels == 1u ? DXCA_FMT_MONO32 : (channels == 2u ? DXCA_FMT_STEREO32 : 0u);
  }
  return 0u;
}

}  // namespace dxca::dsound
