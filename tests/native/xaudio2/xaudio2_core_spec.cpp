// SPDX-License-Identifier: LGPL-2.1-or-later
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "pbt_harness.hpp"
#include "xaudio2/xaudio2_math.hpp"

namespace {

using namespace dxca::xaudio2;
using dxca::test::SplitMix64;

float uniformF(SplitMix64& rng, float lo, float hi) {
  const double unit = static_cast<double>(rng.nextU64() & 0xFFFFFFULL) / static_cast<double>(0x1000000ULL);
  return lo + static_cast<float>(unit) * (hi - lo);
}

bool require(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[xaudio2-core-spec] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

bool testMsAdpcmAndImaAdpcmDecoders() {
  // Mono MS-ADPCM block: pred=0 (256, 0), delta=256, samp1=100, samp2=0 + 2 nibble bytes (4 samples).
  // Expected decoded order: samp2(0), samp1(100), then 4 nibbles.
  const std::vector<uint8_t> msMono = {
      0x00,                   // pred=0
      0x00, 0x01,             // delta=256
      0x64, 0x00,             // samp1=100
      0x00, 0x00,             // samp2=0
      0x12,                   // nibbles +1, +2
      0xF0,                   // nibbles -1 (0xF -> -1), 0
  };
  std::vector<int16_t> out;
  MsAdpcmConfig msCfg{};
  msCfg.channels = 1;
  msCfg.blockAlign = static_cast<uint16_t>(msMono.size());
  msCfg.samplesPerBlock = 6;
  if (!require(decodeMsAdpcmToS16(msMono, msCfg, out), "MS-ADPCM mono decode returns true")) {
    return false;
  }
  if (!require(out.size() == 6u, "MS-ADPCM mono produces 6 samples")) {
    return false;
  }
  // s0=0, s1=100, s2 = 100 + 256 = 356 (delta->230), s3 = 356 + 2*230 = 816
  if (!require(out[0] == 0 && out[1] == 100 && out[2] == 356 && out[3] == 816, "MS-ADPCM mono exact prediction")) {
    return false;
  }

  // Stereo MS-ADPCM: verify alternating L/R nibbles and bounded range.
  const std::vector<uint8_t> msStereo = {
      0x00, 0x00,              // pred L=0, R=0
      0x40, 0x00, 0x80, 0x00,  // delta L=64, R=128
      0xE8, 0x03, 0x18, 0xFC,  // samp1 L=1000, R=-1000
      0x00, 0x00, 0x00, 0x00,  // samp2 L=0, R=0
      0x1F,                    // L=+1, R=-1
  };
  MsAdpcmConfig msStereoCfg{};
  msStereoCfg.channels = 2;
  msStereoCfg.blockAlign = static_cast<uint16_t>(msStereo.size());
  msStereoCfg.samplesPerBlock = 3;
  if (!require(decodeMsAdpcmToS16(msStereo, msStereoCfg, out), "MS-ADPCM stereo decode returns true")) {
    return false;
  }
  if (!require(out.size() == 6u, "MS-ADPCM stereo 3 frames == 6 samples")) {
    return false;
  }
  if (!require(out[0] == 0 && out[1] == 0 && out[2] == 1000 && out[3] == -1000, "MS-ADPCM stereo header samples")) {
    return false;
  }
  if (!require(out[4] == 1064 && out[5] == -1128, "MS-ADPCM stereo predicted L/R pair")) {
    return false;
  }

  // Mono IMA-ADPCM: preamble predictor=500, stepIndex=10 (step=19), 2 nibble bytes (4 samples).
  const std::vector<uint8_t> imaMono = {
      0xF4, 0x01, 0x0A, 0x00,  // pred=500, stepIndex=10
      0x20, 0x09,              // nibbles: 0, 2, 9 (-diff), 0
  };
  ImaAdpcmConfig imaCfg{};
  imaCfg.channels = 1;
  imaCfg.blockAlign = static_cast<uint16_t>(imaMono.size());
  imaCfg.samplesPerBlock = 5;
  if (!require(decodeImaAdpcmToS16(imaMono, imaCfg, out), "IMA-ADPCM mono decode returns true")) {
    return false;
  }
  if (!require(out.size() == 5u && out[0] == 500, "IMA-ADPCM mono initial sample == 500")) {
    return false;
  }
  // Nibble 0 at step 19 -> diff=2 -> 502, stepIndex -> 9 (step=17).
  // Nibble 2 at step 17 -> diff = 17/8 + 17/2 = 2 + 8 = 10 -> 512.
  if (!require(out[1] == 502 && out[2] == 512, "IMA-ADPCM mono step progression")) {
    return false;
  }

  // Stereo IMA-ADPCM: preamble (8 bytes) + 4 bytes L + 4 bytes R = 16 bytes -> 9 frames (18 samples).
  std::vector<uint8_t> imaStereo(16u, 0u);
  imaStereo[0] = 0xE8;
  imaStereo[1] = 0x03;  // L=1000
  imaStereo[2] = 0x0C;  // stepIndex=12
  imaStereo[4] = 0x18;
  imaStereo[5] = 0xFC;  // R=-1000
  imaStereo[6] = 0x0C;  // stepIndex=12
  imaStereo[8] = 0x11;  // L nibbles +1, +1
  imaStereo[12] = 0x99; // R nibbles -1, -1
  ImaAdpcmConfig imaStCfg{};
  imaStCfg.channels = 2;
  imaStCfg.blockAlign = static_cast<uint16_t>(imaStereo.size());
  imaStCfg.samplesPerBlock = 9;
  if (!require(decodeImaAdpcmToS16(imaStereo, imaStCfg, out), "IMA-ADPCM stereo decode returns true")) {
    return false;
  }
  if (!require(out.size() == 18u && out[0] == 1000 && out[1] == -1000, "IMA-ADPCM stereo header frame")) {
    return false;
  }
  if (!require(out[2] > 1000 && out[3] < -1000, "IMA-ADPCM stereo diverges in expected L+/R- directions")) {
    return false;
  }
  return true;
}

bool testX3dAudioPhysicsAndPbt() {
  X3dHandleState state{};
  if (!require(x3dAudioInit(0x3u, 343.5f, state), "X3DAudioInitialize succeeds")) {
    return false;
  }
  if (!require(!x3dAudioInit(0x3u, 0.0f, state), "X3DAudioInitialize rejects zero speed of sound")) {
    return false;
  }

  X3dListenerDesc listener{};
  listener.orientFront = {0.0f, 0.0f, 1.0f};
  listener.orientTop = {0.0f, 1.0f, 0.0f};
  listener.position = {0.0f, 0.0f, 0.0f};

  float matrix[2] = {};
  float delays[2] = {};
  X3dSettingsOut out{};
  out.matrixCoefficients = matrix;
  out.delayTimes = delays;
  out.srcChannelCount = 1;
  out.dstChannelCount = 2;

  X3dEmitterDesc rightEmitter{};
  rightEmitter.position = {4.0f, 0.0f, 1.0f};
  rightEmitter.curveDistanceScaler = 1.0f;
  x3dAudioCalculate(state, listener, rightEmitter, kX3dCalculateMatrix | kX3dCalculateDelay | kX3dCalculateDoppler, out);
  if (!require(matrix[1] > matrix[0], "emitter on +X pans louder to right channel")) {
    return false;
  }
  if (!require(delays[0] >= delays[1], "left ear has slightly higher ITD delay for +X source")) {
    return false;
  }

  X3dEmitterDesc approaching{};
  approaching.position = {0.0f, 0.0f, 10.0f};
  approaching.velocity = {0.0f, 0.0f, -50.0f};
  x3dAudioCalculate(state, listener, approaching, kX3dCalculateMatrix | kX3dCalculateDoppler, out);
  if (!require(out.dopplerFactor > 1.05f, "approaching emitter increases doppler factor")) {
    return false;
  }

  X3dEmitterDesc receding{};
  receding.position = {0.0f, 0.0f, 10.0f};
  receding.velocity = {0.0f, 0.0f, 50.0f};
  x3dAudioCalculate(state, listener, receding, kX3dCalculateMatrix | kX3dCalculateDoppler, out);
  if (!require(out.dopplerFactor < 0.95f && out.dopplerFactor > 0.1f, "receding emitter reduces doppler factor")) {
    return false;
  }

  // Randomized finite/bounds PBT across random coordinates and multi-channel layouts.
  SplitMix64 rng(0x5833443341554449ULL);
  std::vector<float> dynMatrix(16u, 0.0f);
  std::vector<float> dynDelays(8u, 0.0f);
  for (uint32_t i = 0; i < 300; ++i) {
    listener.position = {uniformF(rng, -20.0f, 20.0f), uniformF(rng, -5.0f, 5.0f), uniformF(rng, -20.0f, 20.0f)};
    listener.velocity = {uniformF(rng, -60.0f, 60.0f), 0.0f, uniformF(rng, -60.0f, 60.0f)};
    X3dEmitterDesc em{};
    em.position = {uniformF(rng, -25.0f, 25.0f), uniformF(rng, -5.0f, 5.0f), uniformF(rng, -25.0f, 25.0f)};
    em.velocity = {uniformF(rng, -60.0f, 60.0f), 0.0f, uniformF(rng, -60.0f, 60.0f)};
    em.curveDistanceScaler = uniformF(rng, 0.5f, 8.0f);
    em.dopplerScaler = uniformF(rng, 0.0f, 2.0f);
    const uint32_t srcCh = (i % 2u) + 1u;
    const uint32_t dstCh = (i % 3u == 0u) ? 6u : 2u;
    out.matrixCoefficients = dynMatrix.data();
    out.delayTimes = dynDelays.data();
    out.srcChannelCount = srcCh;
    out.dstChannelCount = dstCh;
    x3dAudioCalculate(
        state,
        listener,
        em,
        kX3dCalculateMatrix | kX3dCalculateDelay | kX3dCalculateDoppler | kX3dCalculateLpfDirect | kX3dCalculateReverb,
        out);
    if (!require(std::isfinite(out.dopplerFactor) && out.dopplerFactor >= 0.1f && out.dopplerFactor <= 8.0f, "doppler finite and clamped")) {
      return false;
    }
    for (uint32_t k = 0; k < srcCh * dstCh; ++k) {
      if (!require(std::isfinite(dynMatrix[k]) && dynMatrix[k] >= 0.0f && dynMatrix[k] <= 1.0001f, "matrix gain bounded [0,1]")) {
        return false;
      }
    }
    for (uint32_t d = 0; d < dstCh; ++d) {
      if (!require(std::isfinite(dynDelays[d]) && dynDelays[d] >= 0.0f, "delay non-negative finite")) {
        return false;
      }
    }
  }
  return true;
}

bool testReverbAndFilterLowering() {
  DxcaXAudio2FxReverbParams rev{};
  rev.decayTime = 3.5f;
  rev.wetDryMix = 60.0f;
  rev.roomFilterFreq = 4500.0f;
  rev.roomFilterMain = -6.0f;
  rev.reverbGain = 3.0f;
  const EfxReverbScalarParams efx = reverbParamsToEfx(rev);
  if (!require(efx.decayTime > 3.0f && std::abs(efx.wetGain - 0.6f) < 1e-4f, "reverb decay/wetDry lowered cleanly")) {
    return false;
  }
  if (!require(efx.gain > 0.45f && efx.gain < 0.55f, "-6dB room filter maps near 0.5 linear gain")) {
    return false;
  }

  const EfxFilterScalarParams lp = filterParamsToEfx(XaFilterType::LowPass, 0.25f, 1.0f);
  const EfxFilterScalarParams hp = filterParamsToEfx(XaFilterType::HighPass, 0.5f, 1.0f);
  if (!require(lp.filterType == 1u && std::abs(lp.gainHf - 0.25f) < 1e-4f, "LowPass lowers to EFX LPF")) {
    return false;
  }
  if (!require(hp.filterType == 2u && hp.gainLf < 0.8f, "HighPass lowers to EFX HPF")) {
    return false;
  }

  const float panRightMat[2] = {0.2f, 0.8f};
  float gain = 0.0f;
  float pan = 0.0f;
  computeMatrixGainPan(1u, 2u, panRightMat, 0.5f, gain, pan);
  if (!require(pan > 0.5f && gain > 0.1f && gain < 0.5f, "output matrix converts to positive pan and scaled gain")) {
    return false;
  }
  return true;
}

bool testQueueShadowFifoPbt() {
  SplitMix64 rng(0x58415544494F32ULL);
  std::vector<XaCallbackEvent> events;

  for (uint32_t trace = 0; trace < 250; ++trace) {
    XAudio2QueueShadow q;
    q.reset();
    q.setBytesPerFrame(4u);

    const uint32_t totalBufs = rng.range(3u, 8u);
    std::vector<uint64_t> bufFrames(totalBufs);
    uint64_t totalScheduledFrames = 0u;
    for (uint32_t b = 0; b < totalBufs; ++b) {
      const uint64_t frames = rng.range(64u, 576u);
      bufFrames[b] = frames;
      totalScheduledFrames += frames;
      q.enqueue({
          .context = static_cast<uintptr_t>(0x1000u + b),
          .decodedFrames = frames,
          .decodedBytes = frames * 4u,
          .effectiveFrames = frames,
          .endOfStream = (b + 1u == totalBufs),
          .loopCount = (b == 1u && (trace % 3u == 0u)) ? 1u : 0u,
      });
    }
    if (!require(q.buffersQueued() == totalBufs, "all buffers initially queued")) {
      return false;
    }

    uint64_t playBytes = 0u;
    uint32_t rawProcessed = 0u;
    uint32_t lastEndedIdx = 0u;
    bool streamEnded = false;
    uint64_t lastSamples = 0u;

    for (uint32_t step = 0; step < 30 && q.buffersQueued() > 0u; ++step) {
      playBytes += static_cast<uint64_t>(rng.range(32u, 288u)) * 4u;
      if ((step % 4u) == 3u && rawProcessed < totalBufs) {
        ++rawProcessed;
      }
      q.advanceCursor(playBytes, rawProcessed, events);
      const uint64_t curSamples = q.samplesPlayed(playBytes);
      if (!require(curSamples >= lastSamples, "SamplesPlayed is monotonic")) {
        return false;
      }
      lastSamples = curSamples;

      for (const auto& ev : events) {
        if (ev.kind == XaCallbackEvent::Kind::BufferEnd) {
          const uint32_t idx = static_cast<uint32_t>(ev.context - 0x1000u);
          if (!require(idx == lastEndedIdx, "OnBufferEnd delivered in strict FIFO order")) {
            return false;
          }
          ++lastEndedIdx;
        } else if (ev.kind == XaCallbackEvent::Kind::StreamEnd) {
          streamEnded = true;
        }
      }
    }

    // Finish draining remaining bytes.
    q.advanceCursor(totalScheduledFrames * 4u + 16u, totalBufs, events);
    for (const auto& ev : events) {
      if (ev.kind == XaCallbackEvent::Kind::BufferEnd) {
        const uint32_t idx = static_cast<uint32_t>(ev.context - 0x1000u);
        if (!require(idx == lastEndedIdx, "OnBufferEnd tail strict FIFO order")) {
          return false;
        }
        ++lastEndedIdx;
      } else if (ev.kind == XaCallbackEvent::Kind::StreamEnd) {
        streamEnded = true;
      }
    }
    if (!require(lastEndedIdx == totalBufs && q.buffersQueued() == 0u && streamEnded, "queue drains all buffers + StreamEnd")) {
      return false;
    }
    if (!require(q.samplesPlayed(totalScheduledFrames * 4u + 16u) == totalScheduledFrames, "final SamplesPlayed matches total queued frames")) {
      return false;
    }
  }
  return true;
}

}  // namespace

int main() {
  if (!testMsAdpcmAndImaAdpcmDecoders()) {
    return 1;
  }
  if (!testX3dAudioPhysicsAndPbt()) {
    return 1;
  }
  if (!testReverbAndFilterLowering()) {
    return 1;
  }
  if (!testQueueShadowFifoPbt()) {
    return 1;
  }
  std::printf("[xaudio2-core-spec] PASS (ADPCM + X3DAudio PBT + reverb/filter + queue FIFO PBT)\n");
  return 0;
}
