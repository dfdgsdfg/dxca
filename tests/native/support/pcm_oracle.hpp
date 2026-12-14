#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <numbers>
#include <span>
#include <string>
#include <vector>

namespace dxca::test {

struct PcmMetrics {
  double rms = 0.0;
  double rmsDb = -std::numeric_limits<double>::infinity();
  float peak = 0.0f;
  double dcOffset = 0.0;
  bool hasNonFinite = false;
};

inline std::vector<float> generateSine(uint32_t frames, double freqHz, double sampleRate,
                                       float amplitude = 0.5f, double phaseOffsetRad = 0.0) {
  std::vector<float> out(frames);
  const double twoPi = 2.0 * std::numbers::pi;
  for (uint32_t i = 0; i < frames; ++i) {
    const double phase = phaseOffsetRad + twoPi * freqHz * static_cast<double>(i) / sampleRate;
    out[i] = amplitude * static_cast<float>(std::sin(phase));
  }
  return out;
}

inline std::vector<float> generateStereoSine(uint32_t frames, double leftHz, double rightHz,
                                             double sampleRate, float amplitude = 0.5f) {
  std::vector<float> out(static_cast<size_t>(frames) * 2u);
  const double twoPi = 2.0 * std::numbers::pi;
  for (uint32_t i = 0; i < frames; ++i) {
    const double t = static_cast<double>(i) / sampleRate;
    out[static_cast<size_t>(i) * 2u] = amplitude * static_cast<float>(std::sin(twoPi * leftHz * t));
    out[static_cast<size_t>(i) * 2u + 1u] =
        amplitude * static_cast<float>(std::sin(twoPi * rightHz * t));
  }
  return out;
}

inline std::vector<float> generateImpulse(uint32_t frames, uint32_t impulseFrame = 0u,
                                          float amplitude = 1.0f) {
  std::vector<float> out(frames, 0.0f);
  if (impulseFrame < frames) {
    out[impulseFrame] = amplitude;
  }
  return out;
}

inline std::vector<float> generateRamp(uint32_t frames, float startVal, float endVal) {
  std::vector<float> out(frames);
  if (frames == 0u) {
    return out;
  }
  if (frames == 1u) {
    out[0] = startVal;
    return out;
  }
  const double denom = static_cast<double>(frames - 1u);
  for (uint32_t i = 0; i < frames; ++i) {
    const double t = static_cast<double>(i) / denom;
    out[i] = static_cast<float>(static_cast<double>(startVal) +
                                t * (static_cast<double>(endVal) - static_cast<double>(startVal)));
  }
  return out;
}

inline PcmMetrics analyzeMono(std::span<const float> samples) {
  PcmMetrics m{};
  if (samples.empty()) {
    return m;
  }
  double sumSq = 0.0;
  double sum = 0.0;
  float maxAbs = 0.0f;
  for (float s : samples) {
    if (!std::isfinite(s)) {
      m.hasNonFinite = true;
      continue;
    }
    const double d = static_cast<double>(s);
    sum += d;
    sumSq += d * d;
    maxAbs = std::max(maxAbs, std::fabs(s));
  }
  const double n = static_cast<double>(samples.size());
  m.rms = std::sqrt(sumSq / n);
  m.rmsDb = (m.rms > 1e-12) ? (20.0 * std::log10(m.rms)) : -240.0;
  m.peak = maxAbs;
  m.dcOffset = sum / n;
  return m;
}

inline double measureSnrDb(std::span<const float> actual, std::span<const float> reference) {
  const size_t n = std::min(actual.size(), reference.size());
  if (n == 0u) {
    return -std::numeric_limits<double>::infinity();
  }
  double sigSq = 0.0;
  double noiseSq = 0.0;
  for (size_t i = 0; i < n; ++i) {
    const double ref = static_cast<double>(reference[i]);
    const double err = static_cast<double>(actual[i]) - ref;
    sigSq += ref * ref;
    noiseSq += err * err;
  }
  if (noiseSq <= 1e-24) {
    return 140.0;
  }
  if (sigSq <= 1e-24) {
    return -140.0;
  }
  return 10.0 * std::log10(sigSq / noiseSq);
}

inline double estimateDominantFreqHz(std::span<const float> samples, double sampleRate) {
  const size_t n = samples.size();
  if (n < 8u || sampleRate <= 0.0) {
    return 0.0;
  }
  const size_t halfBins = n / 2u;
  double bestMagSq = -1.0;
  size_t bestBin = 0u;
  std::vector<double> magSq(halfBins + 1u, 0.0);

  const double twoPiOverN = 2.0 * std::numbers::pi / static_cast<double>(n);
  for (size_t k = 1u; k < halfBins; ++k) {
    double re = 0.0;
    double im = 0.0;
    const double step = twoPiOverN * static_cast<double>(k);
    for (size_t i = 0; i < n; ++i) {
      const double angle = step * static_cast<double>(i);
      const double v = static_cast<double>(samples[i]);
      re += v * std::cos(angle);
      im -= v * std::sin(angle);
    }
    const double m2 = re * re + im * im;
    magSq[k] = m2;
    if (m2 > bestMagSq) {
      bestMagSq = m2;
      bestBin = k;
    }
  }

  double refinedBin = static_cast<double>(bestBin);
  if (bestBin > 1u && (bestBin + 1u) < halfBins) {
    const double y0 = std::sqrt(magSq[bestBin - 1u]);
    const double y1 = std::sqrt(magSq[bestBin]);
    const double y2 = std::sqrt(magSq[bestBin + 1u]);
    const double denom = (y0 - 2.0 * y1 + y2);
    if (std::fabs(denom) > 1e-12) {
      refinedBin += 0.5 * (y0 - y2) / denom;
    }
  }
  return refinedBin * sampleRate / static_cast<double>(n);
}

inline uint32_t countDiscontinuities(std::span<const float> samples, float maxDelta) {
  if (samples.size() < 2u) {
    return 0u;
  }
  uint32_t count = 0u;
  for (size_t i = 1u; i < samples.size(); ++i) {
    if (std::fabs(samples[i] - samples[i - 1u]) > maxDelta) {
      ++count;
    }
  }
  return count;
}

inline bool writeWavFloat32(const std::string& path, std::span<const float> interleaved,
                            uint32_t sampleRate, uint16_t channels) {
  if (channels == 0u || sampleRate == 0u) {
    return false;
  }
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    return false;
  }

  const uint32_t dataBytes = static_cast<uint32_t>(interleaved.size() * sizeof(float));
  const uint32_t riffChunkSize = 36u + dataBytes;
  const uint16_t audioFormat = 3u; /* IEEE float */
  const uint16_t bitsPerSample = 32u;
  const uint16_t blockAlign = static_cast<uint16_t>(channels * sizeof(float));
  const uint32_t byteRate = sampleRate * static_cast<uint32_t>(blockAlign);
  const uint32_t fmtChunkSize = 16u;

  auto writeU16 = [&](uint16_t v) {
    const char bytes[2] = {
        static_cast<char>(v & 0xFFu),
        static_cast<char>((v >> 8u) & 0xFFu),
    };
    out.write(bytes, 2);
  };
  auto writeU32 = [&](uint32_t v) {
    const char bytes[4] = {
        static_cast<char>(v & 0xFFu),
        static_cast<char>((v >> 8u) & 0xFFu),
        static_cast<char>((v >> 16u) & 0xFFu),
        static_cast<char>((v >> 24u) & 0xFFu),
    };
    out.write(bytes, 4);
  };

  out.write("RIFF", 4);
  writeU32(riffChunkSize);
  out.write("WAVE", 4);
  out.write("fmt ", 4);
  writeU32(fmtChunkSize);
  writeU16(audioFormat);
  writeU16(channels);
  writeU32(sampleRate);
  writeU32(byteRate);
  writeU16(blockAlign);
  writeU16(bitsPerSample);
  out.write("data", 4);
  writeU32(dataBytes);
  if (dataBytes > 0u) {
    out.write(reinterpret_cast<const char*>(interleaved.data()),
              static_cast<std::streamsize>(dataBytes));
  }
  return out.good();
}

}  // namespace dxca::test
