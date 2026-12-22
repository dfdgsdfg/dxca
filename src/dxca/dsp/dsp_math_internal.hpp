#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace dxca::dsp::detail {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kInvSqrt2 = 0.70710678118654752440f;

inline float clampFloat(float v, float lo, float hi) noexcept {
  if (!(v >= lo)) {
    return lo;
  }
  if (v > hi) {
    return hi;
  }
  return v;
}

inline float flushDenormal(float x) noexcept {
  return (!std::isfinite(x) || std::fabs(x) < 1.0e-20f) ? 0.0f : x;
}

inline float sanitizeFloat(float x) noexcept {
  return std::isfinite(x) ? x : 0.0f;
}

inline float softClip(float x) noexcept {
  if (!std::isfinite(x)) {
    return 0.0f;
  }
  const float ax = std::fabs(x);
  if (ax <= 0.95f) {
    return x;
  }
  const float excess = (ax - 0.95f) * 20.0f;
  const float limited = 0.95f + 0.05f * std::tanh(excess);
  return x >= 0.0f ? limited : -limited;
}

inline uint16_t readU16Le(const uint8_t* p) noexcept {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u);
}

inline int16_t readI16Le(const uint8_t* p) noexcept {
  return static_cast<int16_t>(readU16Le(p));
}

inline int32_t readI24Le(const uint8_t* p) noexcept {
  uint32_t u = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
               (static_cast<uint32_t>(p[2]) << 16u);
  if ((u & 0x00800000u) != 0u) {
    u |= 0xFF000000u;
  }
  return static_cast<int32_t>(u);
}

inline int32_t readI32Le(const uint8_t* p) noexcept {
  const uint32_t u = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
                     (static_cast<uint32_t>(p[2]) << 16u) |
                     (static_cast<uint32_t>(p[3]) << 24u);
  return static_cast<int32_t>(u);
}

inline float readF32Le(const uint8_t* p) noexcept {
  float value = 0.0f;
  std::memcpy(&value, p, sizeof(float));
  return sanitizeFloat(value);
}

inline float decodeSample(const uint8_t* ptr, uint32_t sampleBits, bool isFloat) noexcept {
  if (isFloat) {
    return readF32Le(ptr);
  }
  switch (sampleBits) {
    case 8u:
      return (static_cast<float>(ptr[0]) - 128.0f) * (1.0f / 128.0f);
    case 16u:
      return static_cast<float>(readI16Le(ptr)) * (1.0f / 32768.0f);
    case 24u:
      return static_cast<float>(readI24Le(ptr)) * (1.0f / 8388608.0f);
    case 32u:
      return static_cast<float>(readI32Le(ptr)) * (1.0f / 2147483648.0f);
    default:
      return 0.0f;
  }
}

inline void normalizeVec3(float* v, float fbX, float fbY, float fbZ) noexcept {
  const float lenSq = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
  if (lenSq > 1.0e-12f) {
    const float invLen = 1.0f / std::sqrt(lenSq);
    v[0] *= invLen;
    v[1] *= invLen;
    v[2] *= invLen;
    return;
  }
  v[0] = fbX;
  v[1] = fbY;
  v[2] = fbZ;
}

inline void rotateVecByQuat(float qw, float qx, float qy, float qz, float* v) noexcept {
  const float cx1 = qy * v[2] - qz * v[1];
  const float cy1 = qz * v[0] - qx * v[2];
  const float cz1 = qx * v[1] - qy * v[0];
  const float tx = 2.0f * cx1;
  const float ty = 2.0f * cy1;
  const float tz = 2.0f * cz1;
  const float cx2 = qy * tz - qz * ty;
  const float cy2 = qz * tx - qx * tz;
  const float cz2 = qx * ty - qy * tx;
  v[0] += qw * tx + cx2;
  v[1] += qw * ty + cy2;
  v[2] += qw * tz + cz2;
}

inline void computeListenerRight(const float* at, const float* up, float* outRight) noexcept {
  // right = normalize(cross(at, up))
  const float cx = at[1] * up[2] - at[2] * up[1];
  const float cy = at[2] * up[0] - at[0] * up[2];
  const float cz = at[0] * up[1] - at[1] * up[0];
  const float lenSq = cx * cx + cy * cy + cz * cz;
  if (lenSq > 1.0e-12f) {
    const float invLen = 1.0f / std::sqrt(lenSq);
    outRight[0] = cx * invLen;
    outRight[1] = cy * invLen;
    outRight[2] = cz * invLen;
    return;
  }
  outRight[0] = 1.0f;
  outRight[1] = 0.0f;
  outRight[2] = 0.0f;
}

}  // namespace dxca::dsp::detail
