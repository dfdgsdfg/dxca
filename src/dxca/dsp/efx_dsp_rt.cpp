// Layer 1: RT-safe biquad filter, FDN reverb, and auxiliary effect processors.
#include "dsp/mixer_rt.hpp"
#include "dsp_math_internal.hpp"
#include "generated/pcm_format.generated.hpp"
#include "protocol/efx_ir.hpp"
#include "protocol/wire_validate.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dxca::dsp {

using namespace detail;

namespace {

constexpr std::array<float, 30> kVocalFormantF1 = {
    730.0f, 530.0f, 390.0f, 570.0f, 300.0f, 640.0f, 660.0f, 400.0f, 440.0f, 490.0f,
    300.0f, 370.0f, 500.0f, 450.0f, 520.0f, 350.0f, 270.0f, 320.0f, 360.0f, 410.0f,
    480.0f, 550.0f, 620.0f, 430.0f, 340.0f, 680.0f, 510.0f, 390.0f, 290.0f, 460.0f};
constexpr std::array<float, 30> kVocalFormantF2 = {
    1090.0f, 1840.0f, 1990.0f, 840.0f,  870.0f,  1190.0f, 1720.0f, 1600.0f, 1020.0f, 1350.0f,
    2250.0f, 1950.0f, 1500.0f, 1200.0f, 1300.0f, 1400.0f, 2290.0f, 1700.0f, 1100.0f, 1800.0f,
    1650.0f, 1550.0f, 1250.0f, 1450.0f, 2100.0f, 1150.0f, 1900.0f, 1400.0f, 900.0f,  1750.0f};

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

void enforceBiquadJuryStability(BiquadFilter& flt) noexcept {
  if (!flt.active) {
    return;
  }
  const bool finiteCoeffs = std::isfinite(flt.b0) && std::isfinite(flt.b1) &&
                            std::isfinite(flt.b2) && std::isfinite(flt.a1) && std::isfinite(flt.a2);
  const double a1d = finiteCoeffs ? static_cast<double>(flt.a1) : 2.0;
  const double a2d = finiteCoeffs ? static_cast<double>(flt.a2) : 2.0;
  // Bound before llround to avoid long-long overflow UB, and keep exact double-precision Jury
  // acceptance for valid high-Q poles (a2 near 1.0) while running the Lean-extracted guard.
  const bool inRange = (std::fabs(a1d) <= 2.0 && std::fabs(a2d) <= 2.0);
  const int64_t a1Micro = inRange ? static_cast<int64_t>(std::llround(a1d * 1000000.0)) : 2000000;
  const int64_t a2Micro = inRange ? static_cast<int64_t>(std::llround(a2d * 1000000.0)) : 2000000;
  const bool leanStable = dxca::generated::isBiquadJuryStableMicro(a1Micro, a2Micro);
  const bool exactDoubleStable =
      inRange && (std::fabs(a2d) < 1.0 - 1.0e-7) && (std::fabs(a1d) < (1.0 + a2d) - 1.0e-7);
  if (!finiteCoeffs || (!leanStable && !exactDoubleStable)) {
    flt.active = false;
    flt.b0 = 1.0f;
    flt.b1 = 0.0f;
    flt.b2 = 0.0f;
    flt.a1 = 0.0f;
    flt.a2 = 0.0f;
    flt.resetState();
  }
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
  enforceBiquadJuryStability(flt);
}

void configureShelfEq(BiquadFilter& flt, bool highShelf, float fc, float gainLin,
                      float sr) noexcept {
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
  enforceBiquadJuryStability(flt);
}

float readDelayLinear(const float* buf, uint32_t mask, uint32_t writeIdx,
                      float delaySamples) noexcept {
  const float clamped = clampFloat(delaySamples, 1.0f, static_cast<float>(mask - 1u));
  const uint32_t d0 = static_cast<uint32_t>(clamped);
  const float frac = clamped - static_cast<float>(d0);
  const float s0 = buf[(writeIdx - d0) & mask];
  const float s1 = buf[(writeIdx - d0 - 1u) & mask];
  return s0 + (s1 - s0) * frac;
}

}  // namespace

void BiquadFilter::resetState() noexcept DXCA_RT_NONBLOCKING {
  z1L = 0.0f;
  z2L = 0.0f;
  z1R = 0.0f;
  z2R = 0.0f;
}

void BiquadFilter::configure(uint32_t filterType, float gain, float gainHf, float gainLf,
                             float sampleRate) noexcept DXCA_RT_NONBLOCKING {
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
    resetState();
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
  enforceBiquadJuryStability(*this);
}

void FdnReverbState::reset() noexcept DXCA_RT_NONBLOCKING {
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

void FdnReverbState::processBlock(const float* inStereo, float* outStereo, uint32_t frameCount,
                                  uint32_t sampleRate, const DxcaCmdEfxEffectPayload& effect,
                                  float slotGain) noexcept DXCA_RT_NONBLOCKING {
  const auto ir = dxca::efx_ir::unpackReverbPayload(effect);
  const uint32_t slotMilli = static_cast<uint32_t>(
      std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(slotGain, 1000.0, 0)));
  const uint32_t effGainMilli =
      dxca::efx_ir::computeFdnEffGainMilli(static_cast<uint32_t>(ir.gainMilli), slotMilli);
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
  const float lateGain = clampFloat(static_cast<float>(ir.lateGainMilli) * 0.001f, 0.0f, 4.0f) *
                         effGain * lfScale * 0.45f;
  const float earlyGain = clampFloat(static_cast<float>(ir.reflGainMilli) * 0.001f, 0.0f, 3.0f) *
                          effGain * lfScale * 0.30f;

  const uint32_t delaySamples = dxca::efx_ir::computeFdnPreDelaySamples(
      static_cast<uint32_t>(ir.reflDelayUs), static_cast<uint32_t>(ir.lateDelayUs), sampleRate,
      kPreDelayLen);

  uint32_t effLens[4] = {};
  float g[4] = {};
  for (uint32_t i = 0u; i < 4u; ++i) {
    const uint32_t len =
        dxca::efx_ir::computeFdnLineLen(kDelayLens[i], static_cast<uint32_t>(ir.densityMilli));
    effLens[i] = len;
    if (lineIdx[i] >= len) {
      lineIdx[i] = 0u;
    }
    const float delaySec = static_cast<float>(len) / sr;
    const float lin = std::pow(10.0f, (-3.0f * delaySec) / decayTime);
    const int64_t linMilli =
        std::isfinite(lin)
            ? static_cast<int64_t>(std::llround(std::clamp(lin, 0.0f, 1.0f) * 1000.0f))
            : 0;
    g[i] = static_cast<float>(dxca::generated::validateDspFeedbackMilli(linMilli)) * 0.001f;
  }
  const float damp =
      clampFloat(0.65f * (1.0f - clampFloat(decayHfRatio * 0.5f, 0.05f, 0.95f)), 0.02f, 0.75f);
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

    const float diffL = processAllPass(ap2L.data(), kAp2Len, ap2Idx, apCoeff,
                                       processAllPass(ap1L.data(), kAp1Len, ap1Idx, apCoeff, pdL));
    const float diffR = processAllPass(ap4R.data(), kAp4Len, ap4Idx, apCoeff,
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

void AuxEffectState::reset() noexcept DXCA_RT_NONBLOCKING {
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

void AuxEffectState::processBlock(const float* inStereo, float* outStereo, uint32_t frameCount,
                                  uint32_t sampleRate, const DxcaCmdEfxEffectPayload& effect,
                                  float slotGain) noexcept DXCA_RT_NONBLOCKING {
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
      const float fb =
          static_cast<float>(dxca::generated::validateDspFeedbackMilli(ir.feedbackMilli)) * 0.001f;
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
      const float feedback =
          static_cast<float>(dxca::generated::validateDspFeedbackMilli(ir.feedbackMilli)) * 0.001f;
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
        const float dL =
            clampFloat((baseDelay + modRange * modL) * sr, 1.0f, static_cast<float>(kMask - 1u));
        const float dR =
            clampFloat((baseDelay + modRange * modR) * sr, 1.0f, static_cast<float>(kMask - 1u));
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
      const uint32_t dirL =
          dxca::efx_ir::unpackFreqShifterDirL(static_cast<uint32_t>(ir.packedDirs));
      const uint32_t dirR =
          dxca::efx_ir::unpackFreqShifterDirR(static_cast<uint32_t>(ir.packedDirs));
      auto shiftSample = [](float in, float cosC, float sinC, uint32_t dir, float& s0,
                            float& s1) noexcept -> float {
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
      const auto ir = dxca::efx_ir::unpackVocalMorphPayload(effect);
      const uint32_t phA = static_cast<uint32_t>(ir.phonemeA);
      const uint32_t phB = static_cast<uint32_t>(ir.phonemeB);
      const float rateHz = static_cast<float>(ir.rateMilliHz) * 0.001f;
      const uint32_t wave = static_cast<uint32_t>(ir.waveform);
      const float phaseInc = rateHz / sr;
      const float f1A = kVocalFormantF1[phA];
      const float f2A = kVocalFormantF2[phA];
      const float f1B = kVocalFormantF1[phB];
      const float f2B = kVocalFormantF2[phB];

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
      const float semitones =
          static_cast<float>(ir.coarseSemitones) + static_cast<float>(ir.fineCents) * 0.01f;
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

}  // namespace dxca::dsp
