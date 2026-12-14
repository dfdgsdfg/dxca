#include "dxca/dsp/rt_kernel_stub.hpp"
#include "pcm_oracle.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "pcm_oracle_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

}  // namespace

int main() {
  constexpr uint32_t kSampleRate = 48000u;
  constexpr uint32_t kFrames = 1024u;
  constexpr double kFreqHz = 1500.0;  // 32 exact cycles at 48 kHz / 1024 frames.

  const auto input = dxca::test::generateSine(kFrames, kFreqHz, kSampleRate, 0.5f);
  const auto expected = dxca::test::generateSine(kFrames, kFreqHz, kSampleRate, 0.25f);
  std::vector<float> output(kFrames, 0.0f);

  // Process across two contiguous blocks to check block-boundary continuity.
  dxca::dsp::mixGainBlock({input.data(), 512u}, {output.data(), 512u}, 0.5f);
  dxca::dsp::mixGainBlock({input.data() + 512u, 512u}, {output.data() + 512u, 512u}, 0.5f);

  const auto metrics = dxca::test::analyzeMono(output);
  if (!check(!metrics.hasNonFinite, "output must be finite")) {
    return 1;
  }
  if (!check(std::fabs(metrics.peak - 0.25f) < 1e-3f, "peak gain mismatch")) {
    return 1;
  }
  if (!check(std::fabs(metrics.dcOffset) < 1e-4, "unexpected DC offset")) {
    return 1;
  }

  const double snrDb = dxca::test::measureSnrDb(output, expected);
  if (!check(snrDb > 100.0, "SNR below 100 dB")) {
    return 1;
  }

  const double estHz = dxca::test::estimateDominantFreqHz(output, kSampleRate);
  if (!check(std::fabs(estHz - kFreqHz) < 2.0, "dominant frequency mismatch")) {
    return 1;
  }

  // Max per-sample step for 1500 Hz at 48 kHz with 0.25 peak is ~0.049.
  const uint32_t clicks = dxca::test::countDiscontinuities(output, 0.06f);
  if (!check(clicks == 0u, "unexpected discontinuity across block boundary")) {
    return 1;
  }

  const auto stereo = dxca::test::generateStereoSine(256u, 440.0, 880.0, kSampleRate, 0.25f);
  const std::filesystem::path tmpWav =
      std::filesystem::temp_directory_path() / "dxca_pcm_oracle_smoke.wav";
  if (!check(dxca::test::writeWavFloat32(tmpWav.string(), stereo, kSampleRate, 2u),
             "WAV write failed")) {
    return 1;
  }
  const auto wavBytes = std::filesystem::file_size(tmpWav);
  std::filesystem::remove(tmpWav);
  if (!check(wavBytes == 44u + stereo.size() * sizeof(float), "unexpected WAV file size")) {
    return 1;
  }

  return 0;
}
