// SPDX-License-Identifier: LGPL-2.1-or-later
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "pbt_harness.hpp"
#include "xaudio2_math.hpp"
#include "xwma_decoder.hpp"

namespace {

using namespace dxca::xaudio2;
using dxca::test::SplitMix64;

float uniformF(SplitMix64& rng, float lo, float hi) {
  const double unit =
      static_cast<double>(rng.nextU64() & 0xFFFFFFULL) / static_cast<double>(0x1000000ULL);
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
      0x00,        // pred=0
      0x00, 0x01,  // delta=256
      0x64, 0x00,  // samp1=100
      0x00, 0x00,  // samp2=0
      0x12,        // nibbles +1, +2
      0xF0,        // nibbles -1 (0xF -> -1), 0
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
  if (!require(out[0] == 0 && out[1] == 100 && out[2] == 356 && out[3] == 816,
               "MS-ADPCM mono exact prediction")) {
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
  if (!require(decodeMsAdpcmToS16(msStereo, msStereoCfg, out),
               "MS-ADPCM stereo decode returns true")) {
    return false;
  }
  if (!require(out.size() == 6u, "MS-ADPCM stereo 3 frames == 6 samples")) {
    return false;
  }
  if (!require(out[0] == 0 && out[1] == 0 && out[2] == 1000 && out[3] == -1000,
               "MS-ADPCM stereo header samples")) {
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
  imaStereo[5] = 0xFC;   // R=-1000
  imaStereo[6] = 0x0C;   // stepIndex=12
  imaStereo[8] = 0x11;   // L nibbles +1, +1
  imaStereo[12] = 0x99;  // R nibbles -1, -1
  ImaAdpcmConfig imaStCfg{};
  imaStCfg.channels = 2;
  imaStCfg.blockAlign = static_cast<uint16_t>(imaStereo.size());
  imaStCfg.samplesPerBlock = 9;
  if (!require(decodeImaAdpcmToS16(imaStereo, imaStCfg, out),
               "IMA-ADPCM stereo decode returns true")) {
    return false;
  }
  if (!require(out.size() == 18u && out[0] == 1000 && out[1] == -1000,
               "IMA-ADPCM stereo header frame")) {
    return false;
  }
  if (!require(out[2] > 1000 && out[3] < -1000,
               "IMA-ADPCM stereo diverges in expected L+/R- directions")) {
    return false;
  }
  return true;
}

bool testX3dAudioPhysicsAndPbt() {
  X3dHandleState state{};
  if (!require(x3dAudioInit(0x3u, 343.5f, state), "X3DAudioInitialize succeeds")) {
    return false;
  }
  if (!require(!x3dAudioInit(0x3u, 0.0f, state),
               "X3DAudioInitialize rejects zero speed of sound")) {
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
  x3dAudioCalculate(state, listener, rightEmitter,
                    kX3dCalculateMatrix | kX3dCalculateDelay | kX3dCalculateDoppler, out);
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
  if (!require(out.dopplerFactor < 0.95f && out.dopplerFactor > 0.1f,
               "receding emitter reduces doppler factor")) {
    return false;
  }

  // Randomized finite/bounds PBT across random coordinates and multi-channel layouts.
  SplitMix64 rng(0x5833443341554449ULL);
  std::vector<float> dynMatrix(16u, 0.0f);
  std::vector<float> dynDelays(8u, 0.0f);
  for (uint32_t i = 0; i < 300; ++i) {
    listener.position = {uniformF(rng, -20.0f, 20.0f), uniformF(rng, -5.0f, 5.0f),
                         uniformF(rng, -20.0f, 20.0f)};
    listener.velocity = {uniformF(rng, -60.0f, 60.0f), 0.0f, uniformF(rng, -60.0f, 60.0f)};
    X3dEmitterDesc em{};
    em.position = {uniformF(rng, -25.0f, 25.0f), uniformF(rng, -5.0f, 5.0f),
                   uniformF(rng, -25.0f, 25.0f)};
    em.velocity = {uniformF(rng, -60.0f, 60.0f), 0.0f, uniformF(rng, -60.0f, 60.0f)};
    em.curveDistanceScaler = uniformF(rng, 0.5f, 8.0f);
    em.dopplerScaler = uniformF(rng, 0.0f, 2.0f);
    const uint32_t srcCh = (i % 2u) + 1u;
    const uint32_t dstCh = (i % 3u == 0u) ? 6u : 2u;
    out.matrixCoefficients = dynMatrix.data();
    out.delayTimes = dynDelays.data();
    out.srcChannelCount = srcCh;
    out.dstChannelCount = dstCh;
    x3dAudioCalculate(state, listener, em,
                      kX3dCalculateMatrix | kX3dCalculateDelay | kX3dCalculateDoppler |
                          kX3dCalculateLpfDirect | kX3dCalculateReverb,
                      out);
    if (!require(std::isfinite(out.dopplerFactor) && out.dopplerFactor >= 0.1f &&
                     out.dopplerFactor <= 8.0f,
                 "doppler finite and clamped")) {
      return false;
    }
    for (uint32_t k = 0; k < srcCh * dstCh; ++k) {
      if (!require(std::isfinite(dynMatrix[k]) && dynMatrix[k] >= 0.0f && dynMatrix[k] <= 1.0001f,
                   "matrix gain bounded [0,1]")) {
        return false;
      }
    }
    for (uint32_t d = 0; d < dstCh; ++d) {
      if (!require(std::isfinite(dynDelays[d]) && dynDelays[d] >= 0.0f && dynDelays[d] <= 0.601f,
                   "relative ITD delay bounded in [0, 0.6] ms")) {
        return false;
      }
    }
  }

  // Phase X4 X3DAudio 1.0-1.7 spec regressions:
  // 1. Default LPFDirect (1->0.75), LPFReverb (0.75), and [0,2] volume/reverb curve boost.
  listener.position = {0.0f, 0.0f, 0.0f};
  listener.velocity = {0.0f, 0.0f, 0.0f};
  {
    X3dEmitterDesc farEm{};
    farEm.position = {0.0f, 0.0f, 2.0f};
    farEm.curveDistanceScaler = 1.0f;
    X3dSettingsOut farOut{};
    x3dAudioCalculate(state, listener, farEm, kX3dCalculateLpfDirect | kX3dCalculateLpfReverb,
                      farOut);
    if (!require(std::fabs(farOut.lpfDirectCoefficient - 0.75f) < 1e-3f &&
                     std::fabs(farOut.lpfReverbCoefficient - 0.75f) < 1e-3f,
                 "X3DAudio default LPFDirect(>=1)=0.75 and LPFReverb=0.75")) {
      return false;
    }

    const X3dDistancePoint boostCurve[2] = {{0.0f, 1.8f}, {1.0f, 1.8f}};
    X3dEmitterDesc boostEm{};
    boostEm.position = {0.0f, 0.0f, 0.5f};
    boostEm.volumeCurve = boostCurve;
    boostEm.volumeCurveCount = 2u;
    boostEm.reverbCurve = boostCurve;
    boostEm.reverbCurveCount = 2u;
    float monoMat[1] = {0.0f};
    X3dSettingsOut boostOut{};
    boostOut.matrixCoefficients = monoMat;
    boostOut.srcChannelCount = 1u;
    boostOut.dstChannelCount = 1u;
    x3dAudioCalculate(state, listener, boostEm, kX3dCalculateMatrix | kX3dCalculateReverb,
                      boostOut);
    if (!require(monoMat[0] > 1.7f && boostOut.reverbLevel > 1.7f,
                 "X3DAudio preserves [0, 2.0] volume/reverb curve range")) {
      return false;
    }
  }

  // 2. Speaker-mask routing: 2.1 (0xB) puts LFE at slot 2; 5.0 (0x37) has NO LFE; X3DAUDIO_2PI routes LFE only.
  {
    X3dHandleState st21{};
    x3dAudioInit(0x0Bu, 343.5f, st21);  // FL, FR, LFE
    float mat21[6] = {};
    float az[2] = {0.0f, 6.2831853f};  // ch0 = normal, ch1 = X3DAUDIO_2PI dedicated LFE
    X3dEmitterDesc em21{};
    em21.position = {0.0f, 0.0f, 0.5f};
    em21.channelAzimuths = az;
    X3dSettingsOut out21{};
    out21.matrixCoefficients = mat21;
    out21.srcChannelCount = 2u;
    out21.dstChannelCount = 3u;
    x3dAudioCalculate(st21, listener, em21, kX3dCalculateMatrix | kX3dCalculateRedirectToLfe,
                      out21);
    // Destination-major layout: matrix[dst * srcCh + src] (srcCh=2, dstCh=3: FL, FR, LFE).
    if (!require(mat21[0 * 2 + 1] == 0.0f && mat21[1 * 2 + 1] == 0.0f && mat21[2 * 2 + 0] > 0.4f &&
                     mat21[2 * 2 + 1] > 0.4f,
                 "2.1 layout puts LFE at slot 2 and X3DAUDIO_2PI routes exclusively to LFE")) {
      return false;
    }
  }

  // 3. Zero-channel OOB guard & zero-cone / NaN cone safety.
  {
    X3dCone zeroCone{0.0f, 0.0f, 1.0f, 0.5f, 0.0f, 0.5f, 1.0f, 0.5f};
    const float gZero = evalConeGain(zeroCone, 1.0f, false, false);
    const float gNan =
        evalConeGain(zeroCone, std::numeric_limits<float>::quiet_NaN(), false, false);
    if (!require(std::isfinite(gZero) && std::isfinite(gNan),
                 "evalConeGain handles zero-cone and NaN")) {
      return false;
    }
    float sentinel = 42.0f;
    X3dSettingsOut zeroOut{};
    zeroOut.matrixCoefficients = &sentinel;
    zeroOut.delayTimes = &sentinel;
    zeroOut.srcChannelCount = 0u;
    zeroOut.dstChannelCount = 0u;
    x3dAudioCalculate(state, listener, rightEmitter, kX3dCalculateMatrix | kX3dCalculateDelay,
                      zeroOut);
    if (!require(sentinel == 42.0f, "X3DAudio 0-channel output never writes out of bounds")) {
      return false;
    }
  }
  return true;
}

bool testReverbAndFilterLowering() {
  static_assert(sizeof(DxcaXAudio2FxReverbParams) == 52u, "XAudio2 2.7 reverb struct must be 52B");
  static_assert(sizeof(DxcaXAudio2FxReverbParams28) == 53u,
                "XAudio2 2.8 reverb struct must be 53B");
  static_assert(sizeof(DxcaXAudio2FxReverbParams29) == 57u,
                "XAudio2 2.9 reverb struct must be 57B");

  DxcaXAudio2FxReverbParams rev{};
  rev.decayTime = 3.5f;
  rev.wetDryMix = 60.0f;
  rev.roomFilterFreq = 4500.0f;
  rev.roomFilterMain = -6.0f;
  rev.reverbGain = 3.0f;
  const EfxReverbScalarParams efx = reverbParamsToEfx(rev);
  if (!require(efx.decayTime > 3.0f && std::abs(efx.wetGain - 0.6f) < 1e-4f,
               "reverb decay/wetDry lowered cleanly")) {
    return false;
  }
  if (!require(efx.gain > 0.45f && efx.gain < 0.55f,
               "-6dB room filter maps near 0.5 linear gain")) {
    return false;
  }

  const EfxFilterScalarParams lp = filterParamsToEfx(XaFilterType::LowPass, 0.25f, 1.0f);
  const EfxFilterScalarParams hp = filterParamsToEfx(XaFilterType::HighPass, 0.5f, 1.0f);
  const EfxFilterScalarParams bp = filterParamsToEfx(XaFilterType::BandPass, 0.4f, 0.5f);
  const EfxFilterScalarParams nt = filterParamsToEfx(XaFilterType::Notch, 0.35f, 0.25f);
  const EfxFilterScalarParams lp1 = filterParamsToEfx(XaFilterType::LowPassOnePole, 0.25f, 1.0f);
  const EfxFilterScalarParams hp1 = filterParamsToEfx(XaFilterType::HighPassOnePole, 0.5f, 1.0f);
  if (!require(lp.filterType == DXCA_EFX_FILTER_LOWPASS && std::abs(lp.gainHf - 0.25f) < 1e-3f &&
                   lp.gainLf < 0.99f,
               "LowPass lowers to EFX LPF with Q encoding")) {
    return false;
  }
  if (!require(hp.filterType == DXCA_EFX_FILTER_HIGHPASS && hp.gainLf < 0.8f,
               "HighPass lowers to EFX HPF")) {
    return false;
  }
  if (!require(bp.filterType == DXCA_EFX_FILTER_BANDPASS &&
                   nt.filterType == DXCA_EFX_FILTER_NOTCH &&
                   lp1.filterType == DXCA_EFX_FILTER_LOWPASS_1P &&
                   hp1.filterType == DXCA_EFX_FILTER_HIGHPASS_1P,
               "BandPass/Notch/1-pole LP/HP lower to distinct active filter types")) {
    return false;
  }

  // ReverbConvertI3DL2ToNative (2.7 2-arg and 2.9 3-arg sevenDotOneReverb).
  DxcaXAudio2FxReverbI3dl2Params i3dl2{};
  i3dl2.wetDryMix = 80.0f;
  i3dl2.room = -1000;
  i3dl2.decayTime = 2.5f;
  DxcaXAudio2FxReverbParams29 nat51{}, nat71{};
  DxcaXAudio2FxReverbParams nat27{};
  reverbConvertI3dl2ToNative(i3dl2, nat51, false);
  reverbConvertI3dl2ToNative(i3dl2, nat71, true);
  reverbConvertI3dl2ToNative(i3dl2, nat27);
  if (!require(std::fabs(nat51.wetDryMix - 80.0f) < 1e-2f &&
                   std::fabs(nat51.decayTime - 2.5f) < 1e-2f && nat51.sideDelay == 0u &&
                   nat71.sideDelay == 5u && std::fabs(nat27.decayTime - 2.5f) < 1e-2f,
               "ReverbConvertI3DL2ToNative maps 2.7 and 2.9 (5.1/7.1) parameters")) {
    return false;
  }

  // Finite loop count up to 254 (no longer capped at 8).
  const auto lp50 = dxca::generated::frontend_math::computeXa2LoopPlan(1000u, 100u, 400u, 50u);
  if (!require(lp50.hasLoop && !lp50.infinite && lp50.loopReps == 51u && lp50.introFrames == 100u &&
                   lp50.outroFrames == 500u,
               "computeXa2LoopPlan preserves finite LoopCount up to 254")) {
    return false;
  }

  const float panRightMat[2] = {0.2f, 0.8f};
  float gain = 0.0f;
  float pan = 0.0f;
  computeMatrixGainPan(1u, 2u, panRightMat, 0.5f, gain, pan);
  if (!require(pan > 0.5f && gain > 0.1f && gain < 0.5f,
               "output matrix converts to positive pan and scaled gain")) {
    return false;
  }
  // XAudio2 spec: matrix[dst * srcChannels + src]. Stereo->stereo hard left = {1, 1, 0, 0}.
  const float hardLeft2x2[4] = {1.0f, 1.0f, 0.0f, 0.0f};
  computeMatrixGainPan(2u, 2u, hardLeft2x2, 1.0f, gain, pan);
  if (!require(pan < -0.9f && gain > 0.9f,
               "2x2 hard-left matrix[dst*srcCh+src] pans hard left (not centered)")) {
    return false;
  }
  // X3DAudioCalculate stereo emitter hard right must produce destination-major matrix that pans right.
  {
    X3dHandleState x3d{};
    x3dAudioInit(0x3u, 343.3f, x3d);
    X3dListenerDesc lis{};
    lis.orientFront = {0.0f, 0.0f, 1.0f};
    lis.orientTop = {0.0f, 1.0f, 0.0f};
    X3dEmitterDesc em{};
    em.position = {5.0f, 0.0f, 0.0f};
    em.channelCount = 2u;
    em.curveDistanceScaler = 1.0f;
    float mat2x2[4] = {};
    X3dSettingsOut dsp{};
    dsp.srcChannelCount = 2u;
    dsp.dstChannelCount = 2u;
    dsp.matrixCoefficients = mat2x2;
    x3dAudioCalculate(x3d, lis, em, 0x00000001u /*X3DAUDIO_CALCULATE_MATRIX*/, dsp);
    float sGain = 0.0f;
    float sPan = 0.0f;
    computeMatrixGainPan(2u, 2u, mat2x2, 1.0f, sGain, sPan);
    if (!require(sPan > 0.9f && sGain > 0.05f,
                 "X3DAudioCalculate stereo hard-right emitter round-trips to positive pan")) {
      return false;
    }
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
    if (!require(lastEndedIdx == totalBufs && q.buffersQueued() == 0u && streamEnded,
                 "queue drains all buffers + StreamEnd")) {
      return false;
    }
    if (!require(q.samplesPlayed(totalScheduledFrames * 4u + 16u) == totalScheduledFrames,
                 "final SamplesPlayed matches total queued frames")) {
      return false;
    }
  }
  return true;
}

bool testXwmaParsingAndDecoding() {
  XwmaFormatConfig cfg{};
  if (!require(
          parseXwmaWaveFormatRaw(kWaveFormatWmaAudio2, 2u, 44100u, 16000u, 1024u, 16u, {}, cfg) &&
              cfg.formatTag == kWaveFormatWmaAudio2 && cfg.channels == 2u &&
              cfg.blockAlign == 1024u,
          "xWMA 0x0161 format parse")) {
    return false;
  }

  // WAVE_FORMAT_EXTENSIBLE with WMAPro (0x0162) SubFormat + 6 bytes of trailing codec extraData.
  std::vector<uint8_t> extExtra(28u, 0u);
  extExtra[6] = 0x62u;
  extExtra[7] = 0x01u;
  extExtra[12] = 0x10u;
  extExtra[14] = 0x80u;
  extExtra[17] = 0xaau;
  extExtra[19] = 0x38u;
  extExtra[20] = 0x9bu;
  extExtra[21] = 0x71u;
  extExtra[22] = 0xDEu;
  extExtra[23] = 0xADu;
  extExtra[24] = 0xBEu;
  extExtra[25] = 0xEFu;
  extExtra[26] = 0x12u;
  extExtra[27] = 0x34u;
  if (!require(parseXwmaWaveFormatRaw(kWaveFormatExtensible, 2u, 48000u, 32000u, 2048u, 16u,
                                      extExtra, cfg) &&
                   cfg.formatTag == kWaveFormatWmaAudio3 && cfg.extraData.size() == 6u &&
                   cfg.extraData[0] == 0xDEu && cfg.extraData[5] == 0x34u,
               "xWMA extensible 0x0162 strips 22B header and preserves codec extraData")) {
    return false;
  }

  // Invalid metadata rejection (null, zero packetCount, non-monotonic cumulative bytes).
  const uint32_t badCumul[2] = {4096u, 2048u};
  XwmaBufferMeta badMeta{badCumul, 2u};
  uint32_t outBytes = 0u;
  if (!require(!validateXwmaBuffer(nullptr, 1024u, 1024u, &outBytes) &&
                   !validateXwmaBuffer(&badMeta, 2048u, 1024u, &outBytes),
               "xWMA rejects null or non-monotonic cumulative table")) {
    return false;
  }

  // Custom packet decoder callback + silence fallback + FIFO shadow queue progression.
  const uint32_t cumul[2] = {4096u, 8192u};  // 2 packets * 1024 stereo frames (4096 bytes each)
  XwmaBufferMeta meta{cumul, 2u};
  std::vector<uint8_t> wmaBytes(4096u, 0x5Au);
  std::vector<int16_t> pcm;
  auto fakePktDecode = [](std::span<const uint8_t>, const XwmaFormatConfig&,
                          std::vector<int16_t>& outS16, void* user) -> bool {
    auto* calls = static_cast<uint32_t*>(user);
    ++(*calls);
    outS16.assign(2048u, static_cast<int16_t>(777 * static_cast<int>(*calls)));
    return true;
  };
  uint32_t pktCalls = 0u;
  if (!require(decodeXwmaToS16(wmaBytes, cfg, meta, pcm, fakePktDecode, &pktCalls) &&
                   pktCalls == 2u && pcm.size() == 4096u && pcm[0] == 777 && pcm[2048] == 1554,
               "xWMA packet decoder slices packets and matches exact sample count")) {
    return false;
  }

  std::vector<int16_t> silenceFallback;
  if (!require(decodeXwmaToS16(wmaBytes, cfg, meta, silenceFallback) &&
                   silenceFallback.size() == 4096u && silenceFallback[0] == 0 &&
                   silenceFallback[4095] == 0,
               "xWMA silence fallback produces exact cumulative byte sample count")) {
    return false;
  }

  // Enqueue decoded xWMA frame count in XAudio2QueueShadow and verify FIFO OnBufferEnd.
  XAudio2QueueShadow q;
  q.reset();
  q.setBytesPerFrame(4u);
  q.enqueue({.context = uintptr_t{0xCAFEu},
             .decodedFrames = silenceFallback.size() / 2u,
             .decodedBytes = static_cast<uint32_t>(silenceFallback.size() * sizeof(int16_t)),
             .effectiveFrames = silenceFallback.size() / 2u,
             .endOfStream = true,
             .loopCount = 0u});
  std::vector<XaCallbackEvent> evs;
  q.advanceCursor(8192u, 1u, evs);
  bool sawEnd = false;
  for (const auto& ev : evs) {
    if (ev.kind == XaCallbackEvent::Kind::BufferEnd && ev.context == uintptr_t{0xCAFEu}) {
      sawEnd = true;
    }
  }
  return require(sawEnd && q.buffersQueued() == 0u, "xWMA decoded buffer retires in FIFO shadow");
}

bool testXapofxParameterMappings() {
  DxcaFxEqParams eq{};
  eq.frequencyCenter0 = 120.0f;
  eq.gain0 = 2.0f;
  eq.frequencyCenter1 = 600.0f;
  eq.gain1 = 0.5f;
  eq.bandwidth1 = 0.6f;
  eq.frequencyCenter2 = 2500.0f;
  eq.gain2 = 1.5f;
  eq.bandwidth2 = 0.8f;
  eq.frequencyCenter3 = 9000.0f;
  eq.gain3 = 3.0f;
  const FxEffectEfxMapping mEq = fxEqParamsToEfx(eq);
  if (!require(mEq.effect.effectType == DXCA_EFX_EFFECT_EQUALIZER &&
                   std::fabs(mEq.effect.reflectionsDelay - 120.0f) < 1e-3f &&
                   std::fabs(mEq.effect.gainLf - 2.0f) < 1e-3f &&
                   std::fabs(mEq.effect.gain - 0.5f) < 1e-3f &&
                   std::fabs(mEq.effect.lateReverbGain - 1.5f) < 1e-3f &&
                   std::fabs(mEq.effect.gainHf - 3.0f) < 1e-3f &&
                   std::fabs(mEq.wetGain - 1.0f) < 1e-3f,
               "fxEqParamsToEfx maps all 4 bands accurately")) {
    return false;
  }

  DxcaFxEchoParams echo{};
  echo.wetDryMix = 0.75f;
  echo.feedback = 0.6f;
  echo.delay = 1500.0f;
  const FxEffectEfxMapping mEcho = fxEchoParamsToEfx(echo);
  if (!require(mEcho.effect.effectType == DXCA_EFX_EFFECT_ECHO &&
                   std::fabs((mEcho.effect.reflectionsDelay + mEcho.effect.lateReverbDelay) -
                             1.5f) < 1e-3f &&
                   std::fabs(mEcho.effect.reflectionsGain - 0.6f) < 1e-3f &&
                   std::fabs(mEcho.wetGain - 0.75f) < 1e-3f,
               "fxEchoParamsToEfx conserves delay up to 2000ms and maps feedback/wetDryMix")) {
    return false;
  }

  DxcaFxLimiterParams lim{};
  lim.release = 3u;
  lim.loudness = 900u;
  const FxEffectEfxMapping mLim = fxLimiterParamsToEfx(lim);
  if (!require(
          mLim.effect.effectType == DXCA_EFX_EFFECT_COMPRESSOR && mLim.effect.decayHfLimit == 1u &&
              mLim.effect.density < 0.0f &&
              std::fabs(mLim.effect.lateReverbDelay - 0.003f) < 1e-5f &&
              std::fabs(mLim.effect.diffusion - 20.0f) < 0.05f,
          "fxLimiterParamsToEfx preserves exact release in [1,20] ms and 20:1 brickwall ratio")) {
    return false;
  }

  DxcaFxReverbSimpleParams rev{};
  rev.diffusion = 0.8f;
  rev.roomSize = 0.5f;
  const FxEffectEfxMapping mRev = fxReverbSimpleToEfx(rev);
  if (!require(mRev.effect.effectType == DXCA_EFX_EFFECT_REVERB && mRev.effect.decayTime > 1.0f &&
                   mRev.wetGain > 0.5f,
               "fxReverbSimpleToEfx lowers FXREVERB diffusion/roomSize")) {
    return false;
  }

  // Verify bidirectional TLA+<->C++ Xa2OperationSet table invariants (`NoUncommittedOpLeak`, `NoDestroyedVoiceCommit`).
  const auto s0 = stepXa2OpSet(false, "StageOp");
  const auto s1 = stepXa2OpSet(true, "StageOp");
  const auto cm = stepXa2OpSet(true, "CommitMatch");
  const auto ca = stepXa2OpSet(true, "CommitAll");
  const auto cmm = stepXa2OpSet(true, "CommitMismatch");
  const auto vd = stepXa2OpSet(true, "VoiceDestroy");
  const auto cEmpty = stepXa2OpSet(false, "CommitMatch");
  if (!require(s0.nextStaged && !s0.publishesLive && !s0.clearsStaged && s1.nextStaged &&
                   !s1.publishesLive && !cm.nextStaged && cm.publishesLive && cm.clearsStaged &&
                   !ca.nextStaged && ca.publishesLive && ca.clearsStaged && cmm.nextStaged &&
                   !cmm.publishesLive && !cmm.clearsStaged && !vd.nextStaged && !vd.publishesLive &&
                   vd.clearsStaged && !cEmpty.nextStaged && !cEmpty.publishesLive,
               "Xa2OperationSet bidirectional transition table invariants failed")) {
    return false;
  }

  // Verify NaN/Inf safety on malformed inputs.
  DxcaFxEchoParams nanEcho{};
  nanEcho.wetDryMix = std::numeric_limits<float>::quiet_NaN();
  nanEcho.feedback = std::numeric_limits<float>::infinity();
  nanEcho.delay = -100.0f;
  const FxEffectEfxMapping mNan = fxEchoParamsToEfx(nanEcho);
  return require(std::isfinite(mNan.wetGain) && std::isfinite(mNan.effect.reflectionsDelay) &&
                     std::isfinite(mNan.effect.reflectionsGain),
                 "XAPOFX mappers sanitize NaN/Inf inputs");
}

bool testQueueShadowLazyReplayHelpers() {
  XAudio2QueueShadow q;
  q.reset();
  q.setBytesPerFrame(4u);
  if (!require(!q.hasInfiniteLoop(), "empty queue hasInfiniteLoop is false")) {
    return false;
  }
  (void)q.enqueue({
      .context = 0x1111u,
      .decodedFrames = 100u,
      .decodedBytes = 400u,
      .effectiveFrames = 100u,
      .endOfStream = false,
      .loopCount = 0u,
      .bufferId = 2050u,
      .infiniteLoop = false,
  });
  (void)q.enqueue({
      .context = 0x2222u,
      .decodedFrames = 200u,
      .decodedBytes = 800u,
      .effectiveFrames = 200u,
      .endOfStream = true,
      .loopCount = 255u,
      .bufferId = 2051u,
      .infiniteLoop = true,
      .loopStartFrame = 16u,
      .loopLengthFrames = 128u,
  });
  if (!require(q.hasInfiniteLoop(), "hasInfiniteLoop detects queued infinite loop entry")) {
    return false;
  }
  std::vector<uint32_t> replayedIds;
  bool sawLoop = false;
  q.forEachQueued([&](const XaQueuedBufferDesc& d) {
    replayedIds.push_back(d.bufferId);
    if (d.infiniteLoop && d.loopStartFrame == 16u && d.loopLengthFrames == 128u) {
      sawLoop = true;
    }
  });
  if (!require(
          replayedIds.size() == 2u && replayedIds[0] == 2050u && replayedIds[1] == 2051u && sawLoop,
          "forEachQueued preserves FIFO order and loop region metadata")) {
    return false;
  }
  std::vector<XaCallbackEvent> ev;
  std::vector<uint32_t> done;
  q.advanceByProcessed(2u, false, ev, done);
  return require(!q.hasInfiniteLoop() && q.buffersQueued() == 0u,
                 "hasInfiniteLoop clears once entries complete");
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
  if (!testXwmaParsingAndDecoding()) {
    return 1;
  }
  if (!testXapofxParameterMappings()) {
    return 1;
  }
  if (!testQueueShadowLazyReplayHelpers()) {
    return 1;
  }
  std::printf(
      "[xaudio2-core-spec] PASS (ADPCM + xWMA + XAPOFX + X3DAudio PBT + reverb/filter + queue FIFO "
      "PBT)\n");
  return 0;
}
