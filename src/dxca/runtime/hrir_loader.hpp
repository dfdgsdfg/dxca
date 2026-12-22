// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BACK-1.3 | lean: DxcaCore.WireValidate, DxcaCore.GraphAndHrir, DxcaCore.SystemGuards
#pragma once

#include "dsp/hrtf_hrir.hpp"
#include "generated/system_guards.generated.hpp"
#include "protocol/wire_validate.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <expected>
#include <memory>
#include <span>
#include <vector>

namespace dxca::runtime {

enum class HrirLoadError : uint8_t {
  InvalidPath = 1u,
  OpenFailed = 2u,
  SizeOutOfRange = 3u,
  UnknownMagic = 4u,
  InvalidHeader = 5u,
  InvalidDimensions = 6u,
  NonFiniteData = 7u,
};

// Cold non-RT HRIR dataset loader supporting prebaked DXHR v1 ("DXHR") and v2 ("DXH2") tables.
inline std::expected<std::unique_ptr<dsp::HrirTable>, HrirLoadError> tryLoadHrirTableFromSpan(
    std::span<const uint8_t> raw, uint32_t targetSampleRate) {
  const size_t got = raw.size();
  if (got < protocol::kDxhrV1HeaderBytes || got > protocol::kDxhrV1MaxFileBytes) {
    return std::unexpected(HrirLoadError::SizeOutOfRange);
  }

  auto readU16 = [&](size_t off) -> uint16_t {
    return static_cast<uint16_t>(raw[off]) | (static_cast<uint16_t>(raw[off + 1u]) << 8u);
  };
  auto readU32 = [&](size_t off) -> uint32_t {
    return static_cast<uint32_t>(raw[off]) | (static_cast<uint32_t>(raw[off + 1u]) << 8u) |
           (static_cast<uint32_t>(raw[off + 2u]) << 16u) |
           (static_cast<uint32_t>(raw[off + 3u]) << 24u);
  };
  auto readF32 = [&](size_t off) -> float { return std::bit_cast<float>(readU32(off)); };
  const uint32_t magic = readU32(0u);

  // DXHR v2 ("DXH2") path: validated via Lean-extracted GraphAndHrir.validateDxhrV2Spec.
  if (magic == protocol::kDxhrV2Magic) {
    if (got < 24u) {
      return std::unexpected(HrirLoadError::InvalidHeader);
    }
    const uint16_t version = readU16(4u);
    const uint16_t flags = readU16(6u);
    const uint32_t sr = readU32(8u);
    const uint32_t azBins = readU32(12u);
    const uint32_t elBins = readU32(16u);
    const uint32_t taps = readU32(20u);
    if (!protocol::validateDxhrV2Header(magic, version, flags, got, sr, azBins, elBins, taps)) {
      return std::unexpected(HrirLoadError::InvalidHeader);
    }
    if (!dxca::generated::system_guards::validateHrirTableDims(
            azBins, elBins, taps, dsp::kHrirAzBins, dsp::kHrirElBins, dsp::kHrirTaps)) {
      return std::unexpected(HrirLoadError::InvalidDimensions);
    }
    auto table = std::make_unique<dsp::HrirTable>();
    table->sampleRate =
        dxca::generated::system_guards::sanitizeHrirSampleRate(sr, targetSampleRate);
    table->azBins = azBins;
    table->elBins = elBins;
    table->taps = taps;
    // Validate elevation angle table entries are finite.
    for (uint32_t ei = 0u; ei < elBins; ++ei) {
      const float elAngle = readF32(24u + static_cast<size_t>(ei) * sizeof(float));
      if (!std::isfinite(elAngle) || elAngle < -90.0f || elAngle > 90.0f) {
        return std::unexpected(HrirLoadError::NonFiniteData);
      }
    }
    size_t off = 24u + static_cast<size_t>(elBins) * sizeof(float);
    const size_t entryCount = static_cast<size_t>(azBins) * elBins;
    for (size_t i = 0u; i < entryCount; ++i) {
      const float dL = readF32(off);
      const float dR = readF32(off + 4u);
      off += 8u;
      if (!std::isfinite(dL) || !std::isfinite(dR)) {
        return std::unexpected(HrirLoadError::NonFiniteData);
      }
      auto& e = table->entries[i];
      e.delayL = static_cast<uint8_t>(
          dxca::generated::system_guards::clampHrirDelayTap(std::llround(dL), table->taps));
      e.delayR = static_cast<uint8_t>(
          dxca::generated::system_guards::clampHrirDelayTap(std::llround(dR), table->taps));
      const size_t leftOff = off;
      const size_t rightOff = off + static_cast<size_t>(taps) * sizeof(float);
      off = rightOff + static_cast<size_t>(taps) * sizeof(float);
      for (uint32_t k = 0u; k < taps; ++k) {
        const float lv = readF32(leftOff + static_cast<size_t>(k) * sizeof(float));
        const float rv = readF32(rightOff + static_cast<size_t>(k) * sizeof(float));
        if (!std::isfinite(lv) || !std::isfinite(rv)) {
          return std::unexpected(HrirLoadError::NonFiniteData);
        }
        e.left[k] = lv;
        e.right[k] = rv;
      }
    }
    return table;
  }

  // DXHR v1 ("DXHR") legacy path: validated via Lean-extracted WireValidate.validateDxhrV1Header.
  if (magic != protocol::kDxhrMagic) {
    return std::unexpected(HrirLoadError::UnknownMagic);
  }
  const uint32_t sr = readU32(4u);
  const uint32_t azBins = readU32(8u);
  const uint32_t elBins = readU32(12u);
  const uint32_t taps = readU32(16u);
  static_assert(protocol::kDxhrV1AzBins == dsp::kHrirAzBins &&
                protocol::kDxhrV1ElBins == dsp::kHrirElBins &&
                protocol::kDxhrV1Taps == dsp::kHrirTaps);
  if (!protocol::validateDxhrV1Header(magic, got, azBins, elBins, taps)) {
    return std::unexpected(HrirLoadError::InvalidHeader);
  }
  const size_t entryCount = static_cast<size_t>(azBins) * elBins;

  auto table = std::make_unique<dsp::HrirTable>();
  table->sampleRate = dxca::generated::system_guards::sanitizeHrirSampleRate(sr, targetSampleRate);
  table->azBins = azBins;
  table->elBins = elBins;
  table->taps = taps;
  size_t off = protocol::kDxhrV1HeaderBytes;
  for (size_t i = 0u; i < entryCount; ++i) {
    auto& e = table->entries[i];
    e.delayL =
        static_cast<uint8_t>(dxca::generated::system_guards::clampHrirDelayTap(raw[off++], taps));
    e.delayR =
        static_cast<uint8_t>(dxca::generated::system_guards::clampHrirDelayTap(raw[off++], taps));
    std::memcpy(e.left.data(), raw.data() + off, taps * sizeof(float));
    off += taps * sizeof(float);
    std::memcpy(e.right.data(), raw.data() + off, taps * sizeof(float));
    off += taps * sizeof(float);
    for (uint32_t k = 0u; k < taps; ++k) {
      if (!std::isfinite(e.left[k]) || !std::isfinite(e.right[k])) {
        return std::unexpected(HrirLoadError::NonFiniteData);
      }
    }
  }
  return table;
}

inline std::unique_ptr<dsp::HrirTable> loadHrirTableFromSpan(std::span<const uint8_t> raw,
                                                             uint32_t targetSampleRate) {
  auto res = tryLoadHrirTableFromSpan(raw, targetSampleRate);
  return res.has_value() ? std::move(*res) : nullptr;
}

inline std::expected<std::unique_ptr<dsp::HrirTable>, HrirLoadError> tryLoadHrirTableFromFile(
    const char* path, uint32_t targetSampleRate) {
  if (!path || path[0] == '\0') {
    return std::unexpected(HrirLoadError::InvalidPath);
  }
  std::FILE* fp = std::fopen(path, "rb");
  if (!fp) {
    return std::unexpected(HrirLoadError::OpenFailed);
  }
  std::fseek(fp, 0, SEEK_END);
  const long sz = std::ftell(fp);
  std::fseek(fp, 0, SEEK_SET);
  if (sz < static_cast<long>(protocol::kDxhrV1HeaderBytes) ||
      sz > static_cast<long>(protocol::kDxhrV1MaxFileBytes)) {
    std::fclose(fp);
    return std::unexpected(HrirLoadError::SizeOutOfRange);
  }
  std::vector<uint8_t> raw(static_cast<size_t>(sz));
  const size_t got = std::fread(raw.data(), 1u, raw.size(), fp);
  std::fclose(fp);
  return tryLoadHrirTableFromSpan(std::span<const uint8_t>(raw.data(), got), targetSampleRate);
}

inline std::unique_ptr<dsp::HrirTable> loadHrirTableFromFile(const char* path,
                                                             uint32_t targetSampleRate) {
  auto res = tryLoadHrirTableFromFile(path, targetSampleRate);
  return res.has_value() ? std::move(*res) : nullptr;
}

}  // namespace dxca::runtime
