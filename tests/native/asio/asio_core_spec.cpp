// SPDX-License-Identifier: LGPL-2.1-or-later
#include "asio/asio_core.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

using namespace dxca::asio;

void testRatesBuffersAndLatencies() {
  assert(isSupportedSampleRate(44100.0));
  assert(isSupportedSampleRate(48000.0));
  assert(isSupportedSampleRate(88200.0));
  assert(isSupportedSampleRate(96000.0));
  assert(!isSupportedSampleRate(22050.0));
  assert(!isSupportedSampleRate(192000.0));

  assert(clampBufferFrames(0) == kPreferredBufferFrames);
  assert(clampBufferFrames(16) == kMinBufferFrames);
  assert(clampBufferFrames(128) == 128);
  assert(clampBufferFrames(130) == 192);
  assert(clampBufferFrames(4096) == kMaxBufferFrames);

  long inLat = 0;
  long outLat = 0;
  computeLatencies(256, &inLat, &outLat);
  assert(inLat == 256 && outLat == 512);

  const uint64_t val = 0x123456789ABCDEF0ull;
  const AsioSplit64 sp = encodeSplit64(val);
  assert(sp.hi == 0x12345678u && sp.lo == 0x9ABCDEF0u);
  assert(decodeSplit64(sp) == val);
}

void testInt32PlanarFloatInterleavedRoundTrip() {
  constexpr uint32_t kFrames = 256u;
  std::vector<float> src(kFrames * 2u, 0.0f);
  for (uint32_t i = 0u; i < kFrames; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(kFrames);
    src[i * 2u] = static_cast<float>(0.6 * std::sin(6.283185307179586 * 3.0 * t));
    src[i * 2u + 1u] = static_cast<float>(0.4 * std::cos(6.283185307179586 * 5.0 * t));
  }

  std::vector<int32_t> ch0(kFrames, 0);
  std::vector<int32_t> ch1(kFrames, 0);
  std::vector<float> dst(kFrames * 2u, 0.0f);
  deinterleaveFloat32ToPlanarInt32(src.data(), ch0.data(), ch1.data(), kFrames);
  interleaveOutputPlanarInt32ToFloat32(ch0.data(), ch1.data(), dst.data(), kFrames);

  double maxErr = 0.0;
  for (size_t i = 0u; i < src.size(); ++i) {
    maxErr = std::max(maxErr, std::fabs(static_cast<double>(src[i]) - static_cast<double>(dst[i])));
  }
  assert(maxErr < 1.0e-5);
}

void testPanelSettingsHelpers() {
  const AsioPanelSettings def = sanitizePanelSettings(0, 0.0);
  assert(def.bufferFrames == kPreferredBufferFrames);
  assert(std::fabs(def.sampleRate - 48000.0) < 0.5);

  const AsioPanelSettings hi = sanitizePanelSettings(900, 96000.0);
  assert(hi.bufferFrames == 1024);
  assert(std::fabs(hi.sampleRate - 96000.0) < 0.5);

  assert(kPanelBufferOptions[nearestBufferOptionIndex(500)] == 512);
  assert(std::fabs(kPanelSampleRateOptions[nearestSampleRateOptionIndex(44100.0)] - 44100.0) < 0.5);
}

}  // namespace

int main() {
  testRatesBuffersAndLatencies();
  testInt32PlanarFloatInterleavedRoundTrip();
  testPanelSettingsHelpers();
  std::printf("[asio-core-spec] PASS\n");
  return 0;
}
