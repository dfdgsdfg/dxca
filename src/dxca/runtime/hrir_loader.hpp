// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "dxca/dsp/hrtf_hrir.hpp"
#include "dxca/protocol/wire_validate.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

namespace dxca::runtime {

// Cold non-RT HRIR dataset loader supporting prebaked DXHR binary HRIR tables.
inline std::unique_ptr<dsp::HrirTable> loadHrirTableFromFile(const char* path,
                                                             uint32_t targetSampleRate) {
  if (!path || path[0] == '\0') {
    return nullptr;
  }
  std::FILE* fp = std::fopen(path, "rb");
  if (!fp) {
    return nullptr;
  }
  std::fseek(fp, 0, SEEK_END);
  const long sz = std::ftell(fp);
  std::fseek(fp, 0, SEEK_SET);
  if (sz < static_cast<long>(protocol::kDxhrV1HeaderBytes) ||
      sz > static_cast<long>(protocol::kDxhrV1MaxFileBytes)) {
    std::fclose(fp);
    return nullptr;
  }
  std::vector<uint8_t> raw(static_cast<size_t>(sz));
  const size_t got = std::fread(raw.data(), 1u, raw.size(), fp);
  std::fclose(fp);
  if (got < protocol::kDxhrV1HeaderBytes || std::memcmp(raw.data(), "DXHR", 4u) != 0) {
    return nullptr;
  }

  auto readU32 = [&](size_t off) -> uint32_t {
    return static_cast<uint32_t>(raw[off]) | (static_cast<uint32_t>(raw[off + 1u]) << 8u) |
           (static_cast<uint32_t>(raw[off + 2u]) << 16u) |
           (static_cast<uint32_t>(raw[off + 3u]) << 24u);
  };
  const uint32_t magic = readU32(0u);
  const uint32_t sr = readU32(4u);
  const uint32_t azBins = readU32(8u);
  const uint32_t elBins = readU32(12u);
  const uint32_t taps = readU32(16u);
  static_assert(protocol::kDxhrV1AzBins == dsp::kHrirAzBins &&
                protocol::kDxhrV1ElBins == dsp::kHrirElBins &&
                protocol::kDxhrV1Taps == dsp::kHrirTaps);
  if (!protocol::validateDxhrV1Header(magic, got, azBins, elBins, taps)) {
    return nullptr;
  }
  const size_t entryCount = static_cast<size_t>(azBins) * elBins;

  auto table = std::make_unique<dsp::HrirTable>();
  table->sampleRate = (sr >= 8000u && sr <= 192000u) ? sr : targetSampleRate;
  table->azBins = azBins;
  table->elBins = elBins;
  table->taps = taps;
  size_t off = protocol::kDxhrV1HeaderBytes;
  const uint8_t maxDelay = static_cast<uint8_t>(taps > 0u ? (taps - 1u) : 0u);
  for (size_t i = 0u; i < entryCount; ++i) {
    auto& e = table->entries[i];
    e.delayL = std::min<uint8_t>(raw[off++], maxDelay);
    e.delayR = std::min<uint8_t>(raw[off++], maxDelay);
    std::memcpy(e.left.data(), raw.data() + off, taps * sizeof(float));
    off += taps * sizeof(float);
    std::memcpy(e.right.data(), raw.data() + off, taps * sizeof(float));
    off += taps * sizeof(float);
    for (uint32_t k = 0u; k < taps; ++k) {
      if (!std::isfinite(e.left[k]) || !std::isfinite(e.right[k])) {
        return nullptr;
      }
    }
  }
  return table;
}

}  // namespace dxca::runtime
