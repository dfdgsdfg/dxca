// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "dxca/rt_annotations.hpp"

#include <array>
#include <cstdint>

namespace dxca::dsp {

inline constexpr uint32_t kHrirTaps = 32u;
inline constexpr uint32_t kHrirAzBins = 24u;
inline constexpr uint32_t kHrirElBins = 5u;

struct HrirEntry {
  std::array<float, kHrirTaps> left{};
  std::array<float, kHrirTaps> right{};
  uint8_t delayL = 0u;
  uint8_t delayR = 0u;
  uint16_t reserved = 0u;
};

struct HrirTable {
  uint32_t sampleRate = 48000u;
  uint32_t azBins = kHrirAzBins;
  uint32_t elBins = kHrirElBins;
  uint32_t taps = kHrirTaps;
  std::array<HrirEntry, kHrirAzBins * kHrirElBins> entries{};
};

// Pure RT-safe closed-form minimum-phase KEMAR-calibrated HRIR builder (zero allocs).
void buildDefaultKemarTable(uint32_t sampleRate, HrirTable& outTable) noexcept DXCA_RT_NONBLOCKING;

// Bilinearly interpolates an HRIR pair for azimuth [-180..180] deg (0 = front, +90 = right)
// and elevation [-40..+40] deg.
void sampleHrirPair(const HrirTable& table, float azDeg, float elDeg,
                    HrirEntry& outInterp) noexcept DXCA_RT_NONBLOCKING;

}  // namespace dxca::dsp
