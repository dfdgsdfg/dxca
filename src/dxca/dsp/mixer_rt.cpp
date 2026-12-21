// @formal-binding: F-BACK-1.4, F-BACK-1.5, F-BACK-2.1, F-BACK-2.2 | lean: DxcaCore.RtRings, DxcaCore.OpenAlAndDspBounds, DxcaCore.GraphAndHrir, DxcaCore.EfxSchema, DxcaCore.SpatialAndCoreAudio
#include "dxca/dsp/mixer_rt.hpp"
#include "dxca/generated/pcm_format.generated.hpp"
#include "dxca/generated/spatial_ca.generated.hpp"
#include "dxca/id_space.h"
#include "dxca/protocol/efx_ir.hpp"
#include "dxca/protocol/wire_validate.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dxca::dsp {

namespace {

inline bool isEaxAuxSlotId(uint32_t slotId) noexcept {
  return (slotId >= DXCA_OPENAL_EAX_AUX_SLOT_BASE &&
          slotId < DXCA_OPENAL_EAX_AUX_SLOT_BASE + DXCA_OPENAL_EAX_AUX_SLOT_COUNT) ||
         (slotId >= DXCA_DSOUND_EAX_AUX_SLOT_BASE &&
          slotId < DXCA_DSOUND_EAX_AUX_SLOT_BASE + DXCA_DSOUND_EAX_AUX_SLOT_COUNT);
}

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kInvSqrt2 = 0.70710678118654752440f;

float clampFloat(float v, float lo, float hi) noexcept {
  if (!(v >= lo)) {
    return lo;
  }
  if (v > hi) {
    return hi;
  }
  return v;
}

float flushDenormal(float x) noexcept {
  return (!std::isfinite(x) || std::fabs(x) < 1.0e-20f) ? 0.0f : x;
}

float sanitizeFloat(float x) noexcept {
  return std::isfinite(x) ? x : 0.0f;
}

float softClip(float x) noexcept {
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

uint16_t readU16Le(const uint8_t* p) noexcept {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u);
}

int16_t readI16Le(const uint8_t* p) noexcept {
  return static_cast<int16_t>(readU16Le(p));
}

int32_t readI24Le(const uint8_t* p) noexcept {
  uint32_t u = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
               (static_cast<uint32_t>(p[2]) << 16u);
  if ((u & 0x00800000u) != 0u) {
    u |= 0xFF000000u;
  }
  return static_cast<int32_t>(u);
}

int32_t readI32Le(const uint8_t* p) noexcept {
  const uint32_t u = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
                     (static_cast<uint32_t>(p[2]) << 16u) |
                     (static_cast<uint32_t>(p[3]) << 24u);
  return static_cast<int32_t>(u);
}

float readF32Le(const uint8_t* p) noexcept {
  float value = 0.0f;
  std::memcpy(&value, p, sizeof(float));
  return sanitizeFloat(value);
}

float decodeSample(const uint8_t* ptr, uint32_t sampleBits, bool isFloat) noexcept {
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

using FormatSpec = dxca::generated::PcmFormatEntry;

FormatSpec inspectFormat(uint32_t format) noexcept {
  return dxca::generated::lookupPcmFormat(format);
}

void normalizeVec3(float* v, float fbX, float fbY, float fbZ) noexcept {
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

void rotateVecByQuat(float qw, float qx, float qy, float qz, float* v) noexcept {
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

void computeListenerRight(const float* at, const float* up, float* outRight) noexcept {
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

void atomicPublishCursor(DxcaSharedCursorSlot* slot,
                         uint64_t epoch,
                         uint64_t playBytes,
                         uint64_t writeSafeBytes,
                         uint32_t processed,
                         uint32_t voiceState,
                         uint32_t lifecycleSeq,
                         uint32_t underruns) noexcept {
  __atomic_store_n(&slot->playByteOffset, playBytes, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->writeSafeByteOffset, writeSafeBytes, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->buffersProcessed, processed, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->voiceState, voiceState, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->underrunCount, underruns, __ATOMIC_RELAXED);
  __atomic_store_n(&slot->notifyEpoch, lifecycleSeq, __ATOMIC_RELEASE);
  __atomic_store_n(&slot->completedRenderEpoch, epoch, __ATOMIC_RELEASE);
}

float processAllPass(float* buf, uint32_t len, uint32_t& idx, float g, float input) noexcept {
  const float delayed = buf[idx];
  const float v = flushDenormal(input + g * delayed);
  buf[idx] = v;
  idx = (idx + 1u) % len;
  return flushDenormal(delayed - g * v);
}

void stepBiquadStereo(BiquadFilter& flt, float& xL, float& xR) noexcept {
  if (!flt.active) {
    return;
  }
  const float inL = xL;
  const float outL = flt.b0 * inL + flt.z1L;
  flt.z1L = flushDenormal(flt.b1 * inL - flt.a1 * outL + flt.z2L);
  flt.z2L = flushDenormal(flt.b2 * inL - flt.a2 * outL);
  xL = outL;

  const float inR = xR;
  const float outR = flt.b0 * inR + flt.z1R;
  flt.z1R = flushDenormal(flt.b1 * inR - flt.a1 * outR + flt.z2R);
  flt.z2R = flushDenormal(flt.b2 * inR - flt.a2 * outR);
  xR = outR;
}

void configurePeakEq(BiquadFilter& flt, float fc, float q, float gainLin, float sr) noexcept {
  const float g = clampFloat(gainLin, 0.05f, 8.0f);
  if (std::fabs(g - 1.0f) < 0.005f) {
    flt.active = false;
    return;
  }
  const float A = std::sqrt(g);
  const float w0 = 2.0f * kPi * clampFloat(fc, 40.0f, sr * 0.42f) / sr;
  const float cosW0 = std::cos(w0);
  const float sinW0 = std::sin(w0);
  const float alpha = sinW0 / (2.0f * clampFloat(q, 0.25f, 18.0f));
  const float a0Inv = 1.0f / (1.0f + alpha / A);
  flt.active = true;
  flt.b0 = (1.0f + alpha * A) * a0Inv;
  flt.b1 = (-2.0f * cosW0) * a0Inv;
  flt.b2 = (1.0f - alpha * A) * a0Inv;
  flt.a1 = flt.b1;
  flt.a2 = (1.0f - alpha / A) * a0Inv;
}

void configureShelfEq(BiquadFilter& flt, bool highShelf, float fc, float gainLin, float sr) noexcept {
  const float g = clampFloat(gainLin, 0.05f, 8.0f);
  if (std::fabs(g - 1.0f) < 0.005f) {
    flt.active = false;
    return;
  }
  const float A = std::sqrt(g);
  const float w0 = 2.0f * kPi * clampFloat(fc, 40.0f, sr * 0.42f) / sr;
  const float cosW0 = std::cos(w0);
  const float sinW0 = std::sin(w0);
  const float beta = std::sqrt(A) / kInvSqrt2;
  const float ap1 = A + 1.0f;
  const float am1 = A - 1.0f;
  if (!highShelf) {
    const float a0Inv = 1.0f / (ap1 + am1 * cosW0 + beta * sinW0);
    flt.b0 = A * (ap1 - am1 * cosW0 + beta * sinW0) * a0Inv;
    flt.b1 = 2.0f * A * (am1 - ap1 * cosW0) * a0Inv;
    flt.b2 = A * (ap1 - am1 * cosW0 - beta * sinW0) * a0Inv;
    flt.a1 = -2.0f * (am1 + ap1 * cosW0) * a0Inv;
    flt.a2 = (ap1 + am1 * cosW0 - beta * sinW0) * a0Inv;
  } else {
    const float a0Inv = 1.0f / (ap1 - am1 * cosW0 + beta * sinW0);
    flt.b0 = A * (ap1 + am1 * cosW0 + beta * sinW0) * a0Inv;
    flt.b1 = -2.0f * A * (am1 + ap1 * cosW0) * a0Inv;
    flt.b2 = A * (ap1 + am1 * cosW0 - beta * sinW0) * a0Inv;
    flt.a1 = 2.0f * (am1 - ap1 * cosW0) * a0Inv;
    flt.a2 = (ap1 - am1 * cosW0 - beta * sinW0) * a0Inv;
  }
  flt.active = true;
}

float readDelayLinear(const float* buf, uint32_t mask, uint32_t writeIdx, float delaySamples) noexcept {
  const float clamped = clampFloat(delaySamples, 1.0f, static_cast<float>(mask - 1u));
  const uint32_t d0 = static_cast<uint32_t>(clamped);
  const float frac = clamped - static_cast<float>(d0);
  const float s0 = buf[(writeIdx - d0) & mask];
  const float s1 = buf[(writeIdx - d0 - 1u) & mask];
  return s0 + (s1 - s0) * frac;
}

}  // namespace

bool computeDecodedLayout(uint32_t format,
                          uint32_t byteLength,
                          uint32_t* outChannels,
                          uint32_t* outFrames,
                          uint32_t* outBytesPerFrame) noexcept {
  const FormatSpec spec = inspectFormat(format);
  const auto layout = dxca::generated::wire::computeDecodedLayout(
      spec.valid, spec.inChannels, spec.outChannels, spec.sampleBits, byteLength);
  if (!layout.valid) {
    return false;
  }
  if (outChannels) {
    *outChannels = static_cast<uint32_t>(layout.outChannels);
  }
  if (outFrames) {
    *outFrames = static_cast<uint32_t>(layout.frames);
  }
  if (outBytesPerFrame) {
    *outBytesPerFrame = static_cast<uint32_t>(layout.inBytesPerFrame);
  }
  return true;
}

bool decodePcmToFloat(const void* srcBytes,
                      uint32_t byteLength,
                      uint32_t format,
                      float* outFloat,
                      uint32_t outFloatCap) noexcept {
  if (!srcBytes || !outFloat || byteLength == 0u) {
    return false;
  }
  const FormatSpec spec = inspectFormat(format);
  if (!spec.valid) {
    return false;
  }
  const uint32_t bps = spec.sampleBits / 8u;
  const uint32_t inBpf = spec.inChannels * bps;
  const uint32_t frames = byteLength / inBpf;
  if (outFloatCap < frames * spec.outChannels) {
    return false;
  }
  const auto* src = static_cast<const uint8_t*>(srcBytes);

  if (spec.inChannels == 1u) {
    for (uint32_t f = 0u; f < frames; ++f) {
      outFloat[f] = decodeSample(src + f * inBpf, spec.sampleBits, spec.isFloat);
    }
    return true;
  }

  if (spec.inChannels == 2u) {
    const bool isRear = (format == DXCA_FMT_REAR8 || format == DXCA_FMT_REAR16 ||
                         format == DXCA_FMT_REAR_F32);
    const float scale = isRear ? kInvSqrt2 : 1.0f;
    for (uint32_t f = 0u; f < frames; ++f) {
      const uint8_t* p = src + f * inBpf;
      outFloat[f * 2u] = decodeSample(p, spec.sampleBits, spec.isFloat) * scale;
      outFloat[f * 2u + 1u] = decodeSample(p + bps, spec.sampleBits, spec.isFloat) * scale;
    }
    return true;
  }

  // ITU-R BS.775 multichannel downmix using Lean-proven peak-safe weights (sum <= 1e9 nano).
  const auto dw = dxca::generated::spatial_ca::lookupDownmixWeights(spec.inChannels);
  const float wFront = static_cast<float>(dw.frontNano) * 1.0e-9f;
  const float wCenter = static_cast<float>(dw.centerNano) * 1.0e-9f;
  const float wLfe = static_cast<float>(dw.lfeNano) * 1.0e-9f;
  const float wRear = static_cast<float>(dw.rearNano) * 1.0e-9f;
  const float wSide = static_cast<float>(dw.sideNano) * 1.0e-9f;
  const float wBackCenter = static_cast<float>(dw.backCenterNano) * 1.0e-9f;
  for (uint32_t f = 0u; f < frames; ++f) {
    const uint8_t* p = src + f * inBpf;
    float ch[8] = {};
    for (uint32_t c = 0u; c < spec.inChannels; ++c) {
      ch[c] = decodeSample(p + c * bps, spec.sampleBits, spec.isFloat);
    }
    float outL = 0.0f;
    float outR = 0.0f;
    if (spec.inChannels == 4u) {
      // Quad: FL, FR, RL, RR
      outL = wFront * ch[0] + wRear * ch[2];
      outR = wFront * ch[1] + wRear * ch[3];
    } else if (spec.inChannels == 6u) {
      // 5.1: FL, FR, C, LFE, RL, RR
      const float shared = wCenter * ch[2] + wLfe * ch[3];
      outL = wFront * ch[0] + shared + wRear * ch[4];
      outR = wFront * ch[1] + shared + wRear * ch[5];
    } else if (spec.inChannels == 7u) {
      // 6.1: FL, FR, C, LFE, BC, SL, SR
      const float shared = wCenter * ch[2] + wLfe * ch[3] + wBackCenter * ch[4];
      outL = wFront * ch[0] + shared + wSide * ch[5];
      outR = wFront * ch[1] + shared + wSide * ch[6];
    } else {
      // 7.1: FL, FR, C, LFE, RL, RR, SL, SR
      const float shared = wCenter * ch[2] + wLfe * ch[3];
      outL = wFront * ch[0] + shared + wRear * ch[4] + wSide * ch[6];
      outR = wFront * ch[1] + shared + wRear * ch[5] + wSide * ch[7];
    }
    outFloat[f * 2u] = clampFloat(outL, -1.0f, 1.0f);
    outFloat[f * 2u + 1u] = clampFloat(outR, -1.0f, 1.0f);
  }
  return true;
}

void BiquadFilter::resetState() noexcept {
  z1L = 0.0f;
  z2L = 0.0f;
  z1R = 0.0f;
  z2R = 0.0f;
}

void BiquadFilter::configure(uint32_t filterType,
                             float gain,
                             float gainHf,
                             float gainLf,
                             float sampleRate) noexcept {
  const float g = clampFloat(gain, 0.0f, 1.0f);
  const float ghf = clampFloat(gainHf, 0.001f, 1.0f);
  const float glf = clampFloat(gainLf, 0.001f, 1.0f);
  const float sr = (std::isfinite(sampleRate) && sampleRate >= 8000.0f) ? sampleRate : 48000.0f;

  if (filterType == DXCA_EFX_FILTER_NULL ||
      (filterType == DXCA_EFX_FILTER_LOWPASS && g >= 0.999f && ghf >= 0.999f && glf >= 0.999f) ||
      (filterType == DXCA_EFX_FILTER_HIGHPASS && g >= 0.999f && glf >= 0.999f && ghf >= 0.999f) ||
      (filterType == DXCA_EFX_FILTER_LOWPASS_1P && g >= 0.999f && ghf >= 0.999f) ||
      (filterType == DXCA_EFX_FILTER_HIGHPASS_1P && g >= 0.999f && glf >= 0.999f)) {
    active = false;
    b0 = 1.0f;
    b1 = 0.0f;
    b2 = 0.0f;
    a1 = 0.0f;
    a2 = 0.0f;
    return;
  }

  active = true;
  if ((filterType == DXCA_EFX_FILTER_LOWPASS && ghf >= 0.999f && glf >= 0.999f) ||
      (filterType == DXCA_EFX_FILTER_LOWPASS_1P && ghf >= 0.999f)) {
    b0 = g;
    b1 = 0.0f;
    b2 = 0.0f;
    a1 = 0.0f;
    a2 = 0.0f;
    return;
  }
  if ((filterType == DXCA_EFX_FILTER_HIGHPASS && glf >= 0.999f && ghf >= 0.999f) ||
      (filterType == DXCA_EFX_FILTER_HIGHPASS_1P && glf >= 0.999f)) {
    b0 = g;
    b1 = 0.0f;
    b2 = 0.0f;
    a1 = 0.0f;
    a2 = 0.0f;
    return;
  }

  // Exact 1-pole (-6 dB/oct) filters for XAudio2 LowPassOnePole / HighPassOnePole.
  if (filterType == DXCA_EFX_FILTER_LOWPASS_1P) {
    const float fc = clampFloat(250.0f + 14000.0f * (ghf * ghf), 150.0f, sr * 0.42f);
    const float a = std::exp(-2.0f * kPi * (fc / sr));
    b0 = g * (1.0f - a);
    b1 = 0.0f;
    b2 = 0.0f;
    a1 = -a;
    a2 = 0.0f;
    return;
  }
  if (filterType == DXCA_EFX_FILTER_HIGHPASS_1P) {
    const float fc = clampFloat(180.0f + 6000.0f * (1.0f - glf), 80.0f, sr * 0.42f);
    const float a = std::exp(-2.0f * kPi * (fc / sr));
    const float half = g * 0.5f * (1.0f + a);
    b0 = half;
    b1 = -half;
    b2 = 0.0f;
    a1 = -a;
    a2 = 0.0f;
    return;
  }

  float fc = 2400.0f;
  float q = kInvSqrt2;
  if (filterType == DXCA_EFX_FILTER_LOWPASS) {
    fc = clampFloat(250.0f + 14000.0f * (ghf * ghf), 150.0f, sr * 0.42f);
    if (glf < 0.999f) {
      q = clampFloat(0.5f / clampFloat(glf, 0.0625f, 0.999f), 0.5f, 8.0f);
    }
  } else if (filterType == DXCA_EFX_FILTER_HIGHPASS) {
    fc = clampFloat(180.0f + 6000.0f * (1.0f - glf), 80.0f, sr * 0.42f);
    if (ghf < 0.999f) {
      q = clampFloat(0.5f / clampFloat(ghf, 0.0625f, 0.999f), 0.5f, 8.0f);
    }
  } else if (filterType == DXCA_EFX_FILTER_BANDPASS) {
    fc = clampFloat(800.0f + 1600.0f * (1.0f - glf + ghf) * 0.5f, 200.0f, sr * 0.35f);
    q = clampFloat(1.2f / clampFloat(ghf + glf, 0.25f, 2.0f), 0.5f, 4.0f);
  } else if (filterType == DXCA_EFX_FILTER_NOTCH) {
    fc = clampFloat(250.0f + 14000.0f * (ghf * ghf), 150.0f, sr * 0.42f);
    q = clampFloat(0.5f / clampFloat(glf, 0.0625f, 0.999f), 0.5f, 8.0f);
  }

  const float w0 = 2.0f * kPi * (fc / sr);
  const float cosW0 = std::cos(w0);
  const float sinW0 = std::sin(w0);
  const float alpha = sinW0 / (2.0f * q);
  const float a0Inv = 1.0f / (1.0f + alpha);

  if (filterType == DXCA_EFX_FILTER_LOWPASS) {
    const float oneMinusCos = 1.0f - cosW0;
    b0 = g * (oneMinusCos * 0.5f) * a0Inv;
    b1 = g * oneMinusCos * a0Inv;
    b2 = b0;
  } else if (filterType == DXCA_EFX_FILTER_HIGHPASS) {
    const float onePlusCos = 1.0f + cosW0;
    b0 = g * (onePlusCos * 0.5f) * a0Inv;
    b1 = -g * onePlusCos * a0Inv;
    b2 = b0;
  } else if (filterType == DXCA_EFX_FILTER_NOTCH) {
    b0 = g * a0Inv;
    b1 = (-2.0f * g * cosW0) * a0Inv;
    b2 = b0;
  } else {
    b0 = g * alpha * a0Inv;
    b1 = 0.0f;
    b2 = -b0;
  }
  a1 = (-2.0f * cosW0) * a0Inv;
  a2 = (1.0f - alpha) * a0Inv;
}

void FdnReverbState::reset() noexcept {
  preDelayL.fill(0.0f);
  preDelayR.fill(0.0f);
  ap1L.fill(0.0f);
  ap2L.fill(0.0f);
  ap3R.fill(0.0f);
  ap4R.fill(0.0f);
  line0.fill(0.0f);
  line1.fill(0.0f);
  line2.fill(0.0f);
  line3.fill(0.0f);
  dampState.fill(0.0f);
  hfLpL = 0.0f;
  hfLpR = 0.0f;
  preDelayIdx = 0u;
  ap1Idx = 0u;
  ap2Idx = 0u;
  ap3Idx = 0u;
  ap4Idx = 0u;
  lineIdx.fill(0u);
}

void FdnReverbState::processBlock(const float* inStereo,
                                  float* outStereo,
                                  uint32_t frameCount,
                                  uint32_t sampleRate,
                                  const DxcaCmdEfxEffectPayload& effect,
                                  float slotGain) noexcept {
  const auto ir = dxca::efx_ir::unpackReverbPayload(effect);
  const uint32_t slotMilli = static_cast<uint32_t>(
      std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(slotGain, 1000.0, 0)));
  const uint32_t effGainMilli = dxca::efx_ir::computeFdnEffGainMilli(
      static_cast<uint32_t>(ir.gainMilli), slotMilli);
  const float effGain = static_cast<float>(effGainMilli) * 0.001f;
  if (effGain <= 1.0e-5f || sampleRate == 0u) {
    return;
  }

  const float sr = static_cast<float>(sampleRate);
  const float decayTime = static_cast<float>(ir.decayTimeMs) * 0.001f;
  const float decayHfRatio = static_cast<float>(ir.decayHfRatioMilli) * 0.001f;
  const float diffusion = static_cast<float>(ir.diffusionMilli) * 0.001f;
  const float gainHf = static_cast<float>(ir.gainHfMilli) * 0.001f;
  const float gainLf = static_cast<float>(ir.gainLfMilli) * 0.001f;
  const float airAbs = static_cast<float>(ir.airAbsMilli) * 0.001f;
  const float srScale = 48000.0f / std::max(sr, 8000.0f);
  const float baseHfAlpha = clampFloat(1.0f - gainHf * airAbs, 0.0f, 0.92f);
  const float hfAlpha = (baseHfAlpha > 1.0e-4f) ? std::pow(baseHfAlpha, srScale) : 0.0f;
  const float apCoeff = 0.35f + 0.35f * diffusion;
  const float lfScale = 0.5f + 0.5f * clampFloat(gainLf, 0.0f, 1.0f);
  const float lateGain =
      clampFloat(static_cast<float>(ir.lateGainMilli) * 0.001f, 0.0f, 4.0f) * effGain * lfScale * 0.45f;
  const float earlyGain =
      clampFloat(static_cast<float>(ir.reflGainMilli) * 0.001f, 0.0f, 3.0f) * effGain * lfScale * 0.30f;

  const uint32_t delaySamples = dxca::efx_ir::computeFdnPreDelaySamples(
      static_cast<uint32_t>(ir.reflDelayUs), static_cast<uint32_t>(ir.lateDelayUs), sampleRate,
      kPreDelayLen);

  uint32_t effLens[4] = {};
  float g[4] = {};
  for (uint32_t i = 0u; i < 4u; ++i) {
    const uint32_t len = dxca::efx_ir::computeFdnLineLen(
        kDelayLens[i], static_cast<uint32_t>(ir.densityMilli));
    effLens[i] = len;
    if (lineIdx[i] >= len) {
      lineIdx[i] = 0u;
    }
    const float delaySec = static_cast<float>(len) / sr;
    const float lin = std::pow(10.0f, (-3.0f * delaySec) / decayTime);
    g[i] = clampFloat(lin, 0.0f, 0.992f);
  }
  const float damp = clampFloat(0.65f * (1.0f - clampFloat(decayHfRatio * 0.5f, 0.05f, 0.95f)),
                                0.02f, 0.75f);
  const float oneMinusDamp = 1.0f - damp;

  float* lines[4] = {line0.data(), line1.data(), line2.data(), line3.data()};

  for (uint32_t i = 0u; i < frameCount; ++i) {
    float inL = inStereo[i * 2u];
    float inR = inStereo[i * 2u + 1u];
    if (hfAlpha > 1.0e-4f) {
      hfLpL = flushDenormal(hfLpL * hfAlpha + inL * (1.0f - hfAlpha));
      hfLpR = flushDenormal(hfLpR * hfAlpha + inR * (1.0f - hfAlpha));
      inL = hfLpL;
      inR = hfLpR;
    }

    const uint32_t pdRead = (preDelayIdx + kPreDelayLen - delaySamples) % kPreDelayLen;
    const float pdL = preDelayL[pdRead];
    const float pdR = preDelayR[pdRead];
    preDelayL[preDelayIdx] = flushDenormal(inL);
    preDelayR[preDelayIdx] = flushDenormal(inR);
    preDelayIdx = (preDelayIdx + 1u) % kPreDelayLen;

    const float diffL = processAllPass(
        ap2L.data(), kAp2Len, ap2Idx, apCoeff,
        processAllPass(ap1L.data(), kAp1Len, ap1Idx, apCoeff, pdL));
    const float diffR = processAllPass(
        ap4R.data(), kAp4Len, ap4Idx, apCoeff,
        processAllPass(ap3R.data(), kAp3Len, ap3Idx, apCoeff, pdR));

    float taps[4] = {};
    for (uint32_t k = 0u; k < 4u; ++k) {
      const float raw = lines[k][lineIdx[k]];
      dampState[k] = flushDenormal(raw * oneMinusDamp + dampState[k] * damp);
      taps[k] = dampState[k];
    }

    // Orthogonal 4x4 Hadamard feedback matrix (scale 0.5 preserves unit norm).
    const float h0 = 0.5f * (taps[0] + taps[1] + taps[2] + taps[3]);
    const float h1 = 0.5f * (taps[0] - taps[1] + taps[2] - taps[3]);
    const float h2 = 0.5f * (taps[0] + taps[1] - taps[2] - taps[3]);
    const float h3 = 0.5f * (taps[0] - taps[1] - taps[2] + taps[3]);

    const float fb[4] = {
        flushDenormal(diffL * 0.5f + h0 * g[0]),
        flushDenormal(diffR * 0.5f + h1 * g[1]),
        flushDenormal(diffL * 0.5f + h2 * g[2]),
        flushDenormal(diffR * 0.5f + h3 * g[3]),
    };

    for (uint32_t k = 0u; k < 4u; ++k) {
      lines[k][lineIdx[k]] = fb[k];
      lineIdx[k] = (lineIdx[k] + 1u) % effLens[k];
    }

    const float wetL = pdL * earlyGain + (taps[0] + taps[2]) * 0.5f * lateGain;
    const float wetR = pdR * earlyGain + (taps[1] + taps[3]) * 0.5f * lateGain;
    outStereo[i * 2u] += wetL;
    outStereo[i * 2u + 1u] += wetR;
  }
}

void AuxEffectState::reset() noexcept {
  delayL.fill(0.0f);
  delayR.fill(0.0f);
  writeIdx = 0u;
  lfoPhase = 0.0f;
  lpStateL = 0.0f;
  lpStateR = 0.0f;
  bpL1 = 0.0f;
  bpL2 = 0.0f;
  bpR1 = 0.0f;
  bpR2 = 0.0f;
  env = 0.0f;
  pitchPhase = 0.0f;
  apStateL.fill(0.0f);
  apStateR.fill(0.0f);
  eqLow = BiquadFilter{};
  eqMid1 = BiquadFilter{};
  eqMid2 = BiquadFilter{};
  eqHigh = BiquadFilter{};
}

void AuxEffectState::processBlock(const float* inStereo,
                                  float* outStereo,
                                  uint32_t frameCount,
                                  uint32_t sampleRate,
                                  const DxcaCmdEfxEffectPayload& effect,
                                  float slotGain) noexcept {
  const float sr = (sampleRate >= 8000u) ? static_cast<float>(sampleRate) : 48000.0f;
  const float sGain = clampFloat(slotGain, 0.0f, 1.0f);
  if (sGain <= 1.0e-5f || frameCount == 0u) {
    return;
  }

  constexpr uint32_t kMask = kDelayLen - 1u;

  switch (effect.effectType) {
    case DXCA_EFX_EFFECT_ECHO: {
      const auto ir = dxca::efx_ir::unpackEchoPayload(effect);
      const float delayLSec = static_cast<float>(ir.delayUs) * 1.0e-6f;
      const float delayRSec = delayLSec + static_cast<float>(ir.lrDelayUs) * 1.0e-6f;
      const float dSampL = clampFloat(delayLSec * sr, 1.0f, static_cast<float>(kMask - 1u));
      const float dSampR = clampFloat(delayRSec * sr, 1.0f, static_cast<float>(kMask - 1u));
      const float damp = static_cast<float>(ir.dampingMilli) * 0.001f;
      const float fb = static_cast<float>(ir.feedbackMilli) * 0.001f;
      const float spread = static_cast<float>(ir.spreadMilli) * 0.001f;
      const float effGain = static_cast<float>(ir.gainMilli) * 0.001f;
      const float outGain = sGain * effGain;
      const bool pingPong = (std::fabs(spread) > 0.01f);
      const float cross = pingPong ? (0.5f * (1.0f - std::fabs(spread))) : 0.0f;
      const float direct = 1.0f - cross;
      for (uint32_t i = 0u; i < frameCount; ++i) {
        const float inL = inStereo[i * 2u];
        const float inR = inStereo[i * 2u + 1u];
        const float tapL = readDelayLinear(delayL.data(), kMask, writeIdx, dSampL);
        const float tapR = readDelayLinear(delayR.data(), kMask, writeIdx, dSampR);
        lpStateL = flushDenormal(lpStateL * damp + tapL * (1.0f - damp));
        lpStateR = flushDenormal(lpStateR * damp + tapR * (1.0f - damp));
        if (pingPong) {
          delayL[writeIdx] = flushDenormal(inL + lpStateR * fb);
          delayR[writeIdx] = flushDenormal(inR + lpStateL * fb);
        } else {
          delayL[writeIdx] = flushDenormal(inL + lpStateL * fb);
          delayR[writeIdx] = flushDenormal(inR + lpStateR * fb);
        }
        writeIdx = (writeIdx + 1u) & kMask;
        const float pL = (tapL * direct + tapR * cross) * outGain;
        const float pR = (tapR * direct + tapL * cross) * outGain;
        outStereo[i * 2u] += (spread < 0.0f) ? pR : pL;
        outStereo[i * 2u + 1u] += (spread < 0.0f) ? pL : pR;
      }
      break;
    }

    case DXCA_EFX_EFFECT_CHORUS:
    case DXCA_EFX_EFFECT_FLANGER: {
      const bool isFlanger = (effect.effectType == DXCA_EFX_EFFECT_FLANGER);
      const auto ir = dxca::efx_ir::unpackModPayload(effect);
      const float baseDelay = static_cast<float>(ir.delayUs) * 1.0e-6f;
      const float rateHz = static_cast<float>(ir.rateMilliHz) * 0.001f;
      const float depth = static_cast<float>(ir.depthMilli) * 0.001f;
      const float feedback = static_cast<float>(ir.feedbackMilli) * 0.001f;
      const float phaseRad = static_cast<float>(ir.phaseDeg) * (kPi / 180.0f);
      const bool triangle = (ir.triangleWave != 0u);
      const float wetMix = static_cast<float>(ir.gainMilli) * 0.001f * sGain;
      const float phaseInc = rateHz / sr;
      const float modRange = (isFlanger ? 0.004f : 0.012f) * depth;

      auto evalWave = [triangle](float p) noexcept -> float {
        const float norm = p - std::floor(p);
        if (!triangle) {
          return std::sin(2.0f * kPi * norm);
        }
        return (norm < 0.5f) ? (4.0f * norm - 1.0f) : (3.0f - 4.0f * norm);
      };

      for (uint32_t i = 0u; i < frameCount; ++i) {
        const float inL = inStereo[i * 2u];
        const float inR = inStereo[i * 2u + 1u];
        const float modL = 0.5f * (1.0f + evalWave(lfoPhase));
        const float modR = 0.5f * (1.0f + evalWave(lfoPhase + phaseRad / (2.0f * kPi)));
        const float dL = clampFloat((baseDelay + modRange * modL) * sr, 1.0f,
                                    static_cast<float>(kMask - 1u));
        const float dR = clampFloat((baseDelay + modRange * modR) * sr, 1.0f,
                                    static_cast<float>(kMask - 1u));
        const float tapL = readDelayLinear(delayL.data(), kMask, writeIdx, dL);
        const float tapR = readDelayLinear(delayR.data(), kMask, writeIdx, dR);
        delayL[writeIdx] = flushDenormal(inL + tapL * feedback);
        delayR[writeIdx] = flushDenormal(inR + tapR * feedback);
        writeIdx = (writeIdx + 1u) & kMask;
        lfoPhase += phaseInc;
        if (lfoPhase >= 1.0f) {
          lfoPhase -= std::floor(lfoPhase);
        }
        outStereo[i * 2u] += tapL * wetMix;
        outStereo[i * 2u + 1u] += tapR * wetMix;
      }
      break;
    }

    case DXCA_EFX_EFFECT_DISTORTION: {
      const auto ir = dxca::efx_ir::unpackDistortionPayload(effect);
      const float edge = static_cast<float>(ir.edgeMilli) * 0.001f;
      const float drive = 1.0f + edge * 18.0f;
      const float outGain = static_cast<float>(ir.gainMilli) * 0.001f * sGain;
      const float cutoff = clampFloat(static_cast<float>(ir.lpCutHz), 80.0f, sr * 0.45f);
      const float lpAlpha = std::exp((-2.0f * kPi * cutoff) / sr);
      const float eqGain = 1.0f + edge * 0.5f;
      const float eqCenter = clampFloat(static_cast<float>(ir.eqCenterHz), 80.0f, sr * 0.42f);
      const float eqBw = static_cast<float>(ir.eqBwHz);
      configurePeakEq(eqMid1, eqCenter, clampFloat(eqCenter / eqBw, 0.4f, 6.0f), eqGain, sr);
      for (uint32_t i = 0u; i < frameCount; ++i) {
        lpStateL = flushDenormal((1.0f - lpAlpha) * inStereo[i * 2u] + lpAlpha * lpStateL);
        lpStateR = flushDenormal((1.0f - lpAlpha) * inStereo[i * 2u + 1u] + lpAlpha * lpStateR);
        float xL = std::tanh(lpStateL * drive);
        float xR = std::tanh(lpStateR * drive);
        stepBiquadStereo(eqMid1, xL, xR);
        outStereo[i * 2u] += xL * outGain;
        outStereo[i * 2u + 1u] += xR * outGain;
      }
      break;
    }

    case DXCA_EFX_EFFECT_EQUALIZER: {
      // Exact octave-bandwidth to Q conversion: Q = 1 / (2 * sinh(ln(2)/2 * octaves)).
      const auto ir = dxca::efx_ir::unpackEqualizerPayload(effect);
      auto octaveToQ = [](float octaves) noexcept -> float {
        const float w = clampFloat(octaves, 0.01f, 4.0f);
        const float s = std::sinh(0.34657359f * w);
        return s > 1.0e-4f ? clampFloat(0.5f / s, 0.25f, 18.0f) : 18.0f;
      };
      configureShelfEq(eqLow, false, static_cast<float>(ir.lowCutHz),
                       static_cast<float>(ir.lowGainMilli) * 0.001f, sr);
      configurePeakEq(eqMid1, static_cast<float>(ir.mid1CenterHz),
                      octaveToQ(static_cast<float>(ir.mid1WidthMilli) * 0.001f),
                      static_cast<float>(ir.mid1GainMilli) * 0.001f, sr);
      configurePeakEq(eqMid2, static_cast<float>(ir.mid2CenterHz),
                      octaveToQ(static_cast<float>(ir.mid2WidthMilli) * 0.001f),
                      static_cast<float>(ir.mid2GainMilli) * 0.001f, sr);
      configureShelfEq(eqHigh, true, static_cast<float>(ir.highCutHz),
                       static_cast<float>(ir.highGainMilli) * 0.001f, sr);
      for (uint32_t i = 0u; i < frameCount; ++i) {
        float xL = inStereo[i * 2u];
        float xR = inStereo[i * 2u + 1u];
        stepBiquadStereo(eqLow, xL, xR);
        stepBiquadStereo(eqMid1, xL, xR);
        stepBiquadStereo(eqMid2, xL, xR);
        stepBiquadStereo(eqHigh, xL, xR);
        outStereo[i * 2u] += xL * sGain;
        outStereo[i * 2u + 1u] += xR * sGain;
      }
      break;
    }

    case DXCA_EFX_EFFECT_COMPRESSOR: {
      const auto ir = dxca::efx_ir::unpackCompressorPayload(effect);
      const bool on = (ir.onOff != 0u);
      if (!on) {
        for (uint32_t i = 0u; i < frameCount; ++i) {
          outStereo[i * 2u] += inStereo[i * 2u] * sGain;
          outStereo[i * 2u + 1u] += inStereo[i * 2u + 1u] * sGain;
        }
        break;
      }
      const float attackS = static_cast<float>(ir.attackUs) * 1.0e-6f;
      const float releaseS = static_cast<float>(ir.releaseUs) * 1.0e-6f;
      const float threshDb = static_cast<float>(ir.threshCentiDb) * 0.01f;
      const float thresh = std::pow(10.0f, threshDb * 0.05f);
      const float ratio = static_cast<float>(ir.ratioCenti) * 0.01f;
      const float makeup = static_cast<float>(ir.makeupMilli) * 0.001f * sGain;
      const float attCoeff = std::exp(-1.0f / (attackS * sr));
      const float relCoeff = std::exp(-1.0f / (releaseS * sr));
      for (uint32_t i = 0u; i < frameCount; ++i) {
        const float xL = inStereo[i * 2u];
        const float xR = inStereo[i * 2u + 1u];
        const float level = std::fabs(xL) > std::fabs(xR) ? std::fabs(xL) : std::fabs(xR);
        const float c = (level > env) ? attCoeff : relCoeff;
        env = flushDenormal(c * env + (1.0f - c) * level);
        float gainComp = 1.0f;
        if (env > thresh && env > 1.0e-6f) {
          const float compressed = std::pow(env / thresh, 1.0f / ratio - 1.0f);
          gainComp = clampFloat(compressed, 0.001f, 1.0f);
        }
        outStereo[i * 2u] += xL * gainComp * makeup;
        outStereo[i * 2u + 1u] += xR * gainComp * makeup;
      }
      break;
    }

    case DXCA_EFX_EFFECT_AUTOWAH: {
      const auto ir = dxca::efx_ir::unpackAutoWahPayload(effect);
      const float attackS = static_cast<float>(ir.attackUs) * 1.0e-6f;
      const float releaseS = static_cast<float>(ir.releaseUs) * 1.0e-6f;
      const float resonance = static_cast<float>(ir.resonanceCenti) * 0.01f;
      const float peakGain = static_cast<float>(ir.peakGainMicro) * 1.0e-6f * sGain;
      const float attCoeff = std::exp(-1.0f / (attackS * sr));
      const float relCoeff = std::exp(-1.0f / (releaseS * sr));
      const float damp = clampFloat(1.0f / (1.0f + 0.05f * resonance), 0.08f, 0.7f);
      for (uint32_t i = 0u; i < frameCount; ++i) {
        const float xL = inStereo[i * 2u];
        const float xR = inStereo[i * 2u + 1u];
        const float level = std::fabs(xL) > std::fabs(xR) ? std::fabs(xL) : std::fabs(xR);
        const float c = (level > env) ? attCoeff : relCoeff;
        env = flushDenormal(c * env + (1.0f - c) * level);
        const float centerHz = clampFloat(250.0f + env * 3200.0f, 120.0f, sr * 0.35f);
        const float f = clampFloat(2.0f * std::sin(kPi * centerHz / sr), 0.02f, 0.85f);
        const float hpL = xL - bpL2 - damp * bpL1;
        bpL1 = flushDenormal(bpL1 + f * hpL);
        bpL2 = flushDenormal(bpL2 + f * bpL1);
        const float hpR = xR - bpR2 - damp * bpR1;
        bpR1 = flushDenormal(bpR1 + f * hpR);
        bpR2 = flushDenormal(bpR2 + f * bpR1);
        outStereo[i * 2u] += softClip(bpL1 * (0.25f * sGain + 0.1f * peakGain));
        outStereo[i * 2u + 1u] += softClip(bpR1 * (0.25f * sGain + 0.1f * peakGain));
      }
      break;
    }

    case DXCA_EFX_EFFECT_RING_MODULATOR: {
      const auto ir = dxca::efx_ir::unpackRingModPayload(effect);
      const float freqHz = static_cast<float>(ir.freqMilliHz) * 0.001f;
      const float hpCut = clampFloat(static_cast<float>(ir.hpCutHz), 0.0f, sr * 0.45f);
      const uint32_t wave = static_cast<uint32_t>(ir.waveform);
      const bool unipolarAm = (ir.unipolarAm != 0u);
      const float phaseInc = freqHz / sr;
      const float hpAlpha = (hpCut > 1.0f) ? std::exp((-2.0f * kPi * hpCut) / sr) : 0.0f;
      for (uint32_t i = 0u; i < frameCount; ++i) {
        const float ph = lfoPhase - std::floor(lfoPhase);
        float carrier = 0.0f;
        if (wave == 1u) {
          carrier = 2.0f * ph - 1.0f;
        } else if (wave == 2u) {
          carrier = (ph < 0.5f) ? 1.0f : -1.0f;
        } else if (wave == 3u) {
          carrier = (ph < 0.5f) ? (4.0f * ph - 1.0f) : (3.0f - 4.0f * ph);
        } else {
          carrier = std::sin(2.0f * kPi * ph);
        }
        const float modVal = unipolarAm ? (0.5f * (1.0f + carrier)) : carrier;
        lfoPhase += phaseInc;
        if (lfoPhase >= 1.0f) {
          lfoPhase -= std::floor(lfoPhase);
        }
        float xL = inStereo[i * 2u] * modVal;
        float xR = inStereo[i * 2u + 1u] * modVal;
        if (hpAlpha > 0.0f) {
          lpStateL = flushDenormal(hpAlpha * lpStateL + (1.0f - hpAlpha) * xL);
          lpStateR = flushDenormal(hpAlpha * lpStateR + (1.0f - hpAlpha) * xR);
          xL -= lpStateL;
          xR -= lpStateR;
        }
        outStereo[i * 2u] += xL * sGain;
        outStereo[i * 2u + 1u] += xR * sGain;
      }
      break;
    }

    case DXCA_EFX_EFFECT_FREQUENCY_SHIFTER: {
      const auto ir = dxca::efx_ir::unpackFreqShifterPayload(effect);
      const float freqHz = static_cast<float>(ir.freqMilliHz) * 0.001f;
      const float phaseInc = freqHz / sr;
      const uint32_t dirL = dxca::efx_ir::unpackFreqShifterDirL(static_cast<uint32_t>(ir.packedDirs));
      const uint32_t dirR = dxca::efx_ir::unpackFreqShifterDirR(static_cast<uint32_t>(ir.packedDirs));
      auto shiftSample = [](float in, float cosC, float sinC, uint32_t dir,
                            float& s0, float& s1) noexcept -> float {
        if (dir == 2u) {
          return in;
        }
        // Simple 2-stage quadrature allpass approximation for SSB shift.
        const float y0 = 0.6923878f * (in - s0) + s1;
        s1 = flushDenormal(s0);
        s0 = flushDenormal(in);
        const float sign = (dir == 0u) ? 1.0f : -1.0f;
        return in * cosC + sign * y0 * sinC;
      };
      for (uint32_t i = 0u; i < frameCount; ++i) {
        const float cosC = std::cos(2.0f * kPi * lfoPhase);
        const float sinC = std::sin(2.0f * kPi * lfoPhase);
        lfoPhase += phaseInc;
        if (lfoPhase >= 1.0f) {
          lfoPhase -= std::floor(lfoPhase);
        }
        outStereo[i * 2u] +=
            shiftSample(inStereo[i * 2u], cosC, sinC, dirL, apStateL[0], apStateL[1]) * sGain;
        outStereo[i * 2u + 1u] +=
            shiftSample(inStereo[i * 2u + 1u], cosC, sinC, dirR, apStateR[0], apStateR[1]) * sGain;
      }
      break;
    }

    case DXCA_EFX_EFFECT_VOCAL_MORPHER: {
      static constexpr std::array<float, 30> kFormantF1 = {
          730.0f, 530.0f, 390.0f, 570.0f, 300.0f, 640.0f, 660.0f, 400.0f, 440.0f, 490.0f,
          300.0f, 370.0f, 500.0f, 450.0f, 520.0f, 350.0f, 270.0f, 320.0f, 360.0f, 410.0f,
          480.0f, 550.0f, 620.0f, 430.0f, 340.0f, 680.0f, 510.0f, 390.0f, 290.0f, 460.0f};
      static constexpr std::array<float, 30> kFormantF2 = {
          1090.0f, 1840.0f, 1990.0f, 840.0f,  870.0f,  1190.0f, 1720.0f, 1600.0f, 1020.0f, 1350.0f,
          2250.0f, 1950.0f, 1500.0f, 1200.0f, 1300.0f, 1400.0f, 2290.0f, 1700.0f, 1100.0f, 1800.0f,
          1650.0f, 1550.0f, 1250.0f, 1450.0f, 2100.0f, 1150.0f, 1900.0f, 1400.0f, 900.0f,  1750.0f};
      const auto ir = dxca::efx_ir::unpackVocalMorphPayload(effect);
      const uint32_t phA = static_cast<uint32_t>(ir.phonemeA);
      const uint32_t phB = static_cast<uint32_t>(ir.phonemeB);
      const float rateHz = static_cast<float>(ir.rateMilliHz) * 0.001f;
      const uint32_t wave = static_cast<uint32_t>(ir.waveform);
      const float phaseInc = rateHz / sr;
      const float f1A = kFormantF1[phA];
      const float f2A = kFormantF2[phA];
      const float f1B = kFormantF1[phB];
      const float f2B = kFormantF2[phB];

      for (uint32_t i = 0u; i < frameCount; ++i) {
        if ((i & 31u) == 0u) {
          const float ph = lfoPhase - std::floor(lfoPhase);
          float w = 0.0f;
          if (wave == 1u) {
            w = 1.0f - std::fabs(2.0f * ph - 1.0f);
          } else if (wave == 2u) {
            w = ph;
          } else {
            w = 0.5f * (1.0f + std::sin(2.0f * kPi * ph));
          }
          const float f1 = clampFloat(f1A + (f1B - f1A) * w, 150.0f, sr * 0.4f);
          const float f2 = clampFloat(f2A + (f2B - f2A) * w, 300.0f, sr * 0.42f);
          configurePeakEq(eqMid1, f1, 4.0f, 3.0f, sr);
          configurePeakEq(eqMid2, f2, 5.0f, 2.5f, sr);
        }
        lfoPhase += phaseInc;
        if (lfoPhase >= 1.0f) {
          lfoPhase -= std::floor(lfoPhase);
        }
        float xL = inStereo[i * 2u];
        float xR = inStereo[i * 2u + 1u];
        stepBiquadStereo(eqMid1, xL, xR);
        stepBiquadStereo(eqMid2, xL, xR);
        outStereo[i * 2u] += softClip(xL) * sGain;
        outStereo[i * 2u + 1u] += softClip(xR) * sGain;
      }
      break;
    }

    case DXCA_EFX_EFFECT_PITCH_SHIFTER: {
      const auto ir = dxca::efx_ir::unpackPitchShiftPayload(effect);
      const float semitones = static_cast<float>(ir.coarseSemitones) +
                              static_cast<float>(ir.fineCents) * 0.01f;
      const float ratio = std::pow(2.0f, semitones / 12.0f);
      constexpr float kGrainLen = 1024.0f;
      const float phaseInc = (1.0f - ratio) / kGrainLen;
      for (uint32_t i = 0u; i < frameCount; ++i) {
        delayL[writeIdx] = inStereo[i * 2u];
        delayR[writeIdx] = inStereo[i * 2u + 1u];
        const float p0 = pitchPhase - std::floor(pitchPhase);
        const float p1 = (p0 + 0.5f) - std::floor(p0 + 0.5f);
        const float d0 = 2.0f + p0 * kGrainLen;
        const float d1 = 2.0f + p1 * kGrainLen;
        const float w0 = 0.5f * (1.0f - std::cos(2.0f * kPi * p0));
        const float w1 = 0.5f * (1.0f - std::cos(2.0f * kPi * p1));
        const float outL = readDelayLinear(delayL.data(), kMask, writeIdx, d0) * w0 +
                           readDelayLinear(delayL.data(), kMask, writeIdx, d1) * w1;
        const float outR = readDelayLinear(delayR.data(), kMask, writeIdx, d0) * w0 +
                           readDelayLinear(delayR.data(), kMask, writeIdx, d1) * w1;
        writeIdx = (writeIdx + 1u) & kMask;
        pitchPhase += phaseInc;
        pitchPhase -= std::floor(pitchPhase);
        outStereo[i * 2u] += outL * sGain;
        outStereo[i * 2u + 1u] += outR * sGain;
      }
      break;
    }

    case DXCA_EFX_EFFECT_DEDICATED_LFE: {
      const float lfeGain = clampFloat(effect.gain, 0.0f, 10.0f) * sGain;
      const float alpha = std::exp((-2.0f * kPi * 120.0f) / sr);
      for (uint32_t i = 0u; i < frameCount; ++i) {
        lpStateL = flushDenormal((1.0f - alpha) * inStereo[i * 2u] + alpha * lpStateL);
        lpStateR = flushDenormal((1.0f - alpha) * inStereo[i * 2u + 1u] + alpha * lpStateR);
        outStereo[i * 2u] += softClip(lpStateL * lfeGain);
        outStereo[i * 2u + 1u] += softClip(lpStateR * lfeGain);
      }
      break;
    }

    case DXCA_EFX_EFFECT_DEDICATED_DIALOGUE: {
      const float dlgGain = clampFloat(effect.gain, 0.0f, 10.0f) * sGain;
      for (uint32_t i = 0u; i < frameCount; ++i) {
        const float center = 0.5f * (inStereo[i * 2u] + inStereo[i * 2u + 1u]);
        outStereo[i * 2u] += softClip(center * dlgGain);
        outStereo[i * 2u + 1u] += softClip(center * dlgGain);
      }
      break;
    }

    default:
      break;
  }
}

void MixerRt::buildSincLut() noexcept {
  for (uint32_t p = 0u; p < kSincPhases; ++p) {
    const double frac = static_cast<double>(p) / static_cast<double>(kSincPhases);
    double sum = 0.0;
    for (uint32_t t = 0u; t < kSincTaps; ++t) {
      const double x = static_cast<double>(static_cast<int32_t>(t) - 3) - frac;
      double sinc = 1.0;
      if (std::fabs(x) > 1.0e-7) {
        const double px = static_cast<double>(kPi) * x;
        sinc = std::sin(px) / px;
      }
      const double win = 0.5 * (1.0 + std::cos(static_cast<double>(kPi) * x / 4.0));
      const double w = sinc * win;
      sincLut_[p][t] = static_cast<float>(w);
      sum += w;
    }
    if (sum > 1.0e-7) {
      const float invSum = static_cast<float>(1.0 / sum);
      for (uint32_t t = 0u; t < kSincTaps; ++t) {
        sincLut_[p][t] *= invSum;
      }
    }
  }
  sincLutReady_ = true;
}

void MixerRt::reset() noexcept {
  listener_ = ListenerState{};
  distanceModel_ = DXCA_DIST_INVERSE_CLAMPED;
  dopplerFactor_ = 1.0f;
  dopplerVelocity_ = 1.0f;
  speedOfSound_ = 343.3f;
  resamplerMode_ = DXCA_RESAMPLER_LINEAR;
  eaxEnabled_ = 1u;
  hrtfMode_.store(0u, std::memory_order_release);
  hrtfProfile_.store(DXCA_HRTF_PROFILE_FAST, std::memory_order_release);
  customHrirTable_.store(nullptr, std::memory_order_release);
  defaultKemarOverride_.store(nullptr, std::memory_order_release);
  buildDefaultKemarTable(48000u, defaultKemarTable_);
  if (!sincLutReady_) {
    buildSincLut();
  }
  headQuatSeq_.store(0u, std::memory_order_relaxed);
  headQuatW_.store(1.0f, std::memory_order_relaxed);
  headQuatX_.store(0.0f, std::memory_order_relaxed);
  headQuatY_.store(0.0f, std::memory_order_relaxed);
  headQuatZ_.store(0.0f, std::memory_order_relaxed);
  lastSampleRate_ = 48000u;
  dcEstL_ = 0.0f;
  dcEstR_ = 0.0f;
  focusCurrentGain_ = 1.0f;
  declickFramesTotal_ = 0u;
  declickFramesRemaining_ = 0u;
  focusTargetGain_.store(1.0f, std::memory_order_release);
  declickPendingFrames_.store(0u, std::memory_order_release);
  activeVoiceCount_.store(0u, std::memory_order_release);

  buildSincLut();

  for (auto& buf : buffers_) {
    buf = RtBufferView{};
  }
  for (auto& voice : voices_) {
    voice = VoiceSlot{};
  }
  for (auto& eff : effects_) {
    eff = DxcaCmdEfxEffectPayload{};
  }
  for (auto& flt : filters_) {
    flt = FilterParams{};
  }
  for (auto& slot : auxSlots_) {
    slot = AuxSlotState{};
  }
  for (auto& rev : reverbStates_) {
    rev.reset();
  }
  for (auto& auxEff : auxEffectStates_) {
    auxEff.reset();
  }
  cmdWriteIdx_.store(0u, std::memory_order_relaxed);
  cmdReadIdx_.store(0u, std::memory_order_relaxed);
  completedRenderEpoch_.store(0u, std::memory_order_relaxed);
  underrunCount_.store(0u, std::memory_order_relaxed);
  tapWriteFrame_.store(0u, std::memory_order_relaxed);
  tapReadFrame_.store(0u, std::memory_order_relaxed);
}

bool MixerRt::tryPushCommand(const RtCommand& cmd) noexcept {
  const uint32_t w = cmdWriteIdx_.load(std::memory_order_relaxed);
  const uint32_t r = cmdReadIdx_.load(std::memory_order_acquire);
  const uint32_t next = (w + 1u) & (kRtCmdCapacity - 1u);
  if (next == r) {
    return false;
  }
  cmdRing_[w] = cmd;
  cmdWriteIdx_.store(next, std::memory_order_release);
  return true;
}

uint64_t MixerRt::completedRenderEpoch() const noexcept {
  return completedRenderEpoch_.load(std::memory_order_acquire);
}

uint64_t MixerRt::underrunCount() const noexcept {
  return underrunCount_.load(std::memory_order_relaxed);
}

void MixerRt::recordUnderrun() noexcept {
  underrunCount_.fetch_add(1u, std::memory_order_relaxed);
}

void MixerRt::setTapEnabled(bool enabled) noexcept {
  tapEnabled_.store(enabled, std::memory_order_release);
}

bool MixerRt::tapEnabled() const noexcept {
  return tapEnabled_.load(std::memory_order_acquire);
}

uint32_t MixerRt::drainTapStereo(float* outStereo, uint32_t maxFrames) noexcept {
  if (!outStereo || maxFrames == 0u) {
    return 0u;
  }
  const uint32_t w = tapWriteFrame_.load(std::memory_order_acquire);
  const uint32_t r = tapReadFrame_.load(std::memory_order_relaxed);
  const uint32_t avail = w - r;
  const uint32_t toCopy = avail < maxFrames ? avail : maxFrames;
  const uint32_t mask = kTapRingCapacityFrames - 1u;
  for (uint32_t i = 0u; i < toCopy; ++i) {
    const uint32_t idx = ((r + i) & mask) * 2u;
    outStereo[i * 2u] = tapSamples_[idx];
    outStereo[i * 2u + 1u] = tapSamples_[idx + 1u];
  }
  tapReadFrame_.store(r + toCopy, std::memory_order_release);
  return toCopy;
}

void MixerRt::writeTapStereo(const float* stereo, uint32_t frameCount) noexcept {
  if (!tapEnabled_.load(std::memory_order_relaxed) || !stereo || frameCount == 0u) {
    return;
  }
  const uint32_t w = tapWriteFrame_.load(std::memory_order_relaxed);
  const uint32_t r = tapReadFrame_.load(std::memory_order_acquire);
  const uint32_t used = w - r;
  const uint32_t freeFrames = used < kTapRingCapacityFrames ? (kTapRingCapacityFrames - used) : 0u;
  const uint32_t toWrite = frameCount < freeFrames ? frameCount : freeFrames;
  const uint32_t mask = kTapRingCapacityFrames - 1u;
  for (uint32_t i = 0u; i < toWrite; ++i) {
    const uint32_t idx = ((w + i) & mask) * 2u;
    tapSamples_[idx] = stereo[i * 2u];
    tapSamples_[idx + 1u] = stereo[i * 2u + 1u];
  }
  tapWriteFrame_.store(w + toWrite, std::memory_order_release);
}

void MixerRt::updateVoiceFilterConfigs(VoiceSlot& voice, uint32_t sampleRate) noexcept {
  const float sr = static_cast<float>(sampleRate > 0u ? sampleRate : 48000u);
  if (voice.directFilterId > 0u && voice.directFilterId < kMaxEfxFilters) {
    const FilterParams& fp = filters_[voice.directFilterId];
    voice.directBiquad.configure(fp.type, fp.gain, fp.gainHf, fp.gainLf, sr);
  } else if ((voice.inlineFilterFlags & 1u) != 0u) {
    voice.directBiquad.configure(DXCA_EFX_FILTER_LOWPASS, voice.directInlineGain,
                                 voice.directInlineGainHf, 1.0f, sr);
  } else {
    voice.directBiquad.configure(DXCA_EFX_FILTER_NULL, 1.0f, 1.0f, 1.0f, sr);
  }
  for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
    const uint32_t fid = voice.auxFilterIds[s];
    if (fid > 0u && fid < kMaxEfxFilters) {
      const FilterParams& fp = filters_[fid];
      voice.auxBiquads[s].configure(fp.type, fp.gain, fp.gainHf, fp.gainLf, sr);
    } else if ((voice.inlineFilterFlags & (1u << (1u + s))) != 0u) {
      voice.auxBiquads[s].configure(DXCA_EFX_FILTER_LOWPASS, voice.auxInlineGain[s],
                                   voice.auxInlineGainHf[s], 1.0f, sr);
    } else {
      voice.auxBiquads[s].configure(DXCA_EFX_FILTER_NULL, 1.0f, 1.0f, 1.0f, sr);
    }
  }
}

void MixerRt::refreshAllVoiceFilterConfigs(uint32_t sampleRate) noexcept {
  for (uint32_t v = 1u; v < kMaxVoices; ++v) {
    if (voices_[v].allocated) {
      updateVoiceFilterConfigs(voices_[v], sampleRate);
    }
  }
}

void MixerRt::applyCommand(const RtCommand& cmd, uint32_t sampleRate) noexcept {
  if (cmd.op == RtOp::SetListener) {
    for (uint32_t i = 0u; i < 3u; ++i) {
      if (std::isfinite(cmd.listener.pos[i])) {
        listener_.pos[i] = cmd.listener.pos[i];
      }
      if (std::isfinite(cmd.listener.vel[i])) {
        listener_.vel[i] = cmd.listener.vel[i];
      }
      if (std::isfinite(cmd.listener.at[i])) {
        listener_.at[i] = cmd.listener.at[i];
      }
      if (std::isfinite(cmd.listener.up[i])) {
        listener_.up[i] = cmd.listener.up[i];
      }
    }
    if (std::isfinite(cmd.listener.gain)) {
      listener_.gain = cmd.listener.gain >= 0.0f ? cmd.listener.gain : 0.0f;
    }
    return;
  }

  if (cmd.op == RtOp::SetGlobalModel) {
    if (cmd.globalModel.distanceModel <= DXCA_DIST_EXPONENT_CLAMPED) {
      distanceModel_ = cmd.globalModel.distanceModel;
    }
    if (std::isfinite(cmd.globalModel.dopplerFactor) && cmd.globalModel.dopplerFactor >= 0.0f) {
      dopplerFactor_ = cmd.globalModel.dopplerFactor;
    }
    if (std::isfinite(cmd.globalModel.dopplerVelocity) && cmd.globalModel.dopplerVelocity > 0.0f) {
      dopplerVelocity_ = cmd.globalModel.dopplerVelocity;
    }
    if (std::isfinite(cmd.globalModel.speedOfSound) && cmd.globalModel.speedOfSound > 0.0f) {
      speedOfSound_ = cmd.globalModel.speedOfSound;
    }
    if (cmd.globalModel.resamplerMode <= DXCA_RESAMPLER_SINC) {
      resamplerMode_ = cmd.globalModel.resamplerMode;
    }
    eaxEnabled_ = cmd.globalModel.eaxEnabled ? 1u : 0u;
    return;
  }

  if (cmd.op == RtOp::SetEfxEffect) {
    const uint32_t eid = cmd.efxEffect.effectId;
    if (dxca::protocol::validateEfxCommandIds(DXCA_CMD_EFX_EFFECT_SET, eid, 0u)) {
      const uint32_t prevType = effects_[eid].effectType;
      effects_[eid] = cmd.efxEffect;
      if (prevType != cmd.efxEffect.effectType) {
        for (uint32_t s = 0u; s < kMaxAuxSlots; ++s) {
          if (auxSlots_[s].effectId == eid) {
            reverbStates_[s].reset();
            auxEffectStates_[s].reset();
          }
        }
      }
    }
    return;
  }

  if (cmd.op == RtOp::SetEfxFilter) {
    const uint32_t fid = cmd.efxFilter.filterId;
    if (dxca::protocol::validateEfxCommandIds(DXCA_CMD_EFX_FILTER_SET, fid, 0u)) {
      filters_[fid].type = cmd.efxFilter.filterType;
      if (std::isfinite(cmd.efxFilter.gain)) {
        filters_[fid].gain = clampFloat(cmd.efxFilter.gain, 0.0f, 1.0f);
      }
      if (std::isfinite(cmd.efxFilter.gainHf)) {
        filters_[fid].gainHf = clampFloat(cmd.efxFilter.gainHf, 0.0f, 1.0f);
      }
      if (std::isfinite(cmd.efxFilter.gainLf)) {
        filters_[fid].gainLf = clampFloat(cmd.efxFilter.gainLf, 0.0f, 1.0f);
      }
      refreshAllVoiceFilterConfigs(sampleRate);
    }
    return;
  }

  if (cmd.op == RtOp::SetEfxSlot) {
    const uint32_t sid = cmd.efxSlot.slotId;
    const uint32_t effId = (cmd.efxSlot.effectId < kMaxEfxEffects) ? cmd.efxSlot.effectId : 0u;
    if (dxca::protocol::validateEfxCommandIds(DXCA_CMD_EFX_SLOT_SET, sid, effId)) {
      AuxSlotState& slot = auxSlots_[sid - 1u];
      const uint32_t prevEffect = slot.effectId;
      slot.effectId = effId;
      if (std::isfinite(cmd.efxSlot.gain)) {
        slot.gain = clampFloat(cmd.efxSlot.gain, 0.0f, 1.0f);
      }
      slot.auxSendAuto = cmd.efxSlot.auxSendAuto;
      if (prevEffect != slot.effectId) {
        reverbStates_[sid - 1u].reset();
        auxEffectStates_[sid - 1u].reset();
      }
    }
    return;
  }

  if (cmd.op == RtOp::BatchBegin || cmd.op == RtOp::BatchEnd) {
    return;
  }

  if (cmd.op == RtOp::BindBuffer) {
    if (cmd.argU32 < kMaxBuffers) {
      buffers_[cmd.argU32] = cmd.bufferView;
    }
    return;
  }

  if (cmd.op == RtOp::UnbindBuffer) {
    if (cmd.argU32 < kMaxBuffers) {
      buffers_[cmd.argU32] = RtBufferView{};
    }
    return;
  }

  if (cmd.voiceId == 0u || cmd.voiceId >= kMaxVoices) {
    return;
  }

  VoiceSlot& voice = voices_[cmd.voiceId];
  switch (cmd.op) {
    case RtOp::VoiceCreate: {
      voice = VoiceSlot{};
      voice.allocated = true;
      voice.state = DXCA_VOICE_INITIAL;
      voice.lastLifecycleSeq = cmd.sequenceId;
      break;
    }
    case RtOp::VoiceDelete: {
      voice = VoiceSlot{};
      break;
    }
    case RtOp::VoiceSetParams: {
      const auto& p = cmd.voiceParams;
      if ((p.paramMask & DXCA_VPARAM_GAIN) != 0u && std::isfinite(p.gain)) {
        voice.gain = p.gain >= 0.0f ? p.gain : 0.0f;
      }
      if ((p.paramMask & DXCA_VPARAM_PITCH) != 0u && std::isfinite(p.pitch) && p.pitch > 0.0f) {
        voice.pitch = clampFloat(p.pitch, 1.0e-4f, 64.0f);
      }
      if ((p.paramMask & DXCA_VPARAM_MIN_GAIN) != 0u && std::isfinite(p.minGain)) {
        voice.minGain = clampFloat(p.minGain, 0.0f, 16.0f);
      }
      if ((p.paramMask & DXCA_VPARAM_MAX_GAIN) != 0u && std::isfinite(p.maxGain)) {
        voice.maxGain = clampFloat(p.maxGain, 0.0f, 16.0f);
      }
      if ((p.paramMask & DXCA_VPARAM_REF_DIST) != 0u && std::isfinite(p.refDist) &&
          p.refDist >= 0.0f) {
        voice.refDist = p.refDist;
      }
      if ((p.paramMask & DXCA_VPARAM_MAX_DIST) != 0u && std::isfinite(p.maxDist) &&
          p.maxDist >= 0.0f) {
        voice.maxDist = p.maxDist;
      }
      if ((p.paramMask & DXCA_VPARAM_ROLLOFF) != 0u && std::isfinite(p.rolloff) &&
          p.rolloff >= 0.0f) {
        voice.rolloff = p.rolloff;
      }
      if ((p.paramMask & DXCA_VPARAM_POSITION) != 0u) {
        for (uint32_t i = 0u; i < 3u; ++i) {
          if (std::isfinite(p.pos[i])) {
            voice.pos[i] = p.pos[i];
          }
        }
      }
      if ((p.paramMask & DXCA_VPARAM_VELOCITY) != 0u) {
        for (uint32_t i = 0u; i < 3u; ++i) {
          if (std::isfinite(p.vel[i])) {
            voice.vel[i] = p.vel[i];
          }
        }
      }
      if ((p.paramMask & DXCA_VPARAM_LOOPING) != 0u) {
        voice.looping = p.looping;
      }
      if ((p.paramMask & DXCA_VPARAM_SOURCE_REL) != 0u) {
        voice.sourceRelative = p.sourceRelative;
      }
      if ((p.paramMask & DXCA_VPARAM_PAN) != 0u && std::isfinite(p.pan)) {
        voice.pan = clampFloat(p.pan, -1.0f, 1.0f);
      }
      break;
    }
    case RtOp::VoiceSetEfx: {
      const auto& e = cmd.voiceEfx;
      const uint32_t candDirect =
          ((e.updateMask & DXCA_VEFX_DIRECT_FILTER) != 0u) ? e.directFilterId : voice.directFilterId;
      uint32_t candSlots[4]{};
      uint32_t candFilters[4]{};
      for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
        candSlots[s] =
            ((e.updateMask & DXCA_VEFX_AUX_SEND) != 0u) ? e.auxSlotId[s] : voice.auxSlotIds[s];
        candFilters[s] =
            ((e.updateMask & DXCA_VEFX_AUX_SEND) != 0u) ? e.auxFilterId[s] : voice.auxFilterIds[s];
      }
      if (dxca::protocol::validateVoiceEfxSlots(candDirect, candSlots, candFilters)) {
        if ((e.updateMask & DXCA_VEFX_DIRECT_FILTER) != 0u) {
          voice.directFilterId = candDirect;
        }
        if ((e.updateMask & DXCA_VEFX_AUX_SEND) != 0u) {
          for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
            voice.auxSlotIds[s] = candSlots[s];
            voice.auxFilterIds[s] = candFilters[s];
          }
        }
      }
      if ((e.updateMask & DXCA_VEFX_INLINE_FILTERS) != 0u) {
        voice.inlineFilterFlags = e.inlineFilterFlags & 0x1Fu;
        if (std::isfinite(e.directInlineGain)) {
          voice.directInlineGain = clampFloat(e.directInlineGain, 0.0f, 1.0f);
        }
        if (std::isfinite(e.directInlineGainHf)) {
          voice.directInlineGainHf = clampFloat(e.directInlineGainHf, 0.0f, 1.0f);
        }
        for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
          if (std::isfinite(e.auxInlineGain[s])) {
            voice.auxInlineGain[s] = clampFloat(e.auxInlineGain[s], 0.0f, 1.0f);
          }
          if (std::isfinite(e.auxInlineGainHf[s])) {
            voice.auxInlineGainHf[s] = clampFloat(e.auxInlineGainHf[s], 0.0f, 1.0f);
          }
        }
      }
      if ((e.updateMask & DXCA_VEFX_DIRECTION) != 0u) {
        for (uint32_t i = 0u; i < 3u; ++i) {
          if (std::isfinite(e.direction[i])) {
            voice.direction[i] = e.direction[i];
          }
        }
      }
      if ((e.updateMask & DXCA_VEFX_CONE) != 0u) {
        if (std::isfinite(e.coneInnerCos)) {
          voice.coneInnerCos = clampFloat(e.coneInnerCos, -1.0f, 1.0f);
        }
        if (std::isfinite(e.coneOuterCos)) {
          voice.coneOuterCos = clampFloat(e.coneOuterCos, -1.0f, 1.0f);
        }
        if (std::isfinite(e.coneOuterGain)) {
          voice.coneOuterGain = clampFloat(e.coneOuterGain, 0.0f, 1.0f);
        }
        if (std::isfinite(e.coneOuterGainHf)) {
          voice.coneOuterGainHf = clampFloat(e.coneOuterGainHf, 0.0f, 1.0f);
        }
      }
      if ((e.updateMask & DXCA_VEFX_AIR_ROOM) != 0u) {
        if (std::isfinite(e.airAbsorptionFactor)) {
          voice.airAbsorptionFactor = clampFloat(e.airAbsorptionFactor, 0.0f, 10.0f);
        }
        if (std::isfinite(e.roomRolloffFactor)) {
          voice.roomRolloffFactor = clampFloat(e.roomRolloffFactor, 0.0f, 10.0f);
        }
      }
      updateVoiceFilterConfigs(voice, sampleRate);
      break;
    }
    case RtOp::VoiceSetStaticBuffer: {
      voice.queueMode = false;
      voice.staticBufferId = cmd.argU32;
      voice.queueHead = 0u;
      voice.queueCount = 0u;
      voice.frameCursor = 0.0;
      voice.fadeRemaining = 0u;
      voice.seekPending = false;
      voice.state = DXCA_VOICE_INITIAL;
      voice.lastLifecycleSeq = cmd.sequenceId;
      break;
    }
    case RtOp::VoiceQueueBuffer: {
      voice.queueMode = true;
      voice.staticBufferId = 0u;
      if (voice.queueCount < kMaxVoiceQueue) {
        const uint32_t tail = (voice.queueHead + voice.queueCount) % kMaxVoiceQueue;
        voice.queue[tail] = QueueEntry{cmd.argU32, cmd.argSeq};
        ++voice.queueCount;
      }
      break;
    }
    case RtOp::VoiceSeek: {
      voice.lastLifecycleSeq = cmd.sequenceId;
      voice.seekPending = true;
      const uint32_t activeBuf = voice.queueMode
                                     ? (voice.queueCount > 0u ? voice.queue[voice.queueHead].bufferId : 0u)
                                     : voice.staticBufferId;
      double targetFrame = static_cast<double>(cmd.argU64);
      if (activeBuf > 0u && activeBuf < kMaxBuffers && buffers_[activeBuf].valid != 0u) {
        const double maxF = static_cast<double>(buffers_[activeBuf].frameCount);
        if (targetFrame >= maxF) {
          targetFrame = maxF > 0.0 ? (maxF - 1.0) : 0.0;
        }
      }
      voice.frameCursor = targetFrame;
      break;
    }
    case RtOp::VoicePlay: {
      voice.allocated = true;
      voice.lastLifecycleSeq = cmd.sequenceId;
      voice.fadeRemaining = 0u;
      if (voice.state == DXCA_VOICE_STOPPED && !voice.seekPending) {
        voice.frameCursor = 0.0;
      }
      voice.seekPending = false;
      if (voice.queueMode) {
        if (voice.queueCount > 0u) {
          voice.state = DXCA_VOICE_PLAYING;
        } else {
          voice.state = DXCA_VOICE_STOPPED;
        }
      } else if (voice.staticBufferId > 0u && voice.staticBufferId < kMaxBuffers &&
                 buffers_[voice.staticBufferId].valid != 0u &&
                 buffers_[voice.staticBufferId].frameCount > 0u) {
        voice.state = DXCA_VOICE_PLAYING;
      } else {
        voice.state = DXCA_VOICE_STOPPED;
      }
      break;
    }
    case RtOp::VoiceStop: {
      if (voice.state == DXCA_VOICE_PLAYING &&
          (std::fabs(voice.lastSampleL) > 1.0e-5f || std::fabs(voice.lastSampleR) > 1.0e-5f)) {
        voice.fadeRemaining = kFadeOutSamples;
      }
      voice.lastLifecycleSeq = cmd.sequenceId;
      voice.frameCursor = 0.0;
      voice.seekPending = false;
      voice.state = DXCA_VOICE_STOPPED;
      if (voice.queueMode && voice.queueCount > 0u) {
        const uint32_t lastIdx = (voice.queueHead + voice.queueCount - 1u) % kMaxVoiceQueue;
        if (voice.queue[lastIdx].queueSeq > voice.buffersProcessed) {
          voice.buffersProcessed = voice.queue[lastIdx].queueSeq;
        }
        voice.queueHead = 0u;
        voice.queueCount = 0u;
      }
      break;
    }
    case RtOp::VoicePause: {
      voice.lastLifecycleSeq = cmd.sequenceId;
      if (voice.state == DXCA_VOICE_PLAYING) {
        voice.state = DXCA_VOICE_PAUSED;
      }
      break;
    }
    case RtOp::VoiceRewind: {
      voice.lastLifecycleSeq = cmd.sequenceId;
      voice.frameCursor = 0.0;
      voice.fadeRemaining = 0u;
      voice.seekPending = false;
      voice.state = DXCA_VOICE_INITIAL;
      break;
    }
    case RtOp::SetListener:
    case RtOp::SetGlobalModel:
    case RtOp::SetEfxEffect:
    case RtOp::SetEfxFilter:
    case RtOp::SetEfxSlot:
    case RtOp::BindBuffer:
    case RtOp::UnbindBuffer:
    case RtOp::BatchBegin:
    case RtOp::BatchEnd:
      break;
  }
}

float MixerRt::computeDistanceGain(const VoiceSlot& voice, float dist) const noexcept {
  if (distanceModel_ == DXCA_DIST_NONE || voice.rolloff <= 0.0f) {
    return static_cast<float>(
               dxca::generated::spatial_ca::computeDistanceGainMicro(distanceModel_, 0u, 1000u, 1000u, 0u)) *
           1.0e-6f;
  }
  const float ref = voice.refDist > 0.0f ? voice.refDist : 1.0e-4f;
  const float maxD = voice.maxDist >= ref ? voice.maxDist : ref;

  // Distance attenuation is scale-invariant in (dist, ref, max): normalize so the largest
  // coordinate lands near 900,000 units (~1e-6 relative precision across all world scales).
  const float maxCoord = std::max({dist, ref, maxD, 1.0e-3f});
  const double distScale = std::isfinite(maxCoord) ? (900000.0 / static_cast<double>(maxCoord)) : 1000.0;
  const uint64_t distUnits = static_cast<uint64_t>(
      std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(dist, distScale, 0)));
  const uint64_t refUnits = static_cast<uint64_t>(
      std::max<int64_t>(1, dxca::efx_ir::quantizeFiniteI64(ref, distScale, 1000)));
  const uint64_t maxUnits = static_cast<uint64_t>(
      std::max<int64_t>(static_cast<int64_t>(refUnits),
                        dxca::efx_ir::quantizeFiniteI64(maxD, distScale, 900000)));
  const uint64_t rolloffMicro = static_cast<uint64_t>(
      std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(voice.rolloff, 1.0e6, 0)));

  switch (distanceModel_) {
    case DXCA_DIST_INVERSE:
    case DXCA_DIST_INVERSE_CLAMPED:
    case DXCA_DIST_LINEAR:
    case DXCA_DIST_LINEAR_CLAMPED: {
      const uint32_t gainMicro = dxca::generated::spatial_ca::computeDistanceGainMicro(
          distanceModel_, distUnits, refUnits, maxUnits, rolloffMicro);
      return static_cast<float>(gainMicro) * 1.0e-6f;
    }
    case DXCA_DIST_EXPONENT:
    case DXCA_DIST_EXPONENT_CLAMPED: {
      const uint64_t clampedDistUnits =
          dxca::generated::spatial_ca::clampDistForModel(distanceModel_, distUnits, refUnits, maxUnits);
      const float d = std::max(1.0e-4f, static_cast<float>(clampedDistUnits) / static_cast<float>(distScale));
      const float g = std::pow(d / ref, -voice.rolloff);
      return std::isfinite(g) ? clampFloat(g, 0.0f, 16.0f) : 1.0f;
    }
    default:
      return 1.0f;
  }
}

float MixerRt::computeDopplerPitch(const VoiceSlot& voice) const noexcept {
  const float effSpeed =
      speedOfSound_ * (dopplerVelocity_ > 1.0e-4f ? dopplerVelocity_ : 1.0f);
  if (dopplerFactor_ <= 0.0f || effSpeed <= 1.0f) {
    return 1.0f;
  }
  const float lPosX = voice.sourceRelative != 0u ? 0.0f : listener_.pos[0];
  const float lPosY = voice.sourceRelative != 0u ? 0.0f : listener_.pos[1];
  const float lPosZ = voice.sourceRelative != 0u ? 0.0f : listener_.pos[2];

  const float slX = lPosX - voice.pos[0];
  const float slY = lPosY - voice.pos[1];
  const float slZ = lPosZ - voice.pos[2];
  const float magSq = slX * slX + slY * slY + slZ * slZ;
  if (magSq <= 1.0e-8f) {
    return 1.0f;
  }
  const float invMag = 1.0f / std::sqrt(magSq);
  const float nx = slX * invMag;
  const float ny = slY * invMag;
  const float nz = slZ * invMag;

  const float vL = nx * (voice.sourceRelative != 0u ? 0.0f : listener_.vel[0]) +
                   ny * (voice.sourceRelative != 0u ? 0.0f : listener_.vel[1]) +
                   nz * (voice.sourceRelative != 0u ? 0.0f : listener_.vel[2]);
  const float vS = nx * voice.vel[0] + ny * voice.vel[1] + nz * voice.vel[2];
  const double velScale = 100000000.0 / static_cast<double>(effSpeed);
  const uint64_t pitchNano = dxca::generated::spatial_ca::computeDopplerPitchNano(
      dxca::efx_ir::quantizeFiniteI64(effSpeed, velScale, 100000000),
      dxca::efx_ir::quantizeFiniteI64(dopplerFactor_, 1.0e6, 1000000),
      dxca::efx_ir::quantizeFiniteI64(vL, velScale, 0),
      dxca::efx_ir::quantizeFiniteI64(vS, velScale, 0));
  return static_cast<float>(static_cast<double>(pitchNano) * 1.0e-9);
}

void MixerRt::sampleVoice(const RtBufferView* buf,
                          double cursor,
                          bool wrapLoop,
                          float* outL,
                          float* outR) const noexcept {
  const uint32_t fc = buf->frameCount;
  if (fc == 0u || buf->interleavedSamples == nullptr) {
    *outL = 0.0f;
    *outR = 0.0f;
    return;
  }
  auto wrapIdx = [fc, wrapLoop](int64_t idx) noexcept -> uint32_t {
    return dxca::protocol::wrapResampleIndex(idx, fc, wrapLoop);
  };

  if (!std::isfinite(cursor) || cursor < 0.0) {
    cursor = 0.0;
  }
  const double maxCursor = static_cast<double>(fc);
  if (cursor >= maxCursor) {
    cursor = wrapLoop ? std::fmod(cursor, maxCursor) : (maxCursor - 1.0);
    if (!std::isfinite(cursor) || cursor < 0.0) {
      cursor = 0.0;
    }
  }
  const uint32_t i0 = wrapIdx(static_cast<int64_t>(cursor));
  const float frac = clampFloat(static_cast<float>(cursor - std::floor(cursor)), 0.0f, 1.0f);

  if (resamplerMode_ == DXCA_RESAMPLER_LINEAR) {
    const uint32_t i1 = wrapIdx(static_cast<int64_t>(i0) + 1);
    if (buf->channels == 1u) {
      const float s0 = buf->interleavedSamples[i0];
      const float s1 = buf->interleavedSamples[i1];
      *outL = s0 + (s1 - s0) * frac;
      *outR = *outL;
    } else {
      const float s0L = buf->interleavedSamples[i0 * 2u];
      const float s0R = buf->interleavedSamples[i0 * 2u + 1u];
      const float s1L = buf->interleavedSamples[i1 * 2u];
      const float s1R = buf->interleavedSamples[i1 * 2u + 1u];
      *outL = s0L + (s1L - s0L) * frac;
      *outR = s0R + (s1R - s0R) * frac;
    }
    return;
  }

  if (resamplerMode_ == DXCA_RESAMPLER_CUBIC) {
    const int64_t base = static_cast<int64_t>(i0);
    const uint32_t im1 = wrapIdx(base - 1);
    const uint32_t i1 = wrapIdx(base + 1);
    const uint32_t i2 = wrapIdx(base + 2);
    const float t = frac;
    const float t2 = t * t;
    const float t3 = t2 * t;
    auto catmull = [t, t2, t3](float y0, float y1, float y2, float y3) noexcept -> float {
      const float c0 = y1;
      const float c1 = 0.5f * (y2 - y0);
      const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
      const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
      return ((c3 * t3) + (c2 * t2) + (c1 * t) + c0);
    };
    if (buf->channels == 1u) {
      const float m = catmull(buf->interleavedSamples[im1], buf->interleavedSamples[i0],
                              buf->interleavedSamples[i1], buf->interleavedSamples[i2]);
      *outL = m;
      *outR = m;
    } else {
      *outL = catmull(buf->interleavedSamples[im1 * 2u], buf->interleavedSamples[i0 * 2u],
                      buf->interleavedSamples[i1 * 2u], buf->interleavedSamples[i2 * 2u]);
      *outR =
          catmull(buf->interleavedSamples[im1 * 2u + 1u], buf->interleavedSamples[i0 * 2u + 1u],
                  buf->interleavedSamples[i1 * 2u + 1u], buf->interleavedSamples[i2 * 2u + 1u]);
    }
    return;
  }

  // 8-tap windowed sinc resampler using precomputed 64-phase LUT.
  uint32_t phase = static_cast<uint32_t>(frac * static_cast<float>(kSincPhases) + 0.5f);
  if (phase >= kSincPhases) {
    phase = kSincPhases - 1u;
  }
  const auto& coeffs = sincLut_[phase];
  const int64_t base = static_cast<int64_t>(i0);
  if (buf->channels == 1u) {
    float acc = 0.0f;
    for (uint32_t k = 0u; k < kSincTaps; ++k) {
      acc += buf->interleavedSamples[wrapIdx(base + static_cast<int64_t>(k) - 3)] * coeffs[k];
    }
    *outL = acc;
    *outR = acc;
  } else {
    float accL = 0.0f;
    float accR = 0.0f;
    for (uint32_t k = 0u; k < kSincTaps; ++k) {
      const uint32_t sIdx = wrapIdx(base + static_cast<int64_t>(k) - 3);
      accL += buf->interleavedSamples[sIdx * 2u] * coeffs[k];
      accR += buf->interleavedSamples[sIdx * 2u + 1u] * coeffs[k];
    }
    *outL = accL;
    *outR = accR;
  }
}

void MixerRt::mixVoiceChunk(VoiceSlot& voice,
                            uint32_t chunkFrames,
                            uint32_t outputSampleRate,
                            const float* listenerForward,
                            const float* listenerUp,
                            const float* listenerRight,
                            float* dryStereo,
                            std::array<float*, kMaxAuxSlots>& auxPtrs,
                            const std::array<bool, kMaxAuxSlots>& auxActive) noexcept {
  if (!voice.allocated || outputSampleRate == 0u) {
    return;
  }

  if (voice.state != DXCA_VOICE_PLAYING) {
    if (voice.fadeRemaining > 0u) {
      const uint32_t fadeCount =
          chunkFrames < voice.fadeRemaining ? chunkFrames : voice.fadeRemaining;
      for (uint32_t i = 0u; i < fadeCount; ++i) {
        const float ratio = static_cast<float>(voice.fadeRemaining) /
                            static_cast<float>(kFadeOutSamples);
        dryStereo[i * 2u] += voice.lastSampleL * ratio;
        dryStereo[i * 2u + 1u] += voice.lastSampleR * ratio;
        --voice.fadeRemaining;
      }
      if (voice.fadeRemaining == 0u) {
        voice.lastSampleL = 0.0f;
        voice.lastSampleR = 0.0f;
      }
    }
    return;
  }

  const float dx = voice.pos[0] - (voice.sourceRelative != 0u ? 0.0f : listener_.pos[0]);
  const float dy = voice.pos[1] - (voice.sourceRelative != 0u ? 0.0f : listener_.pos[1]);
  const float dz = voice.pos[2] - (voice.sourceRelative != 0u ? 0.0f : listener_.pos[2]);
  const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);

  float coneGain = 1.0f;
  float coneHfGain = 1.0f;
  const float dirSq = voice.direction[0] * voice.direction[0] +
                      voice.direction[1] * voice.direction[1] +
                      voice.direction[2] * voice.direction[2];
  if (dist > 1.0e-5f && dirSq > 1.0e-6f &&
      (voice.coneInnerCos > -0.9999f || voice.coneOuterCos > -0.9999f)) {
    const float invDist = 1.0f / dist;
    const float invDir = 1.0f / std::sqrt(dirSq);
    // Direction vector is source -> listener opposite vector: (-dx, -dy, -dz) normalized.
    const float dotVal = clampFloat(
        (-dx * voice.direction[0] - dy * voice.direction[1] - dz * voice.direction[2]) *
            (invDist * invDir),
        -1.0f, 1.0f);
    if (dotVal >= voice.coneInnerCos) {
      coneGain = 1.0f;
      coneHfGain = 1.0f;
    } else if (dotVal <= voice.coneOuterCos) {
      coneGain = voice.coneOuterGain;
      coneHfGain = clampFloat(voice.coneOuterGainHf, 0.0f, 1.0f);
    } else {
      const float angle = std::acos(dotVal);
      const float innerAng = std::acos(clampFloat(voice.coneInnerCos, -1.0f, 1.0f));
      const float outerAng = std::acos(clampFloat(voice.coneOuterCos, -1.0f, 1.0f));
      const float span = outerAng - innerAng;
      const float t = span > 1.0e-5f ? clampFloat((angle - innerAng) / span, 0.0f, 1.0f) : 1.0f;
      coneGain = 1.0f + (voice.coneOuterGain - 1.0f) * t;
      coneHfGain = 1.0f + (clampFloat(voice.coneOuterGainHf, 0.0f, 1.0f) - 1.0f) * t;
    }
  }

  const float atten = computeDistanceGain(voice, dist);
  const float maxGain = voice.maxGain >= voice.minGain ? voice.maxGain : voice.minGain;
  const float totalGain = clampFloat(voice.gain * atten * coneGain, voice.minGain, maxGain);

  float pan = 0.0f;
  if (dist > 1.0e-5f) {
    const float invDist = 1.0f / dist;
    pan = clampFloat(
        (dx * listenerRight[0] + dy * listenerRight[1] + dz * listenerRight[2]) * invDist,
        -1.0f, 1.0f);
  }
  const float panBal = clampFloat(voice.pan, -1.0f, 1.0f);
  const float balL = panBal > 0.0f ? (1.0f - panBal) : 1.0f;
  const float balR = panBal < 0.0f ? (1.0f + panBal) : 1.0f;
  const float gainL = totalGain * (pan <= 0.0f ? 1.0f : std::cos(pan * (kPi * 0.5f))) * balL;
  const float gainR = totalGain * (pan >= 0.0f ? 1.0f : std::cos((-pan) * (kPi * 0.5f))) * balR;
  const float stGainL = totalGain * balL;
  const float stGainR = totalGain * balR;
  const float effPitch = voice.pitch * computeDopplerPitch(voice);

  const bool directActive = voice.directBiquad.active;
  const bool airAbsorbActive =
      ((voice.airAbsorptionFactor > 1.0e-4f) && (voice.sourceRelative == 0u) && (dist > voice.refDist)) ||
      (coneHfGain < 0.999f);
  const float srAirScale = 48000.0f / static_cast<float>(std::max<uint32_t>(outputSampleRate, 8000u));
  const float distAirAlpha =
      ((voice.airAbsorptionFactor > 1.0e-4f) && (voice.sourceRelative == 0u) && (dist > voice.refDist))
          ? clampFloat(1.0f - std::exp(-0.0025f * voice.airAbsorptionFactor * (dist - voice.refDist) * srAirScale),
                       0.0f, 0.92f)
          : 0.0f;
  const float coneAirAlpha =
      (coneHfGain < 0.999f) ? clampFloat(std::pow(1.0f - coneHfGain, srAirScale), 0.0f, 0.92f) : 0.0f;
  const float airLpCoeff = airAbsorbActive ? std::max(distAirAlpha, coneAirAlpha) : 0.0f;
  const float auxRoomAtten =
      (voice.roomRolloffFactor > 1.0e-4f && voice.sourceRelative == 0u && dist > voice.refDist)
          ? clampFloat(voice.refDist / (voice.refDist + voice.roomRolloffFactor * (dist - voice.refDist)),
                       0.0f, 1.0f)
          : 1.0f;
  bool anyAuxActive = false;
  uint32_t sendSlotIdx[kMaxVoiceAuxSends] = {};
  bool sendEnabled[kMaxVoiceAuxSends] = {};
  for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
    const uint32_t sid = voice.auxSlotIds[s];
    if (sid > 0u && sid <= kMaxAuxSlots && auxActive[sid - 1u] && auxPtrs[sid - 1u] != nullptr) {
      sendSlotIdx[s] = sid - 1u;
      sendEnabled[s] = true;
      anyAuxActive = true;
    }
  }

  const uint32_t hrtfOn = hrtfMode_.load(std::memory_order_relaxed);
  const uint32_t profile = hrtfProfile_.load(std::memory_order_relaxed);
  const bool useHrir =
      (hrtfOn != 0u) && (voice.sourceRelative == 0u) &&
      (profile == DXCA_HRTF_PROFILE_KEMAR || profile == DXCA_HRTF_PROFILE_SOFA);
  const bool applyHrtf =
      !useHrir && (hrtfOn != 0u) && (voice.sourceRelative == 0u) && (std::fabs(pan) > 0.05f);

  HrirEntry hrirPair{};
  if (useHrir) {
    float azDeg = 0.0f;
    float elDeg = 0.0f;
    if (dist > 1.0e-5f) {
      const float invDist = 1.0f / dist;
      const float fwd = clampFloat(
          (dx * listenerForward[0] + dy * listenerForward[1] + dz * listenerForward[2]) * invDist,
          -1.0f, 1.0f);
      const float rgt = clampFloat(
          (dx * listenerRight[0] + dy * listenerRight[1] + dz * listenerRight[2]) * invDist,
          -1.0f, 1.0f);
      const float upv = clampFloat(
          (dx * listenerUp[0] + dy * listenerUp[1] + dz * listenerUp[2]) * invDist,
          -1.0f, 1.0f);
      azDeg = std::atan2(rgt, fwd) * (180.0f / kPi);
      const float horiz = std::sqrt(fwd * fwd + rgt * rgt);
      elDeg = std::atan2(upv, horiz) * (180.0f / kPi);
    }
    const HrirTable* custom = customHrirTable_.load(std::memory_order_acquire);
    const HrirTable* kemarOverride = defaultKemarOverride_.load(std::memory_order_acquire);
    const HrirTable* fallbackKemar = kemarOverride != nullptr ? kemarOverride : &defaultKemarTable_;
    const HrirTable* hrirTable =
        (profile == DXCA_HRTF_PROFILE_SOFA && custom != nullptr) ? custom : fallbackKemar;
    sampleHrirPair(*hrirTable, azDeg, elDeg, hrirPair);
  }

  // Fast inner path when linear resampler, no filters/aux/HRTF, and buffer fits the whole chunk.
  uint32_t initBufId = voice.queueMode
                           ? (voice.queueCount > 0u ? voice.queue[voice.queueHead].bufferId : 0u)
                           : voice.staticBufferId;
  if (resamplerMode_ == DXCA_RESAMPLER_LINEAR && !directActive && !airAbsorbActive && !anyAuxActive &&
      !applyHrtf && !useHrir && initBufId > 0u && initBufId < kMaxBuffers) {
    const RtBufferView* buf = &buffers_[initBufId];
    if (buf->valid != 0u && buf->interleavedSamples != nullptr && buf->frameCount > 1u &&
        (buf->channels == 1u || buf->channels == 2u)) {
      const double step =
          (static_cast<double>(buf->sampleRate) * static_cast<double>(effPitch)) /
          static_cast<double>(outputSampleRate);
      if (voice.frameCursor >= 0.0 &&
          voice.frameCursor + static_cast<double>(chunkFrames) * step + 1.0 <
              static_cast<double>(buf->frameCount)) {
        double cur = voice.frameCursor;
        const float* samples = buf->interleavedSamples;
        float lastL = 0.0f;
        float lastR = 0.0f;
        if (buf->channels == 1u) {
          for (uint32_t i = 0u; i < chunkFrames; ++i) {
            const uint32_t i0 = static_cast<uint32_t>(cur);
            const float frac = static_cast<float>(cur - static_cast<double>(i0));
            const float s0 = samples[i0];
            const float mono = s0 + (samples[i0 + 1u] - s0) * frac;
            lastL = mono * gainL;
            lastR = mono * gainR;
            dryStereo[i * 2u] += lastL;
            dryStereo[i * 2u + 1u] += lastR;
            cur += step;
          }
        } else {
          for (uint32_t i = 0u; i < chunkFrames; ++i) {
            const uint32_t i0 = static_cast<uint32_t>(cur);
            const float frac = static_cast<float>(cur - static_cast<double>(i0));
            const uint32_t idx0 = i0 * 2u;
            const float s0L = samples[idx0];
            const float s0R = samples[idx0 + 1u];
            lastL = (s0L + (samples[idx0 + 2u] - s0L) * frac) * stGainL;
            lastR = (s0R + (samples[idx0 + 3u] - s0R) * frac) * stGainR;
            dryStereo[i * 2u] += lastL;
            dryStereo[i * 2u + 1u] += lastR;
            cur += step;
          }
        }
        voice.frameCursor = cur;
        voice.lastSampleL = lastL;
        voice.lastSampleR = lastR;
        return;
      }
    }
  }

  for (uint32_t outIdx = 0u; outIdx < chunkFrames; ++outIdx) {
    uint32_t activeBufId = voice.queueMode
                               ? (voice.queueCount > 0u ? voice.queue[voice.queueHead].bufferId : 0u)
                               : voice.staticBufferId;
    if (activeBufId == 0u || activeBufId >= kMaxBuffers) {
      voice.seekPending = false;
      voice.state = DXCA_VOICE_STOPPED;
      break;
    }
    const RtBufferView* buf = &buffers_[activeBufId];
    if (buf->valid == 0u || buf->interleavedSamples == nullptr || buf->frameCount == 0u ||
        (buf->channels != 1u && buf->channels != 2u)) {
      voice.seekPending = false;
      voice.state = DXCA_VOICE_STOPPED;
      break;
    }

    if (!std::isfinite(voice.frameCursor) || voice.frameCursor < 0.0) {
      voice.frameCursor = 0.0;
    }
    if (voice.frameCursor >= static_cast<double>(buf->frameCount)) {
      if (voice.queueMode && voice.looping != 0u && voice.queueCount == 1u) {
        // Infinite loop on single queued head buffer (XAudio2 XAUDIO2_LOOP_INFINITE / OpenAL single-buffer queue loop).
        voice.frameCursor = std::fmod(voice.frameCursor, static_cast<double>(buf->frameCount));
        if (!std::isfinite(voice.frameCursor) || voice.frameCursor < 0.0) {
          voice.frameCursor = 0.0;
        }
      } else if (voice.queueMode) {
        bool queueStopped = false;
        while (voice.frameCursor >= static_cast<double>(buf->frameCount)) {
          const QueueEntry finished = voice.queue[voice.queueHead];
          if (finished.queueSeq > voice.buffersProcessed) {
            voice.buffersProcessed = finished.queueSeq;
          }
          voice.frameCursor -= static_cast<double>(buf->frameCount);
          voice.queueHead = (voice.queueHead + 1u) % kMaxVoiceQueue;
          --voice.queueCount;
          if (voice.queueCount == 0u) {
            voice.frameCursor = 0.0;
            voice.seekPending = false;
            voice.state = DXCA_VOICE_STOPPED;
            queueStopped = true;
            break;
          }
          activeBufId = voice.queue[voice.queueHead].bufferId;
          if (activeBufId == 0u || activeBufId >= kMaxBuffers) {
            voice.frameCursor = 0.0;
            voice.seekPending = false;
            voice.state = DXCA_VOICE_STOPPED;
            queueStopped = true;
            break;
          }
          buf = &buffers_[activeBufId];
          if (buf->valid == 0u || buf->interleavedSamples == nullptr || buf->frameCount == 0u ||
              (buf->channels != 1u && buf->channels != 2u)) {
            voice.frameCursor = 0.0;
            voice.seekPending = false;
            voice.state = DXCA_VOICE_STOPPED;
            queueStopped = true;
            break;
          }
        }
        if (queueStopped) {
          break;
        }
      } else if (voice.looping != 0u) {
        voice.frameCursor = std::fmod(voice.frameCursor, static_cast<double>(buf->frameCount));
        if (!std::isfinite(voice.frameCursor) || voice.frameCursor < 0.0) {
          voice.frameCursor = 0.0;
        }
      } else {
        voice.frameCursor = 0.0;
        voice.seekPending = false;
        voice.state = DXCA_VOICE_STOPPED;
        break;
      }
    }

    float rawL = 0.0f;
    float rawR = 0.0f;
    const bool wrapSample =
        (voice.looping != 0u) && (!voice.queueMode || voice.queueCount == 1u);
    sampleVoice(buf, voice.frameCursor, wrapSample, &rawL, &rawR);

    float dryL = rawL * (buf->channels == 1u ? gainL : stGainL);
    float dryR = rawR * (buf->channels == 1u ? gainR : stGainR);

    if (useHrir) {
      // Feed unpanned mono signal into HRIR convolution; balL/balR applies balance once at output.
      const float monoIn = (buf->channels == 1u)
                               ? (rawL * totalGain)
                               : (0.5f * (rawL + rawR) * totalGain);
      constexpr uint32_t kHistSize = kHrirTaps * 2u;
      constexpr uint32_t kHistMask = kHistSize - 1u;
      const uint32_t wIdx = voice.hrirHistIdx_;
      voice.hrirHist_[wIdx] = flushDenormal(monoIn);
      float outL = 0.0f;
      float outR = 0.0f;
      const uint32_t delL = std::min<uint32_t>(hrirPair.delayL, kHrirTaps - 1u);
      const uint32_t delR = std::min<uint32_t>(hrirPair.delayR, kHrirTaps - 1u);
      for (uint32_t k = 0u; k < kHrirTaps; ++k) {
        const float sL = voice.hrirHist_[dxca::protocol::hrirHistoryReadIdx(wIdx, delL, k, kHrirTaps)];
        const float sR = voice.hrirHist_[dxca::protocol::hrirHistoryReadIdx(wIdx, delR, k, kHrirTaps)];
        outL += sL * hrirPair.left[k];
        outR += sR * hrirPair.right[k];
      }
      voice.hrirHistIdx_ = (wIdx + 1u) & kHistMask;
      dryL = flushDenormal(outL) * balL;
      dryR = flushDenormal(outR) * balR;
    } else if (applyHrtf) {
      const float shadowMix = clampFloat(std::fabs(pan), 0.0f, 1.0f);
      const float lpfAlpha = 1.0f - 0.65f * shadowMix;
      const float farAtten = 1.0f - 0.30f * shadowMix;
      if (pan > 0.0f) {
        voice.hrtfShadowL = flushDenormal(voice.hrtfShadowL + lpfAlpha * (dryL - voice.hrtfShadowL));
        dryL = voice.hrtfShadowL * farAtten;
      } else {
        voice.hrtfShadowR = flushDenormal(voice.hrtfShadowR + lpfAlpha * (dryR - voice.hrtfShadowR));
        dryR = voice.hrtfShadowR * farAtten;
      }
    }

    if (directActive) {
      BiquadFilter& f = voice.directBiquad;
      const float xL = dryL;
      const float yL = flushDenormal(f.b0 * xL + f.z1L);
      f.z1L = flushDenormal(f.b1 * xL - f.a1 * yL + f.z2L);
      f.z2L = flushDenormal(f.b2 * xL - f.a2 * yL);
      dryL = yL;

      const float xR = dryR;
      const float yR = flushDenormal(f.b0 * xR + f.z1R);
      f.z1R = flushDenormal(f.b1 * xR - f.a1 * yR + f.z2R);
      f.z2R = flushDenormal(f.b2 * xR - f.a2 * yR);
      dryR = yR;
    }

    if (airAbsorbActive) {
      voice.airLpL = flushDenormal(voice.airLpL * airLpCoeff + dryL * (1.0f - airLpCoeff));
      voice.airLpR = flushDenormal(voice.airLpR * airLpCoeff + dryR * (1.0f - airLpCoeff));
      dryL = voice.airLpL;
      dryR = voice.airLpR;
    }

    dryStereo[outIdx * 2u] += dryL;
    dryStereo[outIdx * 2u + 1u] += dryR;
    voice.lastSampleL = dryL;
    voice.lastSampleR = dryR;

    if (anyAuxActive) {
      for (uint32_t s = 0u; s < kMaxVoiceAuxSends; ++s) {
        if (!sendEnabled[s]) {
          continue;
        }
        float sendL = rawL * (buf->channels == 1u ? gainL : stGainL) * auxRoomAtten;
        float sendR = rawR * (buf->channels == 1u ? gainR : stGainR) * auxRoomAtten;
        BiquadFilter& sf = voice.auxBiquads[s];
        if (sf.active) {
          const float xL = sendL;
          const float yL = flushDenormal(sf.b0 * xL + sf.z1L);
          sf.z1L = flushDenormal(sf.b1 * xL - sf.a1 * yL + sf.z2L);
          sf.z2L = flushDenormal(sf.b2 * xL - sf.a2 * yL);
          sendL = yL;

          const float xR = sendR;
          const float yR = flushDenormal(sf.b0 * xR + sf.z1R);
          sf.z1R = flushDenormal(sf.b1 * xR - sf.a1 * yR + sf.z2R);
          sf.z2R = flushDenormal(sf.b2 * xR - sf.a2 * yR);
          sendR = yR;
        }
        float* auxDst = auxPtrs[sendSlotIdx[s]];
        auxDst[outIdx * 2u] += sendL;
        auxDst[outIdx * 2u + 1u] += sendR;
      }
    }

    const double step = (static_cast<double>(buf->sampleRate) * static_cast<double>(effPitch)) /
                        static_cast<double>(outputSampleRate);
    voice.frameCursor += step;
  }

  if (voice.state != DXCA_VOICE_PLAYING &&
      (std::fabs(voice.lastSampleL) > 1.0e-5f || std::fabs(voice.lastSampleR) > 1.0e-5f)) {
    voice.fadeRemaining = kFadeOutSamples;
  }
}

void MixerRt::renderBlock(float* outStereo,
                          uint32_t frameCount,
                          uint32_t outputSampleRate,
                          DxcaSharedCursorSlot* cursorTable,
                          uint32_t cursorSlotCount) noexcept {
  if (!outStereo || frameCount == 0u) {
    return;
  }
  if (outputSampleRate == 0u) {
    outputSampleRate = 48000u;
  }
  if (!sincLutReady_) {
    buildSincLut();
  }
  if (outputSampleRate != lastSampleRate_) {
    lastSampleRate_ = outputSampleRate;
    refreshAllVoiceFilterConfigs(outputSampleRate);
  }

  uint32_t r = cmdReadIdx_.load(std::memory_order_relaxed);
  const uint32_t w = cmdWriteIdx_.load(std::memory_order_acquire);
  const uint32_t pending = (w - r) & (kRtCmdCapacity - 1u);
  uint32_t lastSafe = 0u;
  uint32_t batchDepth = 0u;
  for (uint32_t i = 0u; i < pending; ++i) {
    const uint32_t idx = (r + i) & (kRtCmdCapacity - 1u);
    const RtOp op = cmdRing_[idx].op;
    if (op == RtOp::BatchBegin) {
      ++batchDepth;
    } else if (op == RtOp::BatchEnd) {
      if (batchDepth > 0u) {
        --batchDepth;
      }
    }
    if (batchDepth == 0u) {
      lastSafe = i + 1u;
    }
  }
  const uint32_t toDrain =
      dxca::protocol::planBatchSafeDrainCount(pending, lastSafe, batchDepth, kRtCmdCapacity);
  for (uint32_t i = 0u; i < toDrain; ++i) {
    applyCommand(cmdRing_[r], outputSampleRate);
    r = (r + 1u) & (kRtCmdCapacity - 1u);
  }
  cmdReadIdx_.store(r, std::memory_order_release);

  float listenerForward[3] = {listener_.at[0], listener_.at[1], listener_.at[2]};
  float listenerUp[3] = {listener_.up[0], listener_.up[1], listener_.up[2]};
  normalizeVec3(listenerForward, 0.0f, 0.0f, -1.0f);
  normalizeVec3(listenerUp, 0.0f, 1.0f, 0.0f);
  float listenerRight[3] = {1.0f, 0.0f, 0.0f};
  computeListenerRight(listenerForward, listenerUp, listenerRight);
  {
    float qw = 1.0f;
    float qx = 0.0f;
    float qy = 0.0f;
    float qz = 0.0f;
    for (int attempt = 0; attempt < 4; ++attempt) {
      const uint32_t s1 = headQuatSeq_.load(std::memory_order_acquire);
      if ((s1 & 1u) != 0u) {
        continue;
      }
      const float candW = headQuatW_.load(std::memory_order_relaxed);
      const float candX = headQuatX_.load(std::memory_order_relaxed);
      const float candY = headQuatY_.load(std::memory_order_relaxed);
      const float candZ = headQuatZ_.load(std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_acquire);
      const uint32_t s2 = headQuatSeq_.load(std::memory_order_relaxed);
      if (dxca::protocol::seqReaderAccept(s1, s2)) {
        qw = candW;
        qx = candX;
        qy = candY;
        qz = candZ;
        break;
      }
    }
    const float qNormSq = qw * qw + qx * qx + qy * qy + qz * qz;
    if (std::isfinite(qNormSq) && qNormSq > 1.0e-6f &&
        (std::fabs(qw - 1.0f) > 1.0e-5f || std::fabs(qx) > 1.0e-5f ||
         std::fabs(qy) > 1.0e-5f || std::fabs(qz) > 1.0e-5f)) {
      const float invQ = 1.0f / std::sqrt(qNormSq);
      qw *= invQ;
      qx *= invQ;
      qy *= invQ;
      qz *= invQ;
      // Rotate head in the listener's local orthonormal basis (R0, U0, B0 = -F0)
      // so head yaw/pitch/roll stay body-relative regardless of world facing.
      const float b0[3] = {-listenerForward[0], -listenerForward[1], -listenerForward[2]};
      const float u0[3] = {
          listenerRight[1] * listenerForward[2] - listenerRight[2] * listenerForward[1],
          listenerRight[2] * listenerForward[0] - listenerRight[0] * listenerForward[2],
          listenerRight[0] * listenerForward[1] - listenerRight[1] * listenerForward[0],
      };
      float fLoc[3] = {0.0f, 0.0f, -1.0f};
      float uLoc[3] = {0.0f, 1.0f, 0.0f};
      rotateVecByQuat(qw, qx, qy, qz, fLoc);
      rotateVecByQuat(qw, qx, qy, qz, uLoc);
      for (int c = 0; c < 3; ++c) {
        listenerForward[c] = fLoc[0] * listenerRight[c] + fLoc[1] * u0[c] + fLoc[2] * b0[c];
        listenerUp[c] = uLoc[0] * listenerRight[c] + uLoc[1] * u0[c] + uLoc[2] * b0[c];
      }
      computeListenerRight(listenerForward, listenerUp, listenerRight);
    }
  }

  std::array<bool, kMaxAuxSlots> auxActive{};
  for (uint32_t s = 0u; s < kMaxAuxSlots; ++s) {
    if (eaxEnabled_ == 0u && isEaxAuxSlotId(s + 1u)) {
      continue;
    }
    const uint32_t eid = auxSlots_[s].effectId;
    if (eid > 0u && eid < kMaxEfxEffects &&
        effects_[eid].effectType != DXCA_EFX_EFFECT_NULL && auxSlots_[s].gain > 1.0e-5f) {
      auxActive[s] = true;
    }
  }

  std::array<float*, kMaxAuxSlots> auxPtrs{};
  for (uint32_t s = 0u; s < kMaxAuxSlots; ++s) {
    auxPtrs[s] = auxActive[s] ? auxStorage_[s].data() : nullptr;
  }

  uint32_t frameOffset = 0u;
  while (frameOffset < frameCount) {
    const uint32_t chunkFrames =
        (frameCount - frameOffset) < kMixChunkFrames ? (frameCount - frameOffset) : kMixChunkFrames;
    float* dryChunk = outStereo + frameOffset * 2u;
    for (uint32_t i = 0u; i < chunkFrames * 2u; ++i) {
      dryChunk[i] = 0.0f;
    }
    for (uint32_t s = 0u; s < kMaxAuxSlots; ++s) {
      if (auxActive[s]) {
        for (uint32_t i = 0u; i < chunkFrames * 2u; ++i) {
          auxStorage_[s][i] = 0.0f;
        }
      }
    }

    uint32_t playingVoices = 0u;
    for (uint32_t v = 1u; v < kMaxVoices; ++v) {
      if (voices_[v].allocated &&
          (voices_[v].state == DXCA_VOICE_PLAYING || voices_[v].fadeRemaining > 0u)) {
        if (voices_[v].state == DXCA_VOICE_PLAYING) {
          ++playingVoices;
        }
        mixVoiceChunk(voices_[v], chunkFrames, outputSampleRate, listenerForward, listenerUp,
                      listenerRight, dryChunk, auxPtrs, auxActive);
      }
    }
    if (frameOffset == 0u) {
      activeVoiceCount_.store(playingVoices, std::memory_order_relaxed);
    }

    for (uint32_t s = 0u; s < kMaxAuxSlots; ++s) {
      if (!auxActive[s]) {
        continue;
      }
      const uint32_t eid = auxSlots_[s].effectId;
      if (eid == 0u || eid >= kMaxEfxEffects || effects_[eid].effectType == DXCA_EFX_EFFECT_NULL) {
        continue;
      }
      if (effects_[eid].effectType == DXCA_EFX_EFFECT_REVERB ||
          effects_[eid].effectType == DXCA_EFX_EFFECT_EAXREVERB) {
        reverbStates_[s].processBlock(auxStorage_[s].data(), dryChunk, chunkFrames, outputSampleRate,
                                      effects_[eid], auxSlots_[s].gain);
      } else {
        auxEffectStates_[s].processBlock(auxStorage_[s].data(), dryChunk, chunkFrames, outputSampleRate,
                                         effects_[eid], auxSlots_[s].gain);
      }
    }

    const float masterGain = listener_.gain;
    float sumL = 0.0f;
    float sumR = 0.0f;
    for (uint32_t i = 0u; i < chunkFrames; ++i) {
      sumL += dryChunk[i * 2u] * masterGain;
      sumR += dryChunk[i * 2u + 1u] * masterGain;
    }
    const float invFrames = 1.0f / static_cast<float>(chunkFrames);
    const float prevDcL = dcEstL_;
    const float prevDcR = dcEstR_;
    const float meanL = sumL * invFrames;
    const float meanR = sumR * invFrames;
    // Clamp sub-Hz drift so pure AC waveforms never accumulate bias while real DC steps are tracked.
    constexpr float kDcAlpha = 0.04f;
    dcEstL_ = flushDenormal(prevDcL + kDcAlpha * (meanL - prevDcL));
    dcEstR_ = flushDenormal(prevDcR + kDcAlpha * (meanR - prevDcR));
    if (std::fabs(dcEstL_) < 1.0e-5f) {
      dcEstL_ = 0.0f;
    }
    if (std::fabs(dcEstR_) < 1.0e-5f) {
      dcEstR_ = 0.0f;
    }
    const float stepDcL = (dcEstL_ - prevDcL) * invFrames;
    const float stepDcR = (dcEstR_ - prevDcR) * invFrames;
    const uint32_t pendingFade = declickPendingFrames_.exchange(0u, std::memory_order_acq_rel);
    if (pendingFade > 0u) {
      declickFramesTotal_ = pendingFade;
      declickFramesRemaining_ = pendingFade;
    }
    const float focusTarget = focusTargetGain_.load(std::memory_order_relaxed);
    const bool fastUnityPath = (focusTarget == 1.0f) && (focusCurrentGain_ == 1.0f) &&
                               (declickFramesRemaining_ == 0u);

    float curDcL = prevDcL;
    float curDcR = prevDcR;
    if (fastUnityPath) {
      for (uint32_t i = 0u; i < chunkFrames; ++i) {
        curDcL += stepDcL;
        curDcR += stepDcR;
        const float valL = dryChunk[i * 2u] * masterGain - curDcL;
        const float valR = dryChunk[i * 2u + 1u] * masterGain - curDcR;
        dryChunk[i * 2u] = softClip(valL);
        dryChunk[i * 2u + 1u] = softClip(valR);
      }
    } else {
      const float rampStep = 1.0f / std::max(1.0f, static_cast<float>(outputSampleRate) * 0.02f);
      for (uint32_t i = 0u; i < chunkFrames; ++i) {
        curDcL += stepDcL;
        curDcR += stepDcR;
        const float valL = dryChunk[i * 2u] * masterGain - curDcL;
        const float valR = dryChunk[i * 2u + 1u] * masterGain - curDcR;

        if (focusCurrentGain_ < focusTarget) {
          focusCurrentGain_ = std::min(focusTarget, focusCurrentGain_ + rampStep);
        } else if (focusCurrentGain_ > focusTarget) {
          focusCurrentGain_ = std::max(focusTarget, focusCurrentGain_ - rampStep);
        }

        float fade = 1.0f;
        if (declickFramesRemaining_ > 0u && declickFramesTotal_ > 0u) {
          fade = 1.0f - static_cast<float>(declickFramesRemaining_) /
                            static_cast<float>(declickFramesTotal_);
          --declickFramesRemaining_;
        }

        const float totalOutGain = focusCurrentGain_ * fade;
        dryChunk[i * 2u] = softClip(valL * totalOutGain);
        dryChunk[i * 2u + 1u] = softClip(valR * totalOutGain);
      }
    }

    frameOffset += chunkFrames;
  }

  writeTapStereo(outStereo, frameCount);

  const uint64_t nextEpoch = completedRenderEpoch_.load(std::memory_order_relaxed) + 1u;
  completedRenderEpoch_.store(nextEpoch, std::memory_order_release);

  const uint32_t underruns = static_cast<uint32_t>(underrunCount_.load(std::memory_order_relaxed));
  if (cursorTable && cursorSlotCount > 0u) {
    atomicPublishCursor(&cursorTable[0], nextEpoch, 0u, 0u, 0u, DXCA_VOICE_INITIAL, 0u, underruns);
    const uint32_t limit = cursorSlotCount < kMaxVoices ? cursorSlotCount : kMaxVoices;
    for (uint32_t v = 1u; v < limit; ++v) {
      const VoiceSlot& voice = voices_[v];
      if (!voice.allocated) {
        if (__atomic_load_n(&cursorTable[v].voiceState, __ATOMIC_RELAXED) != DXCA_VOICE_INITIAL) {
          atomicPublishCursor(&cursorTable[v], nextEpoch, 0u, 0u, 0u, DXCA_VOICE_INITIAL, 0u,
                              underruns);
        }
        continue;
      }
      uint64_t playBytes = 0u;
      uint64_t writeSafeBytes = 0u;
      const uint32_t activeBuf =
          voice.queueMode ? (voice.queueCount > 0u ? voice.queue[voice.queueHead].bufferId : 0u)
                          : voice.staticBufferId;
      if (activeBuf > 0u && activeBuf < kMaxBuffers && buffers_[activeBuf].valid != 0u) {
        const RtBufferView& buf = buffers_[activeBuf];
        const double safeCursor =
            (std::isfinite(voice.frameCursor) && voice.frameCursor > 0.0) ? voice.frameCursor : 0.0;
        const auto curFrame = static_cast<uint64_t>(safeCursor);
        playBytes = curFrame * buf.bytesPerFrame;
        if (playBytes > buf.byteSize) {
          playBytes = buf.byteSize;
        }
        if (buf.byteSize > 0u && buf.bytesPerFrame > 0u) {
          playBytes %= buf.byteSize;
          if (voice.state == DXCA_VOICE_PLAYING) {
            const float effPitch = voice.pitch * computeDopplerPitch(voice);
            const double ratio =
                (outputSampleRate > 0u)
                    ? ((static_cast<double>(buf.sampleRate) * static_cast<double>(effPitch)) /
                       static_cast<double>(outputSampleRate))
                    : 1.0;
            uint64_t leadFrames = static_cast<uint64_t>(
                std::ceil(static_cast<double>(frameCount) * (ratio > 0.0 ? ratio : 1.0)));
            if (leadFrames == 0u) {
              leadFrames = 1u;
            }
            uint64_t leadBytes = leadFrames * buf.bytesPerFrame;
            if (buf.byteSize > buf.bytesPerFrame && leadBytes >= buf.byteSize) {
              leadBytes = buf.byteSize - buf.bytesPerFrame;
            }
            writeSafeBytes = (playBytes + leadBytes) % buf.byteSize;
          } else {
            writeSafeBytes = playBytes;
          }
        }
      }
      atomicPublishCursor(&cursorTable[v], nextEpoch, playBytes, writeSafeBytes,
                          voice.buffersProcessed, voice.state, voice.lastLifecycleSeq, underruns);
    }
  }
}

void MixerRt::setHeadTrackQuaternion(float w, float x, float y, float z) noexcept {
  if (!std::isfinite(w) || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
    return;
  }
  const uint32_t s = headQuatSeq_.load(std::memory_order_relaxed);
  headQuatSeq_.store(s + 1u, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  headQuatW_.store(w, std::memory_order_relaxed);
  headQuatX_.store(x, std::memory_order_relaxed);
  headQuatY_.store(y, std::memory_order_relaxed);
  headQuatZ_.store(z, std::memory_order_relaxed);
  headQuatSeq_.store(s + 2u, std::memory_order_release);
}

void MixerRt::setFocusGain(float gain) noexcept {
  const float clamped = std::isfinite(gain) ? std::clamp(gain, 0.0f, 1.0f) : 1.0f;
  focusTargetGain_.store(clamped, std::memory_order_release);
}

}  // namespace dxca::dsp
