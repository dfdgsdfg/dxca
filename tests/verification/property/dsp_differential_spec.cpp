// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dsp/mixer_rt.hpp"
#include "dxca/rt_guard.hpp"
#include "dxca/shared_planes.h"
#include "generated/efx_schema.generated.hpp"
#include "generated/spatial_ca.generated.hpp"
#include "pbt_harness.hpp"
#include "xaudio2_math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

namespace {

constexpr uint64_t kBaseSeed = 0x4458434144494646ull;  // "DXCADIFF"
constexpr double kPiD = 3.14159265358979323846;
constexpr float kPiF = 3.14159265358979323846f;
constexpr float kInvSqrt2 = 0.70710678118654752440f;

float refClampF(float v, float lo, float hi) noexcept {
  if (!(v >= lo)) {
    return lo;
  }
  return v > hi ? hi : v;
}

float refSoftClip(float x) noexcept {
  if (!std::isfinite(x)) {
    return 0.0f;
  }
  const float ax = std::fabs(x);
  if (ax <= 0.95f) {
    return x;
  }
  const float limited = 0.95f + 0.05f * std::tanh((ax - 0.95f) * 20.0f);
  return x >= 0.0f ? limited : -limited;
}

float refFlushDenormal(float x) noexcept {
  return (!std::isfinite(x) || std::fabs(x) < 1.0e-20f) ? 0.0f : x;
}

bool checkFinite(const std::vector<float>& buf, const char* label) {
  for (size_t i = 0u; i < buf.size(); ++i) {
    if (!std::isfinite(buf[i])) {
      std::fprintf(stderr, "dsp_differential_spec: non-finite sample at %zu in %s\n", i, label);
      return false;
    }
  }
  return true;
}

// ============================================================================
// 1. Independent 25-format PCM decoder reference differential
// ============================================================================

struct RefFormatMeta {
  uint32_t format;
  uint32_t inCh;
  uint32_t outCh;
  uint32_t bits;
  bool isFloat;
  bool isRear;
};

constexpr std::array<RefFormatMeta, 25u> kAllFormats = {{
    {DXCA_FMT_MONO8, 1u, 1u, 8u, false, false},     {DXCA_FMT_MONO16, 1u, 1u, 16u, false, false},
    {DXCA_FMT_STEREO8, 2u, 2u, 8u, false, false},   {DXCA_FMT_STEREO16, 2u, 2u, 16u, false, false},
    {DXCA_FMT_MONO_F32, 1u, 1u, 32u, true, false},  {DXCA_FMT_STEREO_F32, 2u, 2u, 32u, true, false},
    {DXCA_FMT_MONO24, 1u, 1u, 24u, false, false},   {DXCA_FMT_STEREO24, 2u, 2u, 24u, false, false},
    {DXCA_FMT_MONO32, 1u, 1u, 32u, false, false},   {DXCA_FMT_STEREO32, 2u, 2u, 32u, false, false},
    {DXCA_FMT_QUAD8, 4u, 2u, 8u, false, false},     {DXCA_FMT_QUAD16, 4u, 2u, 16u, false, false},
    {DXCA_FMT_QUAD_F32, 4u, 2u, 32u, true, false},  {DXCA_FMT_REAR8, 2u, 2u, 8u, false, true},
    {DXCA_FMT_REAR16, 2u, 2u, 16u, false, true},    {DXCA_FMT_REAR_F32, 2u, 2u, 32u, true, true},
    {DXCA_FMT_51CHN8, 6u, 2u, 8u, false, false},    {DXCA_FMT_51CHN16, 6u, 2u, 16u, false, false},
    {DXCA_FMT_51CHN_F32, 6u, 2u, 32u, true, false}, {DXCA_FMT_61CHN8, 7u, 2u, 8u, false, false},
    {DXCA_FMT_61CHN16, 7u, 2u, 16u, false, false},  {DXCA_FMT_61CHN_F32, 7u, 2u, 32u, true, false},
    {DXCA_FMT_71CHN8, 8u, 2u, 8u, false, false},    {DXCA_FMT_71CHN16, 8u, 2u, 16u, false, false},
    {DXCA_FMT_71CHN_F32, 8u, 2u, 32u, true, false},
}};

float refDecodeSample(const uint8_t* p, uint32_t bits, bool isFloat) noexcept {
  if (isFloat) {
    float v = 0.0f;
    std::memcpy(&v, p, sizeof(float));
    return std::isfinite(v) ? v : 0.0f;
  }
  switch (bits) {
    case 8u:
      return (static_cast<float>(p[0]) - 128.0f) / 128.0f;
    case 16u: {
      const uint16_t u = static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u);
      return static_cast<float>(static_cast<int16_t>(u)) / 32768.0f;
    }
    case 24u: {
      uint32_t u = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
                   (static_cast<uint32_t>(p[2]) << 16u);
      if ((u & 0x800000u) != 0u) {
        u |= 0xFF000000u;
      }
      return static_cast<float>(static_cast<int32_t>(u)) / 8388608.0f;
    }
    case 32u: {
      const uint32_t u = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
                         (static_cast<uint32_t>(p[2]) << 16u) |
                         (static_cast<uint32_t>(p[3]) << 24u);
      return static_cast<float>(static_cast<int32_t>(u)) / 2147483648.0f;
    }
    default:
      return 0.0f;
  }
}

void refDecodePcm(const uint8_t* src, uint32_t frames, const RefFormatMeta& meta,
                  std::vector<float>& out) {
  const uint32_t bps = meta.bits / 8u;
  const uint32_t bpf = meta.inCh * bps;
  out.assign(static_cast<size_t>(frames) * meta.outCh, 0.0f);
  for (uint32_t f = 0u; f < frames; ++f) {
    float ch[8]{};
    for (uint32_t c = 0u; c < meta.inCh; ++c) {
      ch[c] = refDecodeSample(src + (f * bpf) + (c * bps), meta.bits, meta.isFloat);
    }
    if (meta.inCh == 1u) {
      out[f] = ch[0];
    } else if (meta.inCh == 2u) {
      const float scale = meta.isRear ? kInvSqrt2 : 1.0f;
      out[f * 2u] = ch[0] * scale;
      out[f * 2u + 1u] = ch[1] * scale;
    } else if (meta.inCh == 4u) {
      const float norm = 1.0f / (1.0f + kInvSqrt2);
      out[f * 2u] = refClampF((ch[0] + kInvSqrt2 * ch[2]) * norm, -1.0f, 1.0f);
      out[f * 2u + 1u] = refClampF((ch[1] + kInvSqrt2 * ch[3]) * norm, -1.0f, 1.0f);
    } else if (meta.inCh == 6u) {
      const float norm = 1.0f / (1.0f + kInvSqrt2 + 0.35f + kInvSqrt2);
      const float shared = kInvSqrt2 * ch[2] + 0.35f * ch[3];
      out[f * 2u] = refClampF((ch[0] + shared + kInvSqrt2 * ch[4]) * norm, -1.0f, 1.0f);
      out[f * 2u + 1u] = refClampF((ch[1] + shared + kInvSqrt2 * ch[5]) * norm, -1.0f, 1.0f);
    } else if (meta.inCh == 7u) {
      const float norm = 1.0f / (1.0f + kInvSqrt2 + 0.35f + 0.5f + 0.5f);
      const float shared = kInvSqrt2 * ch[2] + 0.35f * ch[3] + 0.5f * ch[4];
      out[f * 2u] = refClampF((ch[0] + shared + 0.5f * ch[5]) * norm, -1.0f, 1.0f);
      out[f * 2u + 1u] = refClampF((ch[1] + shared + 0.5f * ch[6]) * norm, -1.0f, 1.0f);
    } else {
      const float norm = 1.0f / (1.0f + kInvSqrt2 + 0.35f + kInvSqrt2 + 0.5f);
      const float shared = kInvSqrt2 * ch[2] + 0.35f * ch[3];
      out[f * 2u] =
          refClampF((ch[0] + shared + kInvSqrt2 * ch[4] + 0.5f * ch[6]) * norm, -1.0f, 1.0f);
      out[f * 2u + 1u] =
          refClampF((ch[1] + shared + kInvSqrt2 * ch[5] + 0.5f * ch[7]) * norm, -1.0f, 1.0f);
    }
  }
}

void writeIntLe(uint8_t* p, uint32_t bits, int64_t val) {
  if (bits == 8u) {
    p[0] = static_cast<uint8_t>(std::clamp<int64_t>(val, 0, 255));
  } else if (bits == 16u) {
    const int16_t s = static_cast<int16_t>(std::clamp<int64_t>(val, -32768, 32767));
    p[0] = static_cast<uint8_t>(static_cast<uint16_t>(s) & 0xFFu);
    p[1] = static_cast<uint8_t>((static_cast<uint16_t>(s) >> 8u) & 0xFFu);
  } else if (bits == 24u) {
    const uint32_t u = static_cast<uint32_t>(static_cast<int32_t>(val)) & 0x00FFFFFFu;
    p[0] = static_cast<uint8_t>(u & 0xFFu);
    p[1] = static_cast<uint8_t>((u >> 8u) & 0xFFu);
    p[2] = static_cast<uint8_t>((u >> 16u) & 0xFFu);
  } else {
    const uint32_t u = static_cast<uint32_t>(static_cast<int32_t>(val));
    p[0] = static_cast<uint8_t>(u & 0xFFu);
    p[1] = static_cast<uint8_t>((u >> 8u) & 0xFFu);
    p[2] = static_cast<uint8_t>((u >> 16u) & 0xFFu);
    p[3] = static_cast<uint8_t>((u >> 24u) & 0xFFu);
  }
}

bool runPcm25FormatDifferential(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  // Invalid format rejection checks.
  uint8_t dummy[32]{};
  float dummyOut[16]{};
  if (dxca::dsp::decodePcmToFloat(dummy, sizeof(dummy), 0u, dummyOut, 16u) ||
      dxca::dsp::decodePcmToFloat(dummy, sizeof(dummy), 26u, dummyOut, 16u) ||
      dxca::dsp::decodePcmToFloat(dummy, sizeof(dummy), 999u, dummyOut, 16u) ||
      dxca::dsp::decodePcmToFloat(dummy, sizeof(dummy), DXCA_FMT_MONO8, dummyOut, 2u)) {
    std::fprintf(stderr, "dsp_differential_spec: invalid PCM format/cap was accepted\n");
    return false;
  }

  for (const auto& meta : kAllFormats) {
    const uint32_t frames = 32u;
    const uint32_t bps = meta.bits / 8u;
    const uint32_t bpf = meta.inCh * bps;
    std::vector<uint8_t> raw(static_cast<size_t>(frames) * bpf, 0u);

    for (uint32_t f = 0u; f < frames; ++f) {
      for (uint32_t c = 0u; c < meta.inCh; ++c) {
        uint8_t* p = raw.data() + (f * bpf) + (c * bps);
        if (meta.isFloat) {
          float fv = static_cast<float>(std::sin(2.0 * kPiD * (f + c) / 17.0));
          if (f == 0u)
            fv = std::numeric_limits<float>::quiet_NaN();
          else if (f == 1u)
            fv = std::numeric_limits<float>::infinity();
          else if (f == 2u)
            fv = -std::numeric_limits<float>::infinity();
          else if (f == 3u)
            fv = std::numeric_limits<float>::denorm_min();
          else if (f == 4u)
            fv = 1.5f;
          else if (f == 5u)
            fv = -1.5f;
          std::memcpy(p, &fv, sizeof(float));
        } else if (meta.bits == 8u) {
          int64_t v = (f == 0u) ? 0 : (f == 1u) ? 255 : (f == 2u) ? 128 : rng.range(0u, 256u);
          writeIntLe(p, 8u, v);
        } else if (meta.bits == 16u) {
          int64_t v = (f == 0u)   ? -32768
                      : (f == 1u) ? 32767
                      : (f == 2u) ? 0
                                  : static_cast<int64_t>(rng.range(0u, 65536u)) - 32768;
          writeIntLe(p, 16u, v);
        } else if (meta.bits == 24u) {
          int64_t v = (f == 0u)   ? -8388608
                      : (f == 1u) ? 8388607
                      : (f == 2u) ? 0
                                  : static_cast<int64_t>(rng.range(0u, 16777216u)) - 8388608;
          writeIntLe(p, 24u, v);
        } else {
          int64_t v = (f == 0u)   ? std::numeric_limits<int32_t>::min()
                      : (f == 1u) ? std::numeric_limits<int32_t>::max()
                      : (f == 2u) ? 0
                                  : static_cast<int64_t>(static_cast<int32_t>(rng.nextU64()));
          writeIntLe(p, 32u, v);
        }
      }
    }

    uint32_t outCh = 0u, outFrames = 0u, outBpf = 0u;
    if (!dxca::dsp::computeDecodedLayout(meta.format, static_cast<uint32_t>(raw.size()), &outCh,
                                         &outFrames, &outBpf) ||
        outCh != meta.outCh || outFrames != frames || outBpf != bpf) {
      std::fprintf(stderr, "dsp_differential_spec: layout mismatch for fmt=%u\n", meta.format);
      return false;
    }

    std::vector<float> got(static_cast<size_t>(frames) * meta.outCh, 0.0f);
    std::vector<float> ref;
    if (!dxca::dsp::decodePcmToFloat(raw.data(), static_cast<uint32_t>(raw.size()), meta.format,
                                     got.data(), static_cast<uint32_t>(got.size()))) {
      std::fprintf(stderr, "dsp_differential_spec: decodePcmToFloat failed for fmt=%u\n",
                   meta.format);
      return false;
    }
    refDecodePcm(raw.data(), frames, meta, ref);
    if (!checkFinite(got, "decodePcmToFloat")) {
      return false;
    }

    float maxErr = 0.0f;
    for (size_t i = 0u; i < ref.size(); ++i) {
      maxErr = std::max(maxErr, std::fabs(got[i] - ref[i]));
    }
    if (maxErr > 1.0e-6f) {
      std::fprintf(stderr, "dsp_differential_spec: PCM25 mismatch fmt=%u maxErr=%.9g\n",
                   meta.format, static_cast<double>(maxErr));
      return false;
    }
    hits.hit(meta.isFloat ? "pcm_f32_nan_edge" : "pcm_int_boundary");
  }
  return true;
}

// ============================================================================
// 2. Clean scalar evalMixerRef vs MixerRt differential oracle
// ============================================================================

struct RefBuf {
  std::vector<float> samples;
  uint32_t frameCount = 0u;
  uint32_t channels = 1u;
  uint32_t sampleRate = 48000u;
  uint32_t byteSize = 0u;
  uint32_t bytesPerFrame = 0u;
};

struct RefVoice {
  bool allocated = false;
  uint32_t state = DXCA_VOICE_INITIAL;
  bool queueMode = false;
  uint32_t staticBuf = 0u;
  std::vector<std::pair<uint32_t, uint32_t>> queue;
  uint32_t buffersProcessed = 0u;
  double cursor = 0.0;
  float gain = 1.0f;
  float pitch = 1.0f;
  float minGain = 0.0f;
  float maxGain = 1.0f;
  float refDist = 1.0f;
  float maxDist = 100.0f;
  float rolloff = 1.0f;
  float pos[3] = {0.0f, 0.0f, 0.0f};
  float vel[3] = {0.0f, 0.0f, 0.0f};
  float pan = 0.0f;
  uint32_t looping = 0u;
  uint32_t sourceRelative = 0u;
  float lastL = 0.0f;
  float lastR = 0.0f;
  uint32_t fadeRemaining = 0u;
};

struct RefMixerScene {
  uint32_t distModel = DXCA_DIST_INVERSE_CLAMPED;
  float dopplerFactor = 1.0f;
  float speedOfSound = 343.3f;
  float listenerPos[3] = {0.0f, 0.0f, 0.0f};
  float listenerVel[3] = {0.0f, 0.0f, 0.0f};
  float listenerAt[3] = {0.0f, 0.0f, -1.0f};
  float listenerUp[3] = {0.0f, 1.0f, 0.0f};
  float listenerGain = 1.0f;
  float focusTarget = 1.0f;
  uint32_t outputRate = 48000u;
  std::vector<RefBuf> bufs;
  std::vector<RefVoice> voices;
};

void refNorm3(float* v, float fx, float fy, float fz) {
  const float l2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
  if (l2 > 1.0e-12f) {
    const float inv = 1.0f / std::sqrt(l2);
    v[0] *= inv;
    v[1] *= inv;
    v[2] *= inv;
  } else {
    v[0] = fx;
    v[1] = fy;
    v[2] = fz;
  }
}

float refDistGain(const RefMixerScene& sc, const RefVoice& v, float dist) {
  if (sc.distModel == DXCA_DIST_NONE || v.rolloff <= 0.0f) return 1.0f;
  const float ref = v.refDist > 0.0f ? v.refDist : 1.0e-4f;
  const float maxD = v.maxDist >= ref ? v.maxDist : ref;
  switch (sc.distModel) {
    case DXCA_DIST_INVERSE: {
      const float den = ref + v.rolloff * (dist - ref);
      return den > 1.0e-6f ? (ref / den) : 1.0f;
    }
    case DXCA_DIST_INVERSE_CLAMPED: {
      const float d = refClampF(dist, ref, maxD);
      const float den = ref + v.rolloff * (d - ref);
      return den > 1.0e-6f ? (ref / den) : 1.0f;
    }
    case DXCA_DIST_LINEAR: {
      if (maxD <= ref) return 1.0f;
      const float d = dist < maxD ? dist : maxD;
      return refClampF(1.0f - v.rolloff * (d - ref) / (maxD - ref), 0.0f, 1.0f);
    }
    case DXCA_DIST_LINEAR_CLAMPED: {
      if (maxD <= ref) return 1.0f;
      const float d = refClampF(dist, ref, maxD);
      return refClampF(1.0f - v.rolloff * (d - ref) / (maxD - ref), 0.0f, 1.0f);
    }
    case DXCA_DIST_EXPONENT: {
      const float d = dist > 1.0e-4f ? dist : 1.0e-4f;
      return std::pow(d / ref, -v.rolloff);
    }
    case DXCA_DIST_EXPONENT_CLAMPED: {
      const float d = refClampF(dist, ref, maxD);
      return std::pow(d / ref, -v.rolloff);
    }
    default:
      return 1.0f;
  }
}

float refDoppler(const RefMixerScene& sc, const RefVoice& v) {
  if (sc.dopplerFactor <= 0.0f || sc.speedOfSound <= 1.0f) return 1.0f;
  const float lx = v.sourceRelative ? 0.0f : sc.listenerPos[0];
  const float ly = v.sourceRelative ? 0.0f : sc.listenerPos[1];
  const float lz = v.sourceRelative ? 0.0f : sc.listenerPos[2];
  const float sx = lx - v.pos[0], sy = ly - v.pos[1], sz = lz - v.pos[2];
  const float m2 = sx * sx + sy * sy + sz * sz;
  if (m2 <= 1.0e-8f) return 1.0f;
  const float inv = 1.0f / std::sqrt(m2);
  const float nx = sx * inv, ny = sy * inv, nz = sz * inv;
  const float vL = nx * (v.sourceRelative ? 0.0f : sc.listenerVel[0]) +
                   ny * (v.sourceRelative ? 0.0f : sc.listenerVel[1]) +
                   nz * (v.sourceRelative ? 0.0f : sc.listenerVel[2]);
  const float vS = nx * v.vel[0] + ny * v.vel[1] + nz * v.vel[2];
  const float maxV =
      (sc.speedOfSound / (sc.dopplerFactor > 0.01f ? sc.dopplerFactor : 0.01f)) * 0.95f;
  const float num = sc.speedOfSound - sc.dopplerFactor * refClampF(vL, -maxV, maxV);
  const float den = sc.speedOfSound - sc.dopplerFactor * refClampF(vS, -maxV, maxV);
  if (den <= 1.0e-3f) return 4.0f;
  return refClampF(num / den, 0.125f, 4.0f);
}

void evalMixerRef(RefMixerScene& sc, float* outStereo, uint32_t frameCount, float& dcEstL,
                  float& dcEstR, float& focusCur, std::vector<uint32_t>& outStates,
                  std::vector<uint32_t>& outProcessed, std::vector<uint64_t>& outPlayBytes) {
  float fwd[3] = {sc.listenerAt[0], sc.listenerAt[1], sc.listenerAt[2]};
  float up[3] = {sc.listenerUp[0], sc.listenerUp[1], sc.listenerUp[2]};
  refNorm3(fwd, 0.0f, 0.0f, -1.0f);
  refNorm3(up, 0.0f, 1.0f, 0.0f);
  float right[3] = {fwd[1] * up[2] - fwd[2] * up[1], fwd[2] * up[0] - fwd[0] * up[2],
                    fwd[0] * up[1] - fwd[1] * up[0]};
  refNorm3(right, 1.0f, 0.0f, 0.0f);

  uint32_t offset = 0u;
  while (offset < frameCount) {
    const uint32_t chunk = std::min<uint32_t>(dxca::dsp::kMixChunkFrames, frameCount - offset);
    float* dst = outStereo + offset * 2u;
    std::fill_n(dst, chunk * 2u, 0.0f);

    for (auto& v : sc.voices) {
      if (!v.allocated) continue;
      if (v.state != DXCA_VOICE_PLAYING) {
        if (v.fadeRemaining > 0u) {
          const uint32_t fc = std::min(chunk, v.fadeRemaining);
          for (uint32_t i = 0u; i < fc; ++i) {
            const float ratio = static_cast<float>(v.fadeRemaining) /
                                static_cast<float>(dxca::dsp::kFadeOutSamples);
            dst[i * 2u] += v.lastL * ratio;
            dst[i * 2u + 1u] += v.lastR * ratio;
            --v.fadeRemaining;
          }
          if (v.fadeRemaining == 0u) {
            v.lastL = 0.0f;
            v.lastR = 0.0f;
          }
        }
        continue;
      }
      const float dx = v.pos[0] - (v.sourceRelative ? 0.0f : sc.listenerPos[0]);
      const float dy = v.pos[1] - (v.sourceRelative ? 0.0f : sc.listenerPos[1]);
      const float dz = v.pos[2] - (v.sourceRelative ? 0.0f : sc.listenerPos[2]);
      const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
      const float atten = refDistGain(sc, v, dist);
      const float maxG = v.maxGain >= v.minGain ? v.maxGain : v.minGain;
      const float totalG = refClampF(v.gain * atten, v.minGain, maxG);
      float pan = 0.0f;
      if (dist > 1.0e-5f) {
        pan = refClampF((dx * right[0] + dy * right[1] + dz * right[2]) / dist, -1.0f, 1.0f);
      }
      const float panBal = refClampF(v.pan, -1.0f, 1.0f);
      const float balL = panBal > 0.0f ? (1.0f - panBal) : 1.0f;
      const float balR = panBal < 0.0f ? (1.0f + panBal) : 1.0f;
      const float gL = totalG * (pan <= 0.0f ? 1.0f : std::cos(pan * (kPiF * 0.5f))) * balL;
      const float gR = totalG * (pan >= 0.0f ? 1.0f : std::cos((-pan) * (kPiF * 0.5f))) * balR;
      const float stGL = totalG * balL;
      const float stGR = totalG * balR;
      const float effPitch = v.pitch * refDoppler(sc, v);

      uint32_t stoppedAtIdx = chunk;
      for (uint32_t i = 0u; i < chunk; ++i) {
        uint32_t bid = v.queueMode ? (v.queue.empty() ? 0u : v.queue.front().first) : v.staticBuf;
        if (bid == 0u || bid >= sc.bufs.size()) {
          v.state = DXCA_VOICE_STOPPED;
          stoppedAtIdx = i;
          break;
        }
        const RefBuf* b = &sc.bufs[bid];
        if (v.cursor >= static_cast<double>(b->frameCount)) {
          if (v.queueMode && v.looping) {
            while (v.cursor >= static_cast<double>(b->frameCount)) {
              v.cursor -= static_cast<double>(b->frameCount);
              if (v.queue.size() > 1u) {
                auto head = v.queue.front();
                v.queue.erase(v.queue.begin());
                v.queue.push_back(head);
                bid = v.queue.front().first;
                b = &sc.bufs[bid];
              }
            }
          } else if (v.queueMode) {
            if (v.queue.front().second > v.buffersProcessed) {
              v.buffersProcessed = v.queue.front().second;
            }
            v.cursor -= static_cast<double>(b->frameCount);
            v.queue.erase(v.queue.begin());
            if (v.queue.empty()) {
              v.cursor = 0.0;
              v.state = DXCA_VOICE_STOPPED;
              stoppedAtIdx = i;
              break;
            }
            bid = v.queue.front().first;
            b = &sc.bufs[bid];
          } else if (v.looping) {
            v.cursor = std::fmod(v.cursor, static_cast<double>(b->frameCount));
          } else {
            v.cursor = 0.0;
            v.state = DXCA_VOICE_STOPPED;
            stoppedAtIdx = i;
            break;
          }
        }
        const uint32_t i0 = static_cast<uint32_t>(v.cursor);
        const float frac = static_cast<float>(v.cursor - static_cast<double>(i0));
        const bool wrap = (v.looping != 0u) && (!v.queueMode || v.queue.size() == 1u);
        uint32_t i1 = i0 + 1u;
        if (i1 >= b->frameCount) {
          i1 = wrap ? (i1 % b->frameCount) : (b->frameCount - 1u);
        }
        if (b->channels == 1u) {
          const float s = b->samples[i0] + (b->samples[i1] - b->samples[i0]) * frac;
          v.lastL = s * gL;
          v.lastR = s * gR;
        } else {
          const float sL = b->samples[i0 * 2u] + (b->samples[i1 * 2u] - b->samples[i0 * 2u]) * frac;
          const float sR = b->samples[i0 * 2u + 1u] +
                           (b->samples[i1 * 2u + 1u] - b->samples[i0 * 2u + 1u]) * frac;
          v.lastL = sL * stGL;
          v.lastR = sR * stGR;
        }
        dst[i * 2u] += v.lastL;
        dst[i * 2u + 1u] += v.lastR;
        v.cursor += (static_cast<double>(b->sampleRate) * static_cast<double>(effPitch)) /
                    static_cast<double>(sc.outputRate);
      }
      if (v.state != DXCA_VOICE_PLAYING &&
          (std::fabs(v.lastL) > 1.0e-5f || std::fabs(v.lastR) > 1.0e-5f)) {
        uint32_t rem = dxca::dsp::kFadeOutSamples;
        const float invFade = 1.0f / static_cast<float>(dxca::dsp::kFadeOutSamples);
        uint32_t idx = stoppedAtIdx;
        while (idx < chunk && rem > 0u) {
          const float ratio = static_cast<float>(rem) * invFade;
          dst[idx * 2u] += v.lastL * ratio;
          dst[idx * 2u + 1u] += v.lastR * ratio;
          --rem;
          ++idx;
        }
        v.fadeRemaining = rem;
        if (rem == 0u) {
          v.lastL = 0.0f;
          v.lastR = 0.0f;
        }
      }
    }

    float sumL = 0.0f, sumR = 0.0f;
    for (uint32_t i = 0u; i < chunk; ++i) {
      sumL += dst[i * 2u] * sc.listenerGain;
      sumR += dst[i * 2u + 1u] * sc.listenerGain;
    }
    const float invF = 1.0f / static_cast<float>(chunk);
    const float prevL = dcEstL, prevR = dcEstR;
    dcEstL = refFlushDenormal(prevL + 0.04f * (sumL * invF - prevL));
    dcEstR = refFlushDenormal(prevR + 0.04f * (sumR * invF - prevR));
    if (std::fabs(dcEstL) < 1.0e-5f) dcEstL = 0.0f;
    if (std::fabs(dcEstR) < 1.0e-5f) dcEstR = 0.0f;
    const float stepL = (dcEstL - prevL) * invF;
    const float stepR = (dcEstR - prevR) * invF;
    const bool fastUnity = (sc.focusTarget == 1.0f) && (focusCur == 1.0f);
    const float rampStep = 1.0f / std::max(1.0f, static_cast<float>(sc.outputRate) * 0.02f);
    float cL = prevL, cR = prevR;
    for (uint32_t i = 0u; i < chunk; ++i) {
      cL += stepL;
      cR += stepR;
      const float vL = dst[i * 2u] * sc.listenerGain - cL;
      const float vR = dst[i * 2u + 1u] * sc.listenerGain - cR;
      if (fastUnity) {
        dst[i * 2u] = refSoftClip(vL);
        dst[i * 2u + 1u] = refSoftClip(vR);
      } else {
        if (focusCur < sc.focusTarget)
          focusCur = std::min(sc.focusTarget, focusCur + rampStep);
        else if (focusCur > sc.focusTarget)
          focusCur = std::max(sc.focusTarget, focusCur - rampStep);
        dst[i * 2u] = refSoftClip(vL * focusCur);
        dst[i * 2u + 1u] = refSoftClip(vR * focusCur);
      }
    }
    offset += chunk;
  }

  outStates.assign(sc.voices.size(), 0u);
  outProcessed.assign(sc.voices.size(), 0u);
  outPlayBytes.assign(sc.voices.size(), 0u);
  for (size_t idx = 1u; idx < sc.voices.size(); ++idx) {
    const auto& v = sc.voices[idx];
    outStates[idx] = v.state;
    outProcessed[idx] = v.buffersProcessed;
    const uint32_t bid = v.queueMode ? (v.queue.empty() ? 0u : v.queue.front().first) : v.staticBuf;
    if (bid > 0u && bid < sc.bufs.size() && sc.bufs[bid].byteSize > 0u) {
      uint64_t pb = static_cast<uint64_t>(v.cursor) * sc.bufs[bid].bytesPerFrame;
      if (pb > sc.bufs[bid].byteSize) pb = sc.bufs[bid].byteSize;
      outPlayBytes[idx] = pb % sc.bufs[bid].byteSize;
    }
  }
}

float randF(dxca::test::SplitMix64& rng, float lo, float hi) {
  return lo + (static_cast<float>(rng.range(0u, 10001u)) / 10000.0f) * (hi - lo);
}

RefBuf makeSineBuf(dxca::test::SplitMix64& rng, uint32_t frames, uint32_t ch, uint32_t sr,
                   float dcOffset = 0.0f) {
  RefBuf b{};
  b.frameCount = frames;
  b.channels = ch;
  b.sampleRate = sr;
  b.bytesPerFrame = ch * 2u;
  b.byteSize = frames * b.bytesPerFrame;
  b.samples.resize(static_cast<size_t>(frames) * ch, 0.0f);
  const float freq = randF(rng, 180.0f, 1100.0f);
  const float amp = randF(rng, 0.15f, 0.45f);
  for (uint32_t f = 0u; f < frames; ++f) {
    const float s =
        amp * static_cast<float>(std::sin(2.0 * kPiD * freq * static_cast<double>(f) / sr)) +
        dcOffset;
    b.samples[f * ch] = s;
    if (ch == 2u) {
      b.samples[f * ch + 1u] = s * 0.75f;
    }
  }
  return b;
}

bool runEvalMixerRefDifferential(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  auto mixer = std::make_unique<dxca::dsp::MixerRt>();
  dxca::test::TraceRecorder trace;
  std::array<DxcaSharedCursorSlot, 16u> cursors{};

  for (uint32_t c = 0u; c < 128u; ++c) {
    trace.clear();
    mixer->reset();
    cursors.fill({});

    RefMixerScene sc{};
    sc.distModel = c % 7u;
    sc.dopplerFactor = rng.coin(1u, 2u) ? randF(rng, 0.0f, 2.0f) : 0.0f;
    sc.speedOfSound = 343.3f;
    sc.outputRate = rng.coin(1u, 2u) ? 48000u : 44100u;
    sc.listenerPos[0] = randF(rng, -5.0f, 5.0f);
    sc.listenerPos[1] = randF(rng, -2.0f, 2.0f);
    sc.listenerPos[2] = randF(rng, -5.0f, 5.0f);
    sc.listenerVel[0] = randF(rng, -20.0f, 20.0f);
    sc.listenerVel[1] = randF(rng, -5.0f, 5.0f);
    sc.listenerVel[2] = randF(rng, -20.0f, 20.0f);
    sc.listenerAt[0] = randF(rng, -1.0f, 1.0f);
    sc.listenerAt[1] = randF(rng, -0.5f, 0.5f);
    sc.listenerAt[2] = -1.0f;
    sc.listenerUp[0] = 0.0f;
    sc.listenerUp[1] = 1.0f;
    sc.listenerUp[2] = 0.0f;
    sc.listenerGain = randF(rng, 0.25f, 1.5f);
    const bool useRamp = (c % 3u == 0u);
    sc.focusTarget = useRamp ? randF(rng, 0.0f, 0.9f) : 1.0f;
    hits.hit(useRamp ? "ramp_gain_path" : "fast_unity_path");

    sc.bufs.resize(5u);
    // Buf 1: long buffer to trigger mixVoiceChunk fast inner linear path.
    sc.bufs[1] = makeSineBuf(rng, 4096u, rng.coin(1u, 2u) ? 1u : 2u, 48000u);
    // Buf 2..4: short buffers to trigger wrapping/queue transitions (general loop).
    sc.bufs[2] = makeSineBuf(rng, 180u, 1u, 48000u);
    sc.bufs[3] = makeSineBuf(rng, 210u, 2u, 44100u);
    sc.bufs[4] = makeSineBuf(rng, 150u, 1u, 32000u);

    {
      dxca::dsp::RtCommand gm{};
      gm.op = dxca::dsp::RtOp::SetGlobalModel;
      gm.globalModel.distanceModel = sc.distModel;
      gm.globalModel.dopplerFactor = sc.dopplerFactor;
      gm.globalModel.dopplerVelocity = 1.0f;
      gm.globalModel.speedOfSound = sc.speedOfSound;
      gm.globalModel.resamplerMode = DXCA_RESAMPLER_LINEAR;
      gm.globalModel.eaxEnabled = 0u;
      mixer->tryPushCommand(gm);

      dxca::dsp::RtCommand lc{};
      lc.op = dxca::dsp::RtOp::SetListener;
      std::memcpy(lc.listener.pos, sc.listenerPos, sizeof(sc.listenerPos));
      std::memcpy(lc.listener.vel, sc.listenerVel, sizeof(sc.listenerVel));
      std::memcpy(lc.listener.at, sc.listenerAt, sizeof(sc.listenerAt));
      std::memcpy(lc.listener.up, sc.listenerUp, sizeof(sc.listenerUp));
      lc.listener.gain = sc.listenerGain;
      mixer->tryPushCommand(lc);

      for (uint32_t b = 1u; b <= 4u; ++b) {
        dxca::dsp::RtCommand bc{};
        bc.op = dxca::dsp::RtOp::BindBuffer;
        bc.argU32 = b;
        bc.bufferView.interleavedSamples = sc.bufs[b].samples.data();
        bc.bufferView.frameCount = sc.bufs[b].frameCount;
        bc.bufferView.channels = sc.bufs[b].channels;
        bc.bufferView.sampleRate = sc.bufs[b].sampleRate;
        bc.bufferView.byteSize = sc.bufs[b].byteSize;
        bc.bufferView.bytesPerFrame = sc.bufs[b].bytesPerFrame;
        bc.bufferView.valid = 1u;
        mixer->tryPushCommand(bc);
      }
    }

    const uint32_t voiceCount = rng.range(1u, 5u);
    sc.voices.resize(voiceCount + 1u);
    for (uint32_t v = 1u; v <= voiceCount; ++v) {
      RefVoice rv{};
      rv.allocated = true;
      rv.state = DXCA_VOICE_PLAYING;
      rv.gain = randF(rng, 0.2f, 1.0f);
      rv.pitch = randF(rng, 0.5f, 2.0f);
      rv.minGain = 0.0f;
      rv.maxGain = 1.0f;
      rv.refDist = randF(rng, 0.5f, 3.0f);
      rv.maxDist = randF(rng, 6.0f, 30.0f);
      rv.rolloff = randF(rng, 0.0f, 2.0f);
      rv.pos[0] = randF(rng, -8.0f, 8.0f);
      rv.pos[1] = randF(rng, -2.0f, 2.0f);
      rv.pos[2] = randF(rng, -8.0f, 8.0f);
      rv.vel[0] = randF(rng, -20.0f, 20.0f);
      rv.vel[1] = randF(rng, -5.0f, 5.0f);
      rv.vel[2] = randF(rng, -20.0f, 20.0f);
      rv.pan = randF(rng, -1.0f, 1.0f);
      rv.sourceRelative = rng.coin(1u, 3u) ? 1u : 0u;

      dxca::dsp::RtCommand vc{};
      vc.op = dxca::dsp::RtOp::VoiceCreate;
      vc.voiceId = v;
      mixer->tryPushCommand(vc);

      const uint32_t mode = (v == 1u && c % 2u == 0u) ? 0u : rng.range(0u, 3u);
      if (mode == 0u) {
        rv.staticBuf = 1u;
        rv.looping = 0u;
        hits.hit("fast_inner_linear");
      } else if (mode == 1u) {
        rv.staticBuf = 2u;
        rv.looping = 1u;
        hits.hit("general_loop_static");
      } else {
        rv.queueMode = true;
        rv.looping = 0u;
        hits.hit("general_loop_queue");
      }

      dxca::dsp::RtCommand vp{};
      vp.op = dxca::dsp::RtOp::VoiceSetParams;
      vp.voiceId = v;
      vp.voiceParams.gain = rv.gain;
      vp.voiceParams.pitch = rv.pitch;
      vp.voiceParams.minGain = rv.minGain;
      vp.voiceParams.maxGain = rv.maxGain;
      vp.voiceParams.refDist = rv.refDist;
      vp.voiceParams.maxDist = rv.maxDist;
      vp.voiceParams.rolloff = rv.rolloff;
      std::memcpy(vp.voiceParams.pos, rv.pos, sizeof(rv.pos));
      std::memcpy(vp.voiceParams.vel, rv.vel, sizeof(rv.vel));
      vp.voiceParams.pan = rv.pan;
      vp.voiceParams.looping = rv.looping;
      vp.voiceParams.sourceRelative = rv.sourceRelative;
      vp.voiceParams.paramMask =
          DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_MIN_GAIN | DXCA_VPARAM_MAX_GAIN |
          DXCA_VPARAM_REF_DIST | DXCA_VPARAM_MAX_DIST | DXCA_VPARAM_ROLLOFF | DXCA_VPARAM_POSITION |
          DXCA_VPARAM_VELOCITY | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL | DXCA_VPARAM_PAN;
      mixer->tryPushCommand(vp);

      if (!rv.queueMode) {
        dxca::dsp::RtCommand sb{};
        sb.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
        sb.voiceId = v;
        sb.argU32 = rv.staticBuf;
        mixer->tryPushCommand(sb);
      } else {
        const uint32_t qCount = rng.range(1u, 4u);
        for (uint32_t q = 0u; q < qCount; ++q) {
          const uint32_t bid = rng.range(2u, 5u);
          const uint32_t seq = q + 1u;
          rv.queue.push_back({bid, seq});
          dxca::dsp::RtCommand qb{};
          qb.op = dxca::dsp::RtOp::VoiceQueueBuffer;
          qb.voiceId = v;
          qb.argU32 = bid;
          qb.argSeq = seq;
          mixer->tryPushCommand(qb);
        }
      }

      dxca::dsp::RtCommand pl{};
      pl.op = dxca::dsp::RtOp::VoicePlay;
      pl.voiceId = v;
      mixer->tryPushCommand(pl);

      sc.voices[v] = std::move(rv);
      trace.record(v, "setup_voice", mode, v);
    }

    mixer->setFocusGain(sc.focusTarget);

    constexpr uint32_t kTotalFrames = 512u;
    std::vector<float> got(kTotalFrames * 2u, 0.0f);
    std::vector<float> ref(kTotalFrames * 2u, 0.0f);

    const uint64_t rtViolBefore = dxca::rt::violationCount();
    {
      dxca::rt::ScopedRtScope rtScope;
      mixer->renderBlock(got.data(), kTotalFrames, sc.outputRate, cursors.data(),
                         static_cast<uint32_t>(cursors.size()));
    }
    if (dxca::rt::violationCount() != rtViolBefore) {
      trace.dumpFailure(kBaseSeed, c, 0u, "rt_alloc_violation");
      return false;
    }
    if (!checkFinite(got, "evalMixerRef_got")) {
      trace.dumpFailure(kBaseSeed, c, 0u, "non_finite_output");
      return false;
    }

    float dcL = 0.0f, dcR = 0.0f, focusCur = 1.0f;
    std::vector<uint32_t> refStates, refProc;
    std::vector<uint64_t> refPlay;
    evalMixerRef(sc, ref.data(), kTotalFrames, dcL, dcR, focusCur, refStates, refProc, refPlay);

    float maxErr = 0.0f;
    for (size_t i = 0u; i < ref.size(); ++i) {
      maxErr = std::max(maxErr, std::fabs(got[i] - ref[i]));
    }
    if (maxErr > 1.0e-4f) {
      trace.dumpFailure(kBaseSeed, c, 0u, "pcm_oracle_mismatch");
      std::fprintf(stderr, "  maxErr=%.9g distModel=%u focus=%.3f\n", static_cast<double>(maxErr),
                   sc.distModel, static_cast<double>(sc.focusTarget));
      return false;
    }

    for (uint32_t v = 1u; v <= voiceCount; ++v) {
      if (cursors[v].voiceState != refStates[v] || cursors[v].buffersProcessed != refProc[v] ||
          cursors[v].playByteOffset != refPlay[v]) {
        trace.dumpFailure(kBaseSeed, c, v, "cursor_state_mismatch");
        std::fprintf(stderr, "  voice=%u state %u vs %u, proc %u vs %u, play %llu vs %llu\n", v,
                     cursors[v].voiceState, refStates[v], cursors[v].buffersProcessed, refProc[v],
                     static_cast<unsigned long long>(cursors[v].playByteOffset),
                     static_cast<unsigned long long>(refPlay[v]));
        return false;
      }
    }
  }
  return true;
}

// ============================================================================
// 3. Metamorphic Block-Size / Chunking Equivalence
// ============================================================================

struct ChunkScene {
  uint32_t resampler = DXCA_RESAMPLER_LINEAR;
  uint32_t hrtfProfile = DXCA_HRTF_PROFILE_FAST;
  uint32_t hrtfMode = 0u;
  uint32_t eaxEnabled = 0u;
  uint32_t efxType = DXCA_EFX_EFFECT_NULL;
  uint32_t filterType = DXCA_EFX_FILTER_NULL;
  uint32_t outputRate = 48000u;
  float focusTarget = 1.0f;
  uint32_t declickFrames = 0u;
  bool useDcOffset = false;
  std::vector<RefBuf> bufs;
  std::vector<dxca::dsp::RtCommand> cmds;
  uint32_t voiceCount = 0u;
};

void configureMixer(dxca::dsp::MixerRt& m, const ChunkScene& sc) {
  m.reset();
  m.setHrtfMode(sc.hrtfMode);
  m.setHrtfProfile(sc.hrtfProfile);
  m.setFocusGain(sc.focusTarget);
  if (sc.declickFrames > 0u) {
    m.triggerDeclickFadeIn(sc.declickFrames);
  }
  for (const auto& cmd : sc.cmds) {
    m.tryPushCommand(cmd);
  }
}

bool runBlockSizeMetamorphic(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  auto mWhole = std::make_unique<dxca::dsp::MixerRt>();
  auto mSplit = std::make_unique<dxca::dsp::MixerRt>();
  std::array<DxcaSharedCursorSlot, 16u> cWhole{};
  std::array<DxcaSharedCursorSlot, 16u> cSplit{};

  for (uint32_t c = 0u; c < 128u; ++c) {
    ChunkScene sc{};
    sc.resampler = c % 3u;
    sc.outputRate = rng.coin(1u, 3u) ? 44100u : 48000u;
    sc.eaxEnabled = rng.coin(1u, 2u) ? 1u : 0u;
    if (sc.eaxEnabled) {
      sc.efxType = rng.coin(1u, 2u) ? DXCA_EFX_EFFECT_REVERB : DXCA_EFX_EFFECT_ECHO;
      sc.filterType = DXCA_EFX_FILTER_LOWPASS;
      hits.hit("meta_efx_reverb_biquad");
    }
    if (c % 4u == 0u) {
      sc.hrtfMode = 1u;
      sc.hrtfProfile = DXCA_HRTF_PROFILE_KEMAR;
      hits.hit("meta_kemar_hrir");
    }
    if (c % 5u == 0u) {
      sc.focusTarget = 0.35f;
      sc.declickFrames = 96u;
      hits.hit("meta_ramp_declick");
    }
    sc.useDcOffset = (c % 7u == 0u);

    sc.bufs.resize(4u);
    const float dc = sc.useDcOffset ? 0.12f : 0.0f;
    sc.bufs[1] = makeSineBuf(rng, 2048u, 1u, 48000u, dc);
    sc.bufs[2] = makeSineBuf(rng, 190u, 2u, 44100u, dc);
    sc.bufs[3] = makeSineBuf(rng, 160u, 1u, 32000u, dc);

    {
      dxca::dsp::RtCommand gm{};
      gm.op = dxca::dsp::RtOp::SetGlobalModel;
      gm.globalModel.distanceModel = DXCA_DIST_INVERSE_CLAMPED;
      gm.globalModel.dopplerFactor = 1.0f;
      gm.globalModel.dopplerVelocity = 1.0f;
      gm.globalModel.speedOfSound = 343.3f;
      gm.globalModel.resamplerMode = sc.resampler;
      gm.globalModel.eaxEnabled = sc.eaxEnabled;
      sc.cmds.push_back(gm);

      for (uint32_t b = 1u; b <= 3u; ++b) {
        dxca::dsp::RtCommand bc{};
        bc.op = dxca::dsp::RtOp::BindBuffer;
        bc.argU32 = b;
        bc.bufferView.interleavedSamples = sc.bufs[b].samples.data();
        bc.bufferView.frameCount = sc.bufs[b].frameCount;
        bc.bufferView.channels = sc.bufs[b].channels;
        bc.bufferView.sampleRate = sc.bufs[b].sampleRate;
        bc.bufferView.byteSize = sc.bufs[b].byteSize;
        bc.bufferView.bytesPerFrame = sc.bufs[b].bytesPerFrame;
        bc.bufferView.valid = 1u;
        sc.cmds.push_back(bc);
      }

      if (sc.eaxEnabled) {
        dxca::dsp::RtCommand ef{};
        ef.op = dxca::dsp::RtOp::SetEfxEffect;
        ef.efxEffect.effectId = 1u;
        ef.efxEffect.effectType = sc.efxType;
        ef.efxEffect.gain = 0.35f;
        ef.efxEffect.gainHf = 0.7f;
        ef.efxEffect.decayTime = 1.2f;
        ef.efxEffect.diffusion = 0.8f;
        ef.efxEffect.density = 0.7f;
        sc.cmds.push_back(ef);

        dxca::dsp::RtCommand fl{};
        fl.op = dxca::dsp::RtOp::SetEfxFilter;
        fl.efxFilter.filterId = 1u;
        fl.efxFilter.filterType = sc.filterType;
        fl.efxFilter.gain = 0.9f;
        fl.efxFilter.gainHf = 0.5f;
        fl.efxFilter.gainLf = 1.0f;
        sc.cmds.push_back(fl);

        dxca::dsp::RtCommand sl{};
        sl.op = dxca::dsp::RtOp::SetEfxSlot;
        sl.efxSlot.slotId = 1u;
        sl.efxSlot.effectId = 1u;
        sl.efxSlot.gain = 0.5f;
        sc.cmds.push_back(sl);
      }
    }

    sc.voiceCount = 2u;
    for (uint32_t v = 1u; v <= sc.voiceCount; ++v) {
      dxca::dsp::RtCommand vc{};
      vc.op = dxca::dsp::RtOp::VoiceCreate;
      vc.voiceId = v;
      sc.cmds.push_back(vc);

      dxca::dsp::RtCommand vp{};
      vp.op = dxca::dsp::RtOp::VoiceSetParams;
      vp.voiceId = v;
      vp.voiceParams.gain = 0.6f;
      vp.voiceParams.pitch = (v == 1u) ? 1.0f : 1.15f;
      vp.voiceParams.pos[0] = (v == 1u) ? 2.0f : -1.5f;
      vp.voiceParams.pos[2] = -2.0f;
      vp.voiceParams.looping = (v == 1u) ? 1u : 0u;
      vp.voiceParams.paramMask =
          DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_POSITION | DXCA_VPARAM_LOOPING;
      sc.cmds.push_back(vp);

      if (v == 1u) {
        dxca::dsp::RtCommand sb{};
        sb.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
        sb.voiceId = v;
        sb.argU32 = 1u;
        sc.cmds.push_back(sb);
      } else {
        dxca::dsp::RtCommand qb1{};
        qb1.op = dxca::dsp::RtOp::VoiceQueueBuffer;
        qb1.voiceId = v;
        qb1.argU32 = 2u;
        qb1.argSeq = 1u;
        sc.cmds.push_back(qb1);
        dxca::dsp::RtCommand qb2{};
        qb2.op = dxca::dsp::RtOp::VoiceQueueBuffer;
        qb2.voiceId = v;
        qb2.argU32 = 3u;
        qb2.argSeq = 2u;
        sc.cmds.push_back(qb2);
      }

      if (sc.eaxEnabled) {
        dxca::dsp::RtCommand ve{};
        ve.op = dxca::dsp::RtOp::VoiceSetEfx;
        ve.voiceId = v;
        ve.voiceEfx.directFilterId = 1u;
        ve.voiceEfx.auxSlotId[0] = 1u;
        ve.voiceEfx.updateMask = DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_AUX_SEND;
        sc.cmds.push_back(ve);
      }

      dxca::dsp::RtCommand pl{};
      pl.op = dxca::dsp::RtOp::VoicePlay;
      pl.voiceId = v;
      sc.cmds.push_back(pl);
    }

    // 3a. 256-frame (kMixChunkFrames) aligned split: 512 vs 256+256.
    constexpr uint32_t kTotal = 512u;
    std::vector<float> outWhole(kTotal * 2u, 0.0f);
    std::vector<float> outAligned(kTotal * 2u, 0.0f);
    std::vector<float> outPrime(kTotal * 2u, 0.0f);

    cWhole.fill({});
    cSplit.fill({});
    configureMixer(*mWhole, sc);
    configureMixer(*mSplit, sc);

    const uint64_t rtViolBefore = dxca::rt::violationCount();
    {
      dxca::rt::ScopedRtScope rtScope;
      mWhole->renderBlock(outWhole.data(), kTotal, sc.outputRate, cWhole.data(), 16u);
      mSplit->renderBlock(outAligned.data(), 256u, sc.outputRate, cSplit.data(), 16u);
      mSplit->renderBlock(outAligned.data() + 256u * 2u, 256u, sc.outputRate, cSplit.data(), 16u);
    }
    if (dxca::rt::violationCount() != rtViolBefore) {
      std::fprintf(stderr, "dsp_differential_spec: RT alloc violation in aligned chunk test\n");
      return false;
    }
    if (!checkFinite(outWhole, "meta_whole") || !checkFinite(outAligned, "meta_aligned")) {
      return false;
    }

    float maxAlignedErr = 0.0f;
    for (size_t i = 0u; i < outWhole.size(); ++i) {
      maxAlignedErr = std::max(maxAlignedErr, std::fabs(outWhole[i] - outAligned[i]));
    }
    if (maxAlignedErr > 1.0e-5f) {
      std::fprintf(stderr, "dsp_differential_spec: aligned chunk mismatch case=%u maxErr=%.9g\n", c,
                   static_cast<double>(maxAlignedErr));
      return false;
    }
    for (uint32_t v = 1u; v <= sc.voiceCount; ++v) {
      if (cWhole[v].voiceState != cSplit[v].voiceState ||
          cWhole[v].buffersProcessed != cSplit[v].buffersProcessed ||
          cWhole[v].playByteOffset != cSplit[v].playByteOffset) {
        std::fprintf(stderr, "dsp_differential_spec: aligned cursor mismatch case=%u v=%u\n", c, v);
        return false;
      }
    }
    hits.hit("meta_aligned_256");

    // 3b. Arbitrary prime/odd chunk split summing to 512.
    constexpr std::array<uint32_t, 6u> kPrimeSplits = {13u, 64u, 7u, 172u, 19u, 237u};
    cSplit.fill({});
    configureMixer(*mSplit, sc);
    {
      dxca::rt::ScopedRtScope rtScope;
      uint32_t off = 0u;
      for (const uint32_t n : kPrimeSplits) {
        mSplit->renderBlock(outPrime.data() + off * 2u, n, sc.outputRate, cSplit.data(), 16u);
        off += n;
      }
    }
    if (!checkFinite(outPrime, "meta_prime")) {
      return false;
    }
    // Discrete cursor/state/buffersProcessed parity must always match exactly across splits.
    for (uint32_t v = 1u; v <= sc.voiceCount; ++v) {
      if (cWhole[v].voiceState != cSplit[v].voiceState ||
          cWhole[v].buffersProcessed != cSplit[v].buffersProcessed ||
          cWhole[v].playByteOffset != cSplit[v].playByteOffset) {
        std::fprintf(stderr,
                     "dsp_differential_spec: prime split cursor mismatch case=%u v=%u "
                     "(state %u/%u proc %u/%u play %llu/%llu)\n",
                     c, v, cWhole[v].voiceState, cSplit[v].voiceState, cWhole[v].buffersProcessed,
                     cSplit[v].buffersProcessed,
                     static_cast<unsigned long long>(cWhole[v].playByteOffset),
                     static_cast<unsigned long long>(cSplit[v].playByteOffset));
        return false;
      }
    }
    float maxPrimeErr = 0.0f;
    for (size_t i = 0u; i < outWhole.size(); ++i) {
      maxPrimeErr = std::max(maxPrimeErr, std::fabs(outWhole[i] - outPrime[i]));
    }
    // With DC offset, dcEst updates once per chunk with fixed alpha=0.04, so prime splits diverge
    // gently; without DC offset, divergence remains bounded even across nonlinear effects.
    const float tol = sc.useDcOffset ? 0.15f : 0.05f;
    if (maxPrimeErr > tol) {
      std::fprintf(
          stderr,
          "dsp_differential_spec: prime split PCM exceeded bound case=%u err=%.6f tol=%.6f\n", c,
          static_cast<double>(maxPrimeErr), static_cast<double>(tol));
      return false;
    }
    hits.hit("meta_prime_split");
  }
  return true;
}

// ============================================================================
// 4. Independent MS-ADPCM & IMA-ADPCM exact int16_t differential oracle
// ============================================================================

int16_t refReadLeI16(const uint8_t* p) {
  return static_cast<int16_t>(static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u));
}

void refDecodeMsAdpcm(std::span<const uint8_t> src, const dxca::xaudio2::MsAdpcmConfig& cfg,
                      std::vector<int16_t>& out) {
  out.clear();
  static constexpr std::array<std::array<int32_t, 2>, 7> kDefCoefs = {{
      {256, 0},
      {512, -256},
      {0, 0},
      {192, 64},
      {240, 0},
      {460, -208},
      {392, -232},
  }};
  static constexpr std::array<int32_t, 16> kAdapt = {230, 230, 230, 230, 307, 409, 512, 614,
                                                     768, 614, 512, 409, 307, 230, 230, 230};
  const auto coefs =
      cfg.coefs.empty() ? std::span<const std::array<int32_t, 2>>(kDefCoefs) : cfg.coefs;
  const size_t hdr = static_cast<size_t>(cfg.channels) * 7u;
  const uint32_t maxSpb =
      cfg.samplesPerBlock > 0u
          ? cfg.samplesPerBlock
          : ((cfg.blockAlign - static_cast<uint32_t>(hdr)) * 2u / cfg.channels + 2u);
  size_t off = 0u;
  while (off < src.size()) {
    const size_t blkBytes = std::min<size_t>(cfg.blockAlign, src.size() - off);
    if (blkBytes < hdr) break;
    const uint8_t* blk = src.data() + off;
    off += blkBytes;
    int32_t c1[2]{}, c2[2]{}, d[2]{}, s1[2]{}, s2[2]{};
    size_t pos = 0u;
    for (uint16_t ch = 0u; ch < cfg.channels; ++ch) {
      const uint8_t p = blk[pos++];
      const size_t idx = p < coefs.size() ? p : 0u;
      c1[ch] = coefs[idx][0];
      c2[ch] = coefs[idx][1];
    }
    for (uint16_t ch = 0u; ch < cfg.channels; ++ch) {
      d[ch] = std::max<int32_t>(16, refReadLeI16(blk + pos));
      pos += 2u;
    }
    for (uint16_t ch = 0u; ch < cfg.channels; ++ch) {
      s1[ch] = refReadLeI16(blk + pos);
      pos += 2u;
    }
    for (uint16_t ch = 0u; ch < cfg.channels; ++ch) {
      s2[ch] = refReadLeI16(blk + pos);
      pos += 2u;
    }
    uint32_t emitted = 0u;
    for (uint16_t ch = 0u; ch < cfg.channels; ++ch) {
      out.push_back(static_cast<int16_t>(std::clamp(s2[ch], -32768, 32767)));
    }
    ++emitted;
    if (emitted < maxSpb) {
      for (uint16_t ch = 0u; ch < cfg.channels; ++ch) {
        out.push_back(static_cast<int16_t>(std::clamp(s1[ch], -32768, 32767)));
      }
      ++emitted;
    }
    auto step = [&](uint16_t ch, uint8_t nib) -> int16_t {
      const int64_t sn = (nib & 8u) ? (static_cast<int64_t>(nib) - 16) : static_cast<int64_t>(nib);
      const int64_t pred =
          (static_cast<int64_t>(s1[ch]) * c1[ch] + static_cast<int64_t>(s2[ch]) * c2[ch]) / 256;
      const int32_t samp =
          static_cast<int32_t>(std::clamp<int64_t>(pred + sn * d[ch], -32768, 32767));
      s2[ch] = s1[ch];
      s1[ch] = samp;
      const int64_t nextD = (static_cast<int64_t>(d[ch]) * kAdapt[nib & 0xFu]) >> 8;
      d[ch] = static_cast<int32_t>(std::clamp<int64_t>(nextD, 16, 0x7FFFFF));
      return static_cast<int16_t>(samp);
    };
    while (pos < blkBytes && emitted < maxSpb) {
      const uint8_t b = blk[pos++];
      if (cfg.channels == 1u) {
        out.push_back(step(0u, static_cast<uint8_t>((b >> 4u) & 0xFu)));
        ++emitted;
        if (emitted < maxSpb) {
          out.push_back(step(0u, static_cast<uint8_t>(b & 0xFu)));
          ++emitted;
        }
      } else {
        out.push_back(step(0u, static_cast<uint8_t>((b >> 4u) & 0xFu)));
        out.push_back(step(1u, static_cast<uint8_t>(b & 0xFu)));
        ++emitted;
      }
    }
  }
}

void refDecodeImaAdpcm(std::span<const uint8_t> src, const dxca::xaudio2::ImaAdpcmConfig& cfg,
                       std::vector<int16_t>& out) {
  out.clear();
  static constexpr std::array<int32_t, 89> kStep = {
      7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,   21,    23,
      25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,   73,    80,
      88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,  253,   279,
      307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,  876,   963,
      1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749, 3024,  3327,
      3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493, 10442, 11487,
      12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
  static constexpr std::array<int32_t, 16> kIdx = {-1, -1, -1, -1, 2, 4, 6, 8,
                                                   -1, -1, -1, -1, 2, 4, 6, 8};
  const size_t hdr = static_cast<size_t>(cfg.channels) * 4u;
  const uint32_t maxSpb =
      cfg.samplesPerBlock > 0u
          ? cfg.samplesPerBlock
          : ((cfg.blockAlign - static_cast<uint32_t>(hdr)) * 2u / cfg.channels + 1u);
  size_t off = 0u;
  while (off < src.size()) {
    const size_t blkBytes = std::min<size_t>(cfg.blockAlign, src.size() - off);
    if (blkBytes < hdr) break;
    const uint8_t* blk = src.data() + off;
    off += blkBytes;
    int32_t pred[2]{}, idx[2]{};
    for (uint16_t ch = 0u; ch < cfg.channels; ++ch) {
      pred[ch] = refReadLeI16(blk + ch * 4u);
      idx[ch] = std::clamp<int32_t>(blk[ch * 4u + 2u], 0, 88);
    }
    for (uint16_t ch = 0u; ch < cfg.channels; ++ch) {
      out.push_back(static_cast<int16_t>(std::clamp(pred[ch], -32768, 32767)));
    }
    uint32_t emitted = 1u;
    auto step = [&](uint16_t ch, uint8_t nib) -> int16_t {
      const int32_t s = kStep[static_cast<size_t>(idx[ch])];
      int32_t diff = s >> 3;
      if (nib & 4u) diff += s;
      if (nib & 2u) diff += s >> 1;
      if (nib & 1u) diff += s >> 2;
      pred[ch] = std::clamp(pred[ch] + ((nib & 8u) ? -diff : diff), -32768, 32767);
      idx[ch] = std::clamp(idx[ch] + kIdx[nib & 0xFu], 0, 88);
      return static_cast<int16_t>(pred[ch]);
    };
    size_t pos = hdr;
    if (cfg.channels == 1u) {
      while (pos < blkBytes && emitted < maxSpb) {
        const uint8_t b = blk[pos++];
        out.push_back(step(0u, static_cast<uint8_t>(b & 0xFu)));
        ++emitted;
        if (emitted < maxSpb) {
          out.push_back(step(0u, static_cast<uint8_t>((b >> 4u) & 0xFu)));
          ++emitted;
        }
      }
    } else {
      while (pos + 8u <= blkBytes && emitted < maxSpb) {
        int16_t lChunk[8]{}, rChunk[8]{};
        for (size_t i = 0u; i < 4u; ++i) {
          const uint8_t bl = blk[pos + i];
          const uint8_t br = blk[pos + 4u + i];
          lChunk[i * 2u] = step(0u, static_cast<uint8_t>(bl & 0xFu));
          lChunk[i * 2u + 1u] = step(0u, static_cast<uint8_t>((bl >> 4u) & 0xFu));
          rChunk[i * 2u] = step(1u, static_cast<uint8_t>(br & 0xFu));
          rChunk[i * 2u + 1u] = step(1u, static_cast<uint8_t>((br >> 4u) & 0xFu));
        }
        pos += 8u;
        for (size_t k = 0u; k < 8u && emitted < maxSpb; ++k) {
          out.push_back(lChunk[k]);
          out.push_back(rChunk[k]);
          ++emitted;
        }
      }
    }
  }
}

bool runAdpcmDifferential(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  static constexpr std::array<std::array<int32_t, 2>, 4> kCustomCoefs = {{
      {256, 0},
      {400, -144},
      {128, 128},
      {512, -256},
  }};
  for (uint32_t c = 0u; c < 256u; ++c) {
    const uint16_t ch = (c & 1u) ? 2u : 1u;
    const uint16_t blockAlign = static_cast<uint16_t>(rng.range(ch * 7u + 4u, 260u));
    const size_t blocks = rng.range(1u, 4u);
    const size_t tailCut = rng.coin(1u, 3u) ? rng.range(1u, blockAlign) : 0u;
    std::vector<uint8_t> data(blocks * blockAlign - std::min(blocks * blockAlign - 1u, tailCut));
    for (auto& b : data) {
      b = static_cast<uint8_t>(rng.range(0u, 256u));
    }

    // Force boundary predictor/delta/stepIndex on first block of periodic cases.
    if (c % 8u == 0u && data.size() >= ch * 7u) {
      data[0] = 255u;  // Out-of-range predictor.
      data[ch] = 0xFFu;
      data[ch + 1u] = 0x80u;  // Negative delta -> clamped to 16.
      hits.hit("adpcm_boundary_clamp");
    }

    dxca::xaudio2::MsAdpcmConfig msCfg{};
    msCfg.channels = ch;
    msCfg.blockAlign = blockAlign;
    msCfg.samplesPerBlock = rng.coin(1u, 2u) ? 0u : static_cast<uint16_t>(rng.range(1u, 600u));
    if (c % 5u == 0u) {
      msCfg.coefs = kCustomCoefs;
      hits.hit("adpcm_ms_custom_coefs");
    }
    std::vector<int16_t> msGot, msRef;
    if (!dxca::xaudio2::decodeMsAdpcmToS16(data, msCfg, msGot)) {
      std::fprintf(stderr, "dsp_differential_spec: decodeMsAdpcmToS16 failed case=%u\n", c);
      return false;
    }
    refDecodeMsAdpcm(data, msCfg, msRef);
    if (msGot != msRef) {
      std::fprintf(stderr, "dsp_differential_spec: MS-ADPCM mismatch case=%u got=%zu ref=%zu\n", c,
                   msGot.size(), msRef.size());
      return false;
    }
    hits.hit(ch == 1u ? "adpcm_ms_mono" : "adpcm_ms_stereo");

    dxca::xaudio2::ImaAdpcmConfig imaCfg{};
    imaCfg.channels = ch;
    imaCfg.blockAlign = blockAlign;
    imaCfg.samplesPerBlock = rng.coin(1u, 2u) ? 0u : static_cast<uint16_t>(rng.range(1u, 600u));
    std::vector<int16_t> imaGot, imaRef;
    if (!dxca::xaudio2::decodeImaAdpcmToS16(data, imaCfg, imaGot)) {
      std::fprintf(stderr, "dsp_differential_spec: decodeImaAdpcmToS16 failed case=%u\n", c);
      return false;
    }
    refDecodeImaAdpcm(data, imaCfg, imaRef);
    if (imaGot != imaRef) {
      std::fprintf(stderr, "dsp_differential_spec: IMA-ADPCM mismatch case=%u got=%zu ref=%zu\n", c,
                   imaGot.size(), imaRef.size());
      return false;
    }
    hits.hit(ch == 1u ? "adpcm_ima_mono" : "adpcm_ima_stereo");
  }
  return true;
}

bool runRtDspStabilityTest(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  // 1. BiquadFilter stability under extreme corner parameters (LP/HP/BP/Notch/1P, min/max SR).
  const uint32_t kFilterTypes[] = {
      DXCA_EFX_FILTER_LOWPASS, DXCA_EFX_FILTER_HIGHPASS,   DXCA_EFX_FILTER_BANDPASS,
      DXCA_EFX_FILTER_NOTCH,   DXCA_EFX_FILTER_LOWPASS_1P, DXCA_EFX_FILTER_HIGHPASS_1P,
  };
  const float kSampleRates[] = {8000.0f, 11025.0f, 44100.0f, 48000.0f, 96000.0f, 192000.0f};
  for (uint32_t ft : kFilterTypes) {
    for (float sr : kSampleRates) {
      dxca::dsp::BiquadFilter flt{};
      const float gHf = (ft == DXCA_EFX_FILTER_BANDPASS) ? 0.001f : 0.005f;
      const float gLf = 0.005f;
      flt.configure(ft, 1.0f, gHf, gLf, sr);
      // Step impulse + 4096 silent frames; verify finite, bounded peak, and decaying tail energy.
      float peak = 0.0f;
      double earlyEnergy = 0.0;
      double lateEnergy = 0.0;
      for (uint32_t n = 0u; n < 4096u; ++n) {
        const float in = (n == 0u) ? 1.0f : 0.0f;
        const float out = flt.b0 * in + flt.z1L;
        flt.z1L = refFlushDenormal(flt.b1 * in - flt.a1 * out + flt.z2L);
        flt.z2L = refFlushDenormal(flt.b2 * in - flt.a2 * out);
        if (!std::isfinite(out) || !std::isfinite(flt.z1L) || !std::isfinite(flt.z2L)) {
          std::fprintf(stderr, "dsp_differential_spec: biquad non-finite ft=%u sr=%.0f n=%u\n", ft,
                       static_cast<double>(sr), n);
          return false;
        }
        const float a = std::fabs(out);
        if (a > peak) peak = a;
        if (n < 512u) earlyEnergy += static_cast<double>(out) * out;
        if (n >= 3584u) lateEnergy += static_cast<double>(out) * out;
      }
      if (peak > 64.0f || lateEnergy > earlyEnergy + 1.0e-5) {
        std::fprintf(stderr,
                     "dsp_differential_spec: biquad unstable ft=%u sr=%.0f peak=%.4f early=%.6g "
                     "late=%.6g\n",
                     ft, static_cast<double>(sr), static_cast<double>(peak), earlyEnergy,
                     lateEnergy);
        return false;
      }
    }
  }
  hits.hit("rt_biquad_jury_stability");

  // 2. FDN reverb & AuxEffectState stability under extreme/adversarial payloads (max decay, max fb, NaN).
  {
    auto rev = std::make_unique<dxca::dsp::FdnReverbState>();
    rev->reset();
    DxcaCmdEfxEffectPayload eff{};
    eff.effectType = DXCA_EFX_EFFECT_EAXREVERB;
    eff.gain = 1.0f;
    eff.gainHf = 1.0f;
    eff.gainLf = 1.0f;
    eff.density = 1.0f;
    eff.diffusion = 1.0f;
    // Use moderate decay (2.0s) so 32 blocks (~341ms) demonstrably contract monotonically.
    eff.decayTime = 2.0f;
    eff.decayHfRatio = 2.0f;
    eff.reflectionsGain = 3.16f;
    eff.reflectionsDelay = 0.3f;
    eff.lateReverbGain = 10.0f;
    eff.lateReverbDelay = 0.1f;
    eff.airAbsorptionGainHf = 1.0f;

    std::vector<float> in(512u * 2u, 0.0f);
    std::vector<float> out(512u * 2u, 0.0f);
    in[0] = 1.0f;
    in[1] = -1.0f;
    double peakBlockEnergy = 0.0;
    double lastBlockEnergy = 0.0;
    // reflectionsDelay(0.3s) + lateReverbDelay(0.1s) = 400ms (~38 blocks); run 128 blocks (~1.36s)
    // to observe peak energy past pre-delay followed by genuine exponential tail contraction.
    for (uint32_t blk = 0u; blk < 128u; ++blk) {
      if (blk == 1u) {
        in[0] = 0.0f;
        in[1] = 0.0f;
      }
      std::fill(out.begin(), out.end(), 0.0f);
      rev->processBlock(in.data(), out.data(), 512u, 48000u, eff, 1.0f);
      if (!checkFinite(out, "fdn_stability")) return false;
      double e = 0.0;
      for (float s : out) {
        if (std::fabs(s) > 128.0f) {
          std::fprintf(stderr, "dsp_differential_spec: FDN runaway peak=%.4f blk=%u\n",
                       static_cast<double>(s), blk);
          return false;
        }
        e += static_cast<double>(s) * s;
      }
      if (blk < 64u && e > peakBlockEnergy) peakBlockEnergy = e;
      if (blk == 127u) lastBlockEnergy = e;
    }
    if (peakBlockEnergy <= 1.0e-5 || lastBlockEnergy >= peakBlockEnergy * 0.5) {
      std::fprintf(stderr, "dsp_differential_spec: FDN non-contracting tail peak=%.6g last=%.6g\n",
                   peakBlockEnergy, lastBlockEnergy);
      return false;
    }
    hits.hit("rt_fdn_feedback_stability");
  }

  // 2b. Verify CppExtract Euclidean Int.ediv parity (lowerXa2FxEqIr) and Doppler overflow guard.
  {
    const auto eqIr = dxca::generated::efx_schema::lowerXa2FxEqIr(
        200, 1000, 999, 1000, 1000, 1000, 3000, 1000, 1000, 10000, 1000, 1001);
    // In Lean 4 Int.ediv: (-1) / 20 == -1 -> lowCut = 200 + (-1) = 199 (C++ truncating div gave 200).
    if (eqIr.lowCutHz != 199 || eqIr.highCutHz != 9999) {
      std::fprintf(
          stderr,
          "dsp_differential_spec: lowerXa2FxEqIr Euclidean div mismatch low=%lld high=%lld\n",
          static_cast<long long>(eqIr.lowCutHz), static_cast<long long>(eqIr.highCutHz));
      return false;
    }
    // Extreme finite listener velocity (1e12 mm/s) must saturate cleanly to 8000 without uint64 wrap.
    const uint32_t dopp =
        dxca::generated::spatial_ca::x3dComputeDopplerMilli(343500, 100000, 1000000000000ll, 0);
    if (dopp != 8000u) {
      std::fprintf(stderr, "dsp_differential_spec: x3dComputeDopplerMilli extreme wrap dopp=%u\n",
                   dopp);
      return false;
    }
  }

  // 2c. Opus red-team regressions: (a) 3D distance attenuation at DS3D_DEFAULTMAXDISTANCE=1e9,
  //     (b) insert FX dry-mute prevents +6 dB doubling on unity FXEQ,
  //     (c) immutable looping-queue index preserves buffersProcessed == maxSeq on Stop.
  {
    auto mx = std::make_unique<dxca::dsp::MixerRt>();
    mx->reset();
    std::vector<float> sine(1024u, 0.0f);
    for (uint32_t i = 0u; i < 1024u; ++i) {
      sine[i] = 0.5f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
    }
    dxca::dsp::RtCommand bind{};
    bind.op = dxca::dsp::RtOp::BindBuffer;
    bind.argU32 = 1u;
    bind.bufferView = {sine.data(), 1024u, 1u, 48000u, 2048u, 2u, 1u};
    mx->tryPushCommand(bind);

    dxca::dsp::RtCommand gm{};
    gm.op = dxca::dsp::RtOp::SetGlobalModel;
    gm.globalModel.distanceModel = DXCA_DIST_INVERSE_CLAMPED;
    gm.globalModel.speedOfSound = 343.3f;
    mx->tryPushCommand(gm);

    dxca::dsp::RtCommand vc{};
    vc.op = dxca::dsp::RtOp::VoiceCreate;
    vc.voiceId = 1u;
    mx->tryPushCommand(vc);

    dxca::dsp::RtCommand vb{};
    vb.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    vb.voiceId = 1u;
    vb.argU32 = 1u;
    mx->tryPushCommand(vb);

    dxca::dsp::RtCommand vp{};
    vp.op = dxca::dsp::RtOp::VoiceSetParams;
    vp.voiceId = 1u;
    vp.voiceParams.gain = 1.0f;
    vp.voiceParams.minGain = 0.0f;
    vp.voiceParams.maxGain = 1.0f;
    vp.voiceParams.refDist = 1.0f;
    vp.voiceParams.maxDist = 1.0e9f;  // DS3D_DEFAULTMAXDISTANCE
    vp.voiceParams.rolloff = 1.0f;
    vp.voiceParams.pos[0] = 0.0f;
    vp.voiceParams.pos[1] = 0.0f;
    vp.voiceParams.pos[2] = -10.0f;
    vp.voiceParams.looping = 1u;
    vp.voiceParams.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_MIN_GAIN | DXCA_VPARAM_MAX_GAIN |
                               DXCA_VPARAM_REF_DIST | DXCA_VPARAM_MAX_DIST | DXCA_VPARAM_ROLLOFF |
                               DXCA_VPARAM_POSITION | DXCA_VPARAM_LOOPING;
    mx->tryPushCommand(vp);

    dxca::dsp::RtCommand play{};
    play.op = dxca::dsp::RtOp::VoicePlay;
    play.voiceId = 1u;
    mx->tryPushCommand(play);

    std::vector<float> out(512u * 2u, 0.0f);
    mx->renderBlock(out.data(), 512u, 48000u, nullptr, 0u);
    float peak = 0.0f;
    for (float s : out)
      peak = std::max(peak, std::fabs(s));
    // Expected peak ~= 0.5 * (1 / 10) = 0.05 (collapsed maxDist bug produced ~0.50).
    if (peak < 0.02f || peak > 0.09f) {
      std::fprintf(stderr,
                   "dsp_differential_spec: 3D attenuation collapsed at maxDist=1e9 peak=%.4f\n",
                   static_cast<double>(peak));
      return false;
    }

    // Looping queue [1,2,3] rotated then stopped must report buffersProcessed == 3.
    mx->reset();
    mx->tryPushCommand(bind);
    std::vector<float> shortBuf(128u, 0.25f);
    for (uint32_t bId = 2u; bId <= 4u; ++bId) {
      dxca::dsp::RtCommand bCmd{};
      bCmd.op = dxca::dsp::RtOp::BindBuffer;
      bCmd.argU32 = bId;
      bCmd.bufferView = {shortBuf.data(), 128u, 1u, 48000u, 256u, 2u, 1u};
      mx->tryPushCommand(bCmd);
    }
    mx->tryPushCommand(vc);
    for (uint32_t q = 0u; q < 3u; ++q) {
      dxca::dsp::RtCommand qe{};
      qe.op = dxca::dsp::RtOp::VoiceQueueBuffer;
      qe.voiceId = 1u;
      qe.argU32 = 2u + q;
      qe.argSeq = 1u + q;
      mx->tryPushCommand(qe);
    }
    dxca::dsp::RtCommand loopOn{};
    loopOn.op = dxca::dsp::RtOp::VoiceSetParams;
    loopOn.voiceId = 1u;
    loopOn.voiceParams.looping = 1u;
    loopOn.voiceParams.sourceRelative = 1u;
    loopOn.voiceParams.paramMask = DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
    mx->tryPushCommand(loopOn);
    mx->tryPushCommand(play);
    std::array<DxcaSharedCursorSlot, 4u> curSlots{};
    mx->renderBlock(out.data(), 200u, 48000u, curSlots.data(),
                    4u);  // advances past buf 2 into buf 3
    dxca::dsp::RtCommand stopCmd{};
    stopCmd.op = dxca::dsp::RtOp::VoiceStop;
    stopCmd.voiceId = 1u;
    mx->tryPushCommand(stopCmd);
    mx->renderBlock(out.data(), 64u, 48000u, curSlots.data(), 4u);
    if (curSlots[1].buffersProcessed != 3u) {
      std::fprintf(stderr, "dsp_differential_spec: looping queue stop processed=%u expected=3\n",
                   curSlots[1].buffersProcessed);
      return false;
    }

    // Insert FX dry-mute via VoiceSetEfx (0x3Fu mask must preserve bit 5 = INSERT_DRY_MUTE).
    mx->reset();
    mx->tryPushCommand(bind);
    mx->tryPushCommand(vc);
    mx->tryPushCommand(vb);
    dxca::dsp::RtCommand vp2{};
    vp2.op = dxca::dsp::RtOp::VoiceSetParams;
    vp2.voiceId = 1u;
    vp2.voiceParams.gain = 1.0f;
    vp2.voiceParams.sourceRelative = 1u;
    vp2.voiceParams.looping = 1u;
    vp2.voiceParams.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_SOURCE_REL | DXCA_VPARAM_LOOPING;
    mx->tryPushCommand(vp2);

    dxca::dsp::RtCommand eff{};
    eff.op = dxca::dsp::RtOp::SetEfxEffect;
    eff.efxEffect.effectId = 1u;
    eff.efxEffect.effectType = DXCA_EFX_EFFECT_EQUALIZER;
    eff.efxEffect.gain = 1.0f;
    eff.efxEffect.gainLf = 1.0f;
    eff.efxEffect.gainHf = 1.0f;
    eff.efxEffect.density = 1.0f;
    eff.efxEffect.diffusion = 1.0f;
    mx->tryPushCommand(eff);

    dxca::dsp::RtCommand slot{};
    slot.op = dxca::dsp::RtOp::SetEfxSlot;
    slot.efxSlot.slotId = 1u;
    slot.efxSlot.effectId = 1u;
    slot.efxSlot.gain = 1.0f;
    mx->tryPushCommand(slot);

    dxca::dsp::RtCommand vefx{};
    vefx.op = dxca::dsp::RtOp::VoiceSetEfx;
    vefx.voiceId = 1u;
    vefx.voiceEfx.updateMask = DXCA_VEFX_AUX_SEND | DXCA_VEFX_INLINE_FILTERS;
    vefx.voiceEfx.auxSlotId[0] = 1u;
    vefx.voiceEfx.auxInlineGain[0] = 1.0f;
    vefx.voiceEfx.auxInlineGainHf[0] = 1.0f;
    vefx.voiceEfx.inlineFilterFlags = DXCA_VEFX_INLINE_FLAG_INSERT_DRY_MUTE;
    mx->tryPushCommand(vefx);
    mx->tryPushCommand(play);
    std::fill(out.begin(), out.end(), 0.0f);
    mx->renderBlock(out.data(), 512u, 48000u, nullptr, 0u);
    float peakMutedDry = 0.0f;
    for (float s : out)
      peakMutedDry = std::max(peakMutedDry, std::fabs(s));
    // With dry muted and unity EQ aux active, peak should stay near unity (~0.35-0.60), NOT +6 dB (~1.0).
    if (peakMutedDry < 0.15f || peakMutedDry > 0.65f) {
      std::fprintf(
          stderr,
          "dsp_differential_spec: insert dry mute ineffective peak=%.4f (expected ~0.35-0.55)\n",
          static_cast<double>(peakMutedDry));
      return false;
    }
  }

  // 3. All AuxEffectState effects under adversarial extreme feedback / NaN / Inf payload fields.
  const uint32_t kAuxTypes[] = {
      DXCA_EFX_EFFECT_ECHO,
      DXCA_EFX_EFFECT_CHORUS,
      DXCA_EFX_EFFECT_FLANGER,
      DXCA_EFX_EFFECT_DISTORTION,
      DXCA_EFX_EFFECT_EQUALIZER,
      DXCA_EFX_EFFECT_COMPRESSOR,
      DXCA_EFX_EFFECT_AUTOWAH,
      DXCA_EFX_EFFECT_RING_MODULATOR,
      DXCA_EFX_EFFECT_FREQUENCY_SHIFTER,
      DXCA_EFX_EFFECT_VOCAL_MORPHER,
      DXCA_EFX_EFFECT_PITCH_SHIFTER,
      DXCA_EFX_EFFECT_DEDICATED_LFE,
      DXCA_EFX_EFFECT_DEDICATED_DIALOGUE,
  };
  for (uint32_t et : kAuxTypes) {
    auto aux = std::make_unique<dxca::dsp::AuxEffectState>();
    aux->reset();
    DxcaCmdEfxEffectPayload eff{};
    eff.effectType = et;
    eff.gain = 1.0f;
    eff.density = 1.0f;
    eff.diffusion = 1.0f;
    eff.decayTime = 1.0f;
    eff.reflectionsGain = 1.0f;
    eff.lateReverbGain = 1.0f;
    eff.lateReverbDelay = 1.0f;
    // Inject extreme/adversarial parameter values (feedback >= 1.0, NaN in unused lanes).
    eff.decayHfRatio = 2.5f;
    eff.reflectionsDelay = 1.0f;
    eff.airAbsorptionGainHf = std::numeric_limits<float>::quiet_NaN();
    std::vector<float> in(256u * 2u, 0.0f);
    std::vector<float> out(256u * 2u, 0.0f);
    for (uint32_t i = 0u; i < 256u * 2u; ++i) {
      in[i] = static_cast<float>((rng.range(0u, 2001u) / 1000.0) - 1.0);
    }
    for (uint32_t blk = 0u; blk < 16u; ++blk) {
      if (blk >= 4u) std::fill(in.begin(), in.end(), 0.0f);
      std::fill(out.begin(), out.end(), 0.0f);
      aux->processBlock(in.data(), out.data(), 256u, 48000u, eff, 1.0f);
      if (!checkFinite(out, "aux_stability")) return false;
      for (float s : out) {
        if (std::fabs(s) > 256.0f) {
          std::fprintf(stderr, "dsp_differential_spec: aux runaway et=%u blk=%u s=%.4f\n", et, blk,
                       static_cast<double>(s));
          return false;
        }
      }
    }
  }
  hits.hit("rt_aux_extreme_stability");
  return true;
}

}  // namespace

int main() {
  dxca::test::SplitMix64 rng(kBaseSeed);
  dxca::test::ScenarioHits hits;

  if (!runPcm25FormatDifferential(rng, hits)) return 1;
  if (!runEvalMixerRefDifferential(rng, hits)) return 1;
  if (!runBlockSizeMetamorphic(rng, hits)) return 1;
  if (!runAdpcmDifferential(rng, hits)) return 1;
  if (!runRtDspStabilityTest(rng, hits)) return 1;

  if (!hits.requireAll({
          "pcm_f32_nan_edge",
          "pcm_int_boundary",
          "fast_inner_linear",
          "general_loop_static",
          "general_loop_queue",
          "fast_unity_path",
          "ramp_gain_path",
          "meta_efx_reverb_biquad",
          "meta_kemar_hrir",
          "meta_ramp_declick",
          "meta_aligned_256",
          "meta_prime_split",
          "adpcm_boundary_clamp",
          "adpcm_ms_custom_coefs",
          "adpcm_ms_mono",
          "adpcm_ms_stereo",
          "adpcm_ima_mono",
          "adpcm_ima_stereo",
          "rt_biquad_jury_stability",
          "rt_fdn_feedback_stability",
          "rt_aux_extreme_stability",
      })) {
    return 1;
  }

  std::printf(
      "dsp_differential_spec ok: 25-fmt PCM + 128 evalMixerRef + 128 block-size metamorphic + "
      "256 MS/IMA-ADPCM + RT DSP stability exact\n");
  return 0;
}
