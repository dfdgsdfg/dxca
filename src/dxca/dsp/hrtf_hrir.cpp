// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BACK-1.3, F-BACK-2.2 | lean: DxcaCore.GraphAndHrir, DxcaCore.SpatialAndCoreAudio, DxcaCore.SystemGuards
#include "dxca/dsp/hrtf_hrir.hpp"
#include "dxca/generated/system_guards.generated.hpp"
#include "dxca/protocol/wire_validate.hpp"

#include <algorithm>
#include <cmath>

namespace dxca::dsp {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr std::array<float, kHrirElBins> kElAnglesDeg = {-40.0f, -20.0f, 0.0f, 20.0f, 40.0f};

void buildEarImpulse(float earSign,
                     float azRad,
                     float elRad,
                     uint32_t sampleRate,
                     std::array<float, kHrirTaps>& outTaps,
                     uint8_t& outDelay) noexcept {
  // earSign = -1 for left ear, +1 for right ear; azRad > 0 is listener's right.
  const float sinTheta = std::sin(azRad) * earSign;  // +1 = ipsilateral, -1 = contralateral
  const float cosEl = std::cos(elRad);
  const float frontFactor = 0.5f * (1.0f + std::cos(azRad));  // 1.0 = straight ahead, 0.0 = behind

  // Spherical head Woodworth ITD delay for contralateral ear: (a / c) * (sin(theta) + theta),
  // where theta = arcsin(|sin(az)| * cos(el)) ∈ [0, pi/2].
  const float sr = static_cast<float>(std::max<uint32_t>(sampleRate, 8000u));
  if (sinTheta < 0.0f) {
    const float lateral = std::clamp((-sinTheta) * cosEl, 0.0f, 1.0f);
    const float theta = std::asin(lateral);
    const float itdSec = (0.0875f / 343.3f) * (lateral + theta);
    outDelay = static_cast<uint8_t>(
        dxca::generated::system_guards::clampHrirDelayTap(std::llround(itdSec * sr), kHrirTaps));
  } else {
    outDelay = 0u;
  }

  // Frequency-sampled linear/minimum-shifted 32-tap pinna + head-shadow response:
  // - Head shadow attenuates high frequencies on contralateral ear.
  // - Pinna shading attenuates 5-9 kHz in the rear hemisphere vs front.
  // - Elevation shifts high-band pinna notch upward (+40 deg brighter than -40 deg).
  constexpr uint32_t kBins = kHrirTaps / 2u + 1u;
  std::array<float, kBins> mag{};
  const float shadowStrength = std::clamp(0.5f * (1.0f - sinTheta), 0.0f, 1.0f);
  const float elevNorm = std::clamp(elRad / (40.0f * kPi / 180.0f), -1.0f, 1.0f);

  for (uint32_t k = 0u; k < kBins; ++k) {
    const float freq = (static_cast<float>(k) / static_cast<float>(kHrirTaps)) * sr;
    const float shadowCutoff = 14000.0f - shadowStrength * 11200.0f;  // ~2.8 kHz contra .. 14 kHz ipsi
    const float shadowGain = 1.0f / std::sqrt(1.0f + std::pow(freq / std::max(500.0f, shadowCutoff), 2.0f));

    // Front vs back pinna spectral coloration: rear attentuates 5.5..9 kHz; front retains 7..9 kHz clarity.
    const float fPinna = (freq - 7200.0f) / 2200.0f;
    const float frontBoost = 1.0f + (0.28f * frontFactor - 0.34f * (1.0f - frontFactor)) *
                                        std::exp(-fPinna * fPinna);

    // Elevation cue: raised sources reflect more strongly around 7-10 kHz vs low sources around 2 kHz.
    const float fHi = (freq - 8500.0f) / 2500.0f;
    const float fLo = (freq - 2200.0f) / 1000.0f;
    const float elevGain =
        1.0f + 0.22f * elevNorm * std::exp(-fHi * fHi) - 0.14f * elevNorm * std::exp(-fLo * fLo);

    const float ildGain = 1.0f - 0.32f * shadowStrength * cosEl;
    mag[k] = std::max(0.05f, shadowGain * frontBoost * elevGain * ildGain);
  }

  // Symmetric IDFT shifted near early taps (tap center = 4 samples for crisp transient onset + Hann tail).
  constexpr float kTapShift = 4.0f;
  float energySum = 0.0f;
  for (uint32_t n = 0u; n < kHrirTaps; ++n) {
    float acc = mag[0];
    for (uint32_t k = 1u; k < kBins - 1u; ++k) {
      const float phase =
          kTwoPi * static_cast<float>(k) * (static_cast<float>(n) - kTapShift) /
          static_cast<float>(kHrirTaps);
      acc += 2.0f * mag[k] * std::cos(phase);
    }
    acc += mag[kBins - 1u] * std::cos(kPi * (static_cast<float>(n) - kTapShift));
    const float win = 0.54f - 0.46f * std::cos(kTwoPi * static_cast<float>(n) /
                                                 static_cast<float>(kHrirTaps - 1u));
    outTaps[n] = (acc / static_cast<float>(kHrirTaps)) * win;
    energySum += outTaps[n];
  }

  // Normalize DC/gain scale to match contralateral shadow attenuation smoothly.
  if (std::fabs(energySum) > 1.0e-5f) {
    const float targetDc = mag[0];
    const float scale = targetDc / energySum;
    for (uint32_t n = 0u; n < kHrirTaps; ++n) {
      outTaps[n] *= scale;
    }
  }
}

}  // namespace

void buildDefaultKemarTable(uint32_t sampleRate, HrirTable& outTable) noexcept {
  outTable.sampleRate = dxca::generated::system_guards::sanitizeHrirSampleRate(sampleRate, 48000u);
  outTable.azBins = kHrirAzBins;
  outTable.elBins = kHrirElBins;
  outTable.taps = kHrirTaps;

  for (uint32_t ei = 0u; ei < kHrirElBins; ++ei) {
    const float elRad = kElAnglesDeg[ei] * (kPi / 180.0f);
    for (uint32_t ai = 0u; ai < kHrirAzBins; ++ai) {
      const float azDeg = -180.0f + static_cast<float>(ai) * (360.0f / static_cast<float>(kHrirAzBins));
      const float azRad = azDeg * (kPi / 180.0f);
      HrirEntry& entry = outTable.entries[ei * kHrirAzBins + ai];
      buildEarImpulse(-1.0f, azRad, elRad, outTable.sampleRate, entry.left, entry.delayL);
      buildEarImpulse(+1.0f, azRad, elRad, outTable.sampleRate, entry.right, entry.delayR);
    }
  }
}

void sampleHrirPair(const HrirTable& table,
                    float azDeg,
                    float elDeg,
                    HrirEntry& outInterp) noexcept {
  const uint32_t azBins = std::clamp<uint32_t>(table.azBins, 1u, kHrirAzBins);
  const uint32_t elBins = std::clamp<uint32_t>(table.elBins, 1u, kHrirElBins);
  const uint32_t taps = std::min<uint32_t>(kHrirTaps, table.taps);

  const float safeAz = std::isfinite(azDeg) ? azDeg : 0.0f;
  const float safeEl = std::isfinite(elDeg) ? elDeg : 0.0f;

  // Map azDeg [-180..180] into continuous bin [0..azBins)
  float wrapped = std::fmod(safeAz + 180.0f, 360.0f);
  if (wrapped < 0.0f) {
    wrapped += 360.0f;
  }
  const float azPos = (wrapped / 360.0f) * static_cast<float>(azBins);
  const uint32_t a0 = static_cast<uint32_t>(azPos) % azBins;
  const float af = azPos - std::floor(azPos);

  const float elClamped = std::clamp(safeEl, -40.0f, 40.0f);
  const float elPos = ((elClamped + 40.0f) / 80.0f) * static_cast<float>(elBins - 1u);
  const uint32_t e0 = std::min<uint32_t>(static_cast<uint32_t>(elPos), elBins - 1u);
  const float ef = elPos - static_cast<float>(e0);

  const auto lut = dxca::protocol::planHrirBilinearLookup(azBins, elBins, a0, e0);
  if (!lut.valid) {
    outInterp = HrirEntry{};
    return;
  }
  const HrirEntry& q00 = table.entries[lut.i00];
  const HrirEntry& q10 = table.entries[lut.i10];
  const HrirEntry& q01 = table.entries[lut.i01];
  const HrirEntry& q11 = table.entries[lut.i11];

  const float w00 = (1.0f - af) * (1.0f - ef);
  const float w10 = af * (1.0f - ef);
  const float w01 = (1.0f - af) * ef;
  const float w11 = af * ef;

  for (uint32_t i = 0u; i < taps; ++i) {
    outInterp.left[i] = q00.left[i] * w00 + q10.left[i] * w10 + q01.left[i] * w01 + q11.left[i] * w11;
    outInterp.right[i] =
        q00.right[i] * w00 + q10.right[i] * w10 + q01.right[i] * w01 + q11.right[i] * w11;
  }
  const float dL = static_cast<float>(q00.delayL) * w00 + static_cast<float>(q10.delayL) * w10 +
                   static_cast<float>(q01.delayL) * w01 + static_cast<float>(q11.delayL) * w11;
  const float dR = static_cast<float>(q00.delayR) * w00 + static_cast<float>(q10.delayR) * w10 +
                   static_cast<float>(q01.delayR) * w01 + static_cast<float>(q11.delayR) * w11;
  outInterp.delayL = static_cast<uint8_t>(
      dxca::generated::system_guards::clampHrirDelayTap(std::llround(dL), taps));
  outInterp.delayR = static_cast<uint8_t>(
      dxca::generated::system_guards::clampHrirDelayTap(std::llround(dR), taps));
}

}  // namespace dxca::dsp
