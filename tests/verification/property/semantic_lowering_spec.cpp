// SPDX-License-Identifier: LGPL-2.1-or-later
// Offline Semantic Lowering & MixerRt PCM Oracle Spec (Phases S1-S3).

#include "asio_core.hpp"
#include "dmusic_core.hpp"
#include "dsound_math.hpp"
#include "config/config_parser.hpp"
#include "dsp/mixer_rt.hpp"
#include "generated/peripheral_sem.generated.hpp"
#include "generated/spatial_ca.generated.hpp"
#include "protocol/efx_ir.hpp"
#include "sapi_core.hpp"
#include "wasapi_math.hpp"
#include "xact_core.hpp"
#include "xaudio2_math.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

namespace {

bool require(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "dxca-semantic-lowering-spec FAIL: %s\n", msg);
    return false;
  }
  return true;
}

float computeRms(const std::vector<float>& buf, size_t startFrame = 0u, size_t endFrame = 0u) {
  const size_t totalFrames = buf.size() / 2u;
  const size_t hi = (endFrame == 0u || endFrame > totalFrames) ? totalFrames : endFrame;
  if (startFrame >= hi) {
    return 0.0f;
  }
  double sumSq = 0.0;
  for (size_t f = startFrame; f < hi; ++f) {
    const double l = buf[f * 2u];
    const double r = buf[f * 2u + 1u];
    sumSq += l * l + r * r;
  }
  return static_cast<float>(std::sqrt(sumSq / static_cast<double>((hi - startFrame) * 2u)));
}

bool allFiniteAndBounded(const std::vector<float>& buf, float maxAbs) {
  for (float s : buf) {
    if (!std::isfinite(s) || std::fabs(s) > maxAbs) {
      return false;
    }
  }
  return true;
}

std::vector<float> makeImpulseBurst(size_t frames, size_t activeFrames = 256u) {
  std::vector<float> in(frames * 2u, 0.0f);
  constexpr float kTwoPi = 6.28318530717958647692f;
  for (size_t i = 0u; i < activeFrames && i < frames; ++i) {
    const float env = 1.0f - static_cast<float>(i) / static_cast<float>(activeFrames);
    const float s = 0.6f * env * std::sin(kTwoPi * 440.0f * static_cast<float>(i) / 48000.0f);
    in[i * 2u] = s;
    in[i * 2u + 1u] = s * 0.8f;
  }
  return in;
}

bool testMbMonotonicityAndBounds() {
  uint32_t prev = 0u;
  for (int32_t mb = -12000; mb <= 2500; mb += 25) {
    const uint32_t g = dxca::efx_ir::mbToGainMilli(mb, 10000u);
    if (!require(g >= prev, "mbToGainMilli must be monotonically non-decreasing")) {
      return false;
    }
    if (!require(g <= 10000u, "mbToGainMilli must respect maxMilli bound")) {
      return false;
    }
    if (mb <= -10000 && !require(g == 0u, "mbToGainMilli must mute at <= -10000 mB")) {
      return false;
    }
    prev = g;
  }
  return require(dxca::efx_ir::mbToGainMilli(0, 10000u) == 1000u, "0 mB == 1000 milli") &&
         require(dxca::efx_ir::mbToGainMilli(-600, 10000u) == 501u, "-600 mB == 501 milli") &&
         require(dxca::efx_ir::mbToGainMilli(-2000, 10000u) == 100u, "-2000 mB == 100 milli") &&
         require(dxca::efx_ir::mbToGainMilli(2000, 10000u) == 10000u, "+2000 mB == 10000 milli");
}

bool testEax20ParityAndRmsMonotonicity() {
  // Identical EAX 2.0 listener properties lowered by DSound and OpenAL must match bit-for-bit.
  const auto irDs = dxca::efx_ir::lowerEaxReverbIr(-1000, -400, 0, -1200, -200, -5, 5000, 850, 2500,
                                                   800, 7000, 11000, 0, 0x20u, true, 1000);
  const auto irOal = dxca::efx_ir::lowerEaxReverbIr(-1000, -400, 0, -1200, -200, -5, 5000, 850,
                                                    2500, 800, 7000, 11000, 0, 0x20u, true, 1000);
  const auto pDs = dxca::efx_ir::packReverbPayload(1u, DXCA_EFX_EFFECT_EAXREVERB, irDs);
  const auto pOal = dxca::efx_ir::packReverbPayload(1u, DXCA_EFX_EFFECT_EAXREVERB, irOal);
  if (!require(std::memcmp(&pDs, &pOal, sizeof(pDs)) == 0,
               "DSound and OpenAL EAX 2.0 payloads must be bit-identical")) {
    return false;
  }

  constexpr size_t kFrames = 4096u;
  const auto in = makeImpulseBurst(kFrames);

  dxca::dsp::FdnReverbState revA{};
  dxca::dsp::FdnReverbState revB{};
  std::vector<float> outA(kFrames * 2u, 0.0f);
  std::vector<float> outB(kFrames * 2u, 0.0f);
  revA.processBlock(in.data(), outA.data(), kFrames, 48000u, pDs, 1.0f);
  revB.processBlock(in.data(), outB.data(), kFrames, 48000u, pOal, 1.0f);
  if (!require(std::memcmp(outA.data(), outB.data(), outA.size() * sizeof(float)) == 0,
               "DSound and OpenAL EAX 2.0 rendered FDN PCM must be bit-identical")) {
    return false;
  }
  if (!require(allFiniteAndBounded(outA, 10.0f),
               "EAX 2.0 reverb output must be finite & bounded")) {
    return false;
  }

  // Zero-gain & lRoom <= -10000 silence oracle.
  const auto irMuted = dxca::efx_ir::lowerEaxReverbIr(-10000, 0, 0, 0, 0, -5, 7500, 1000, 2000,
                                                      1000, 7000, 11000, 0, 0x20u, true, 1000);
  const auto pMuted = dxca::efx_ir::packReverbPayload(2u, DXCA_EFX_EFFECT_EAXREVERB, irMuted);
  dxca::dsp::FdnReverbState revMuted{};
  std::vector<float> outMuted(kFrames * 2u, 0.0f);
  revMuted.processBlock(in.data(), outMuted.data(), kFrames, 48000u, pMuted, 1.0f);
  if (!require(computeRms(outMuted) == 0.0f, "lRoom=-10000 must render strict silence")) {
    return false;
  }

  std::vector<float> outZeroSlot(kFrames * 2u, 0.0f);
  revMuted.reset();
  revMuted.processBlock(in.data(), outZeroSlot.data(), kFrames, 48000u, pDs, 0.0f);
  if (!require(computeRms(outZeroSlot) == 0.0f, "slotGain=0 must render strict silence")) {
    return false;
  }

  // RMS monotonicity across lRoom = -2000 < -1000 < 0 mB.
  auto renderRoomRms = [&](int32_t lRoom) -> float {
    const auto ir = dxca::efx_ir::lowerEaxReverbIr(lRoom, 0, 0, -600, 0, -5, 7500, 1000, 2000, 1000,
                                                   7000, 11000, 0, 0x20u, true, 1000);
    const auto p = dxca::efx_ir::packReverbPayload(3u, DXCA_EFX_EFFECT_EAXREVERB, ir);
    dxca::dsp::FdnReverbState st{};
    std::vector<float> out(kFrames * 2u, 0.0f);
    st.processBlock(in.data(), out.data(), kFrames, 48000u, p, 1.0f);
    return computeRms(out);
  };
  const float rmsLow = renderRoomRms(-2000);
  const float rmsMid = renderRoomRms(-1000);
  const float rmsHigh = renderRoomRms(0);
  if (!require(rmsLow > 0.0f && rmsLow < rmsMid && rmsMid < rmsHigh,
               "FDN reverb RMS must increase strictly with lRoom")) {
    return false;
  }

  // EAX 1.0 generic (env = 0) silence vs cave (env = 8) non-silent tail.
  const auto pEax10Zero = dxca::dsound::lowerEax10ToEfx(10u, 0u, 0.8f, 0.0f, 0.5f);
  const auto pEax10Cave = dxca::dsound::lowerEax10ToEfx(11u, 8u, 0.8f, 0.0f, 0.5f);
  dxca::dsp::FdnReverbState rev10{};
  std::vector<float> out10Zero(kFrames * 2u, 0.0f);
  std::vector<float> out10Cave(kFrames * 2u, 0.0f);
  rev10.processBlock(in.data(), out10Zero.data(), kFrames, 48000u, pEax10Zero, 1.0f);
  rev10.reset();
  rev10.processBlock(in.data(), out10Cave.data(), kFrames, 48000u, pEax10Cave, 1.0f);
  return require(computeRms(out10Zero) == 0.0f && computeRms(out10Cave) > 1.0e-3f,
                 "EAX 1.0 env=0 must be silent and env=8 must render audible tail");
}

bool testXAudio2ReverbDisableLateFieldAndFx() {
  dxca::xaudio2::DxcaXAudio2FxReverbParams rev{};
  rev.wetDryMix = 100.0f;
  rev.roomFilterMain = 0.0f;
  rev.reflectionsGain = 0.0f;
  rev.reverbGain = 0.0f;
  rev.reflectionsDelay = 5u;
  rev.reverbDelay = 10u;
  rev.decayTime = 3.0f;

  const auto withLate = dxca::xaudio2::reverbParamsToEfx(rev, false);
  const auto noLate = dxca::xaudio2::reverbParamsToEfx(rev, true);
  if (!require(withLate.lateReverbGain > 0.5f && noLate.lateReverbGain == 0.0f,
               "XAudio2.9 disableLateField=true must strictly zero lateReverbGain")) {
    return false;
  }

  // Render impulse and verify late tail (frames 2048..4096, well past 256-frame burst + pre-delay) is silent when disabled.
  constexpr size_t kFrames = 4096u;
  const auto in = makeImpulseBurst(kFrames, 128u);
  auto toPayload = [](const dxca::xaudio2::EfxReverbScalarParams& r) {
    DxcaCmdEfxEffectPayload p{};
    p.effectType = DXCA_EFX_EFFECT_REVERB;
    p.density = r.density;
    p.diffusion = r.diffusion;
    p.gain = r.gain;
    p.gainHf = r.gainHf;
    p.gainLf = 1.0f;
    p.decayTime = r.decayTime;
    p.decayHfRatio = r.decayHfRatio;
    p.reflectionsGain = r.reflectionsGain;
    p.reflectionsDelay = r.reflectionsDelay;
    p.lateReverbGain = r.lateReverbGain;
    p.lateReverbDelay = r.lateReverbDelay;
    p.airAbsorptionGainHf = 0.994f;
    p.decayHfLimit = 1u;
    return p;
  };
  dxca::dsp::FdnReverbState stLate{};
  dxca::dsp::FdnReverbState stNoLate{};
  std::vector<float> outLate(kFrames * 2u, 0.0f);
  std::vector<float> outNoLate(kFrames * 2u, 0.0f);
  stLate.processBlock(in.data(), outLate.data(), kFrames, 48000u, toPayload(withLate), 1.0f);
  stNoLate.processBlock(in.data(), outNoLate.data(), kFrames, 48000u, toPayload(noLate), 1.0f);
  if (!require(computeRms(outLate, 2048u, kFrames) > 1.0e-3f &&
                   computeRms(outNoLate, 2048u, kFrames) == 0.0f,
               "disableLateField=true must produce zero late-reverb PCM tail")) {
    return false;
  }

  // FXECHO total delay conservation up to 600 ms.
  for (int32_t ms : {1, 50, 250, 400, 600}) {
    dxca::xaudio2::DxcaFxEchoParams ep{};
    ep.delay = static_cast<float>(ms);
    ep.feedback = 0.5f;
    ep.wetDryMix = 0.8f;
    const auto m = dxca::xaudio2::fxEchoParamsToEfx(ep);
    const float sumMs = (m.effect.reflectionsDelay + m.effect.lateReverbDelay) * 1000.0f;
    if (!require(std::fabs(sumMs - static_cast<float>(ms)) < 0.05f,
                 "FXECHO must conserve total delay up to 600 ms")) {
      return false;
    }
  }
  return true;
}

bool testAllAuxEffectsStabilityAndSilence() {
  constexpr size_t kFrames = 2048u;
  const auto in = makeImpulseBurst(kFrames, 1024u);
  const uint32_t types[] = {
      DXCA_EFX_EFFECT_ECHO,
      DXCA_EFX_EFFECT_CHORUS,
      DXCA_EFX_EFFECT_FLANGER,
      DXCA_EFX_EFFECT_DISTORTION,
      DXCA_EFX_EFFECT_EQUALIZER,
      DXCA_EFX_EFFECT_COMPRESSOR,
      DXCA_EFX_EFFECT_AUTOWAH,
      DXCA_EFX_EFFECT_RING_MODULATOR,
      DXCA_EFX_EFFECT_FREQUENCY_SHIFTER,
      DXCA_EFX_EFFECT_VOCAL_MORPHER,
      DXCA_EFX_EFFECT_PITCH_SHIFTER,
      DXCA_EFX_EFFECT_DEDICATED_LFE,
      DXCA_EFX_EFFECT_DEDICATED_DIALOGUE,
  };

  for (uint32_t t : types) {
    // Adversarial payload: extreme / out-of-range / NaN fields.
    DxcaCmdEfxEffectPayload adv{};
    adv.effectType = t;
    adv.density = 9999.0f;
    adv.diffusion = -9999.0f;
    adv.gain = std::numeric_limits<float>::quiet_NaN();
    adv.gainHf = std::numeric_limits<float>::infinity();
    adv.gainLf = -50.0f;
    adv.decayTime = 1.0e7f;
    adv.decayHfRatio = 50.0f;
    adv.reflectionsGain = 100.0f;
    adv.reflectionsDelay = 100.0f;
    adv.lateReverbGain = 100.0f;
    adv.lateReverbDelay = 100.0f;
    adv.airAbsorptionGainHf = -1.0f;
    adv.decayHfLimit = 0xFFFFu;

    dxca::dsp::AuxEffectState st{};
    std::vector<float> out(kFrames * 2u, 0.0f);
    st.processBlock(in.data(), out.data(), kFrames, 48000u, adv, 1.0f);
    if (!require(allFiniteAndBounded(out, 20.0f),
                 "AuxEffectState must stay finite and bounded under adversarial payload")) {
      return false;
    }

    // Strict silence when slotGain == 0.
    st.reset();
    std::vector<float> outSilent(kFrames * 2u, 0.0f);
    st.processBlock(in.data(), outSilent.data(), kFrames, 48000u, adv, 0.0f);
    if (!require(computeRms(outSilent) == 0.0f,
                 "AuxEffectState must render strict silence when slotGain == 0")) {
      return false;
    }
  }

  // Frequency shifter direction packing round-trip + active EAX version exclusivity.
  for (uint32_t l = 0u; l <= 2u; ++l) {
    for (uint32_t r = 0u; r <= 2u; ++r) {
      const uint32_t packed = dxca::efx_ir::packFreqShifterDirs(l, r);
      if (!require(dxca::efx_ir::unpackFreqShifterDirL(packed) == l &&
                       dxca::efx_ir::unpackFreqShifterDirR(packed) == r,
                   "packFreqShifterDirs round-trip mismatch")) {
        return false;
      }
    }
  }
  const auto s0 = dxca::efx_ir::selectActiveEaxSourceMb(0u, -100, -200, -300, -400, -500, -600,
                                                        -700, -800, -900);
  const auto s2 = dxca::efx_ir::selectActiveEaxSourceMb(2u, -100, -200, -300, -400, -500, -600,
                                                        -700, -800, -900);
  const auto s3 = dxca::efx_ir::selectActiveEaxSourceMb(3u, -100, -200, -300, -400, -500, -600,
                                                        -700, -800, -900);
  const auto s4 = dxca::efx_ir::selectActiveEaxSourceMb(4u, -100, -200, -300, -400, -500, -600,
                                                        -700, -800, -900);
  return require(s0.directMb == 0 && s0.occlusionMb == 0 && s0.obstructionMb == 0 &&
                     s2.directMb == -100 && s3.directMb == -400 && s4.directMb == -700,
                 "selectActiveEaxSourceMb exclusivity mismatch");
}

bool testSpatialDistanceDopplerAndAuhal() {
  namespace sp = dxca::generated::spatial_ca;

  // 1. LH <-> RH Z-flip bit-exact involution.
  for (uint32_t bits : {0x00000000u, 0x3F800000u, 0xBF800000u, 0x42C80000u, 0xFFFFFFFFu}) {
    if (!require(sp::flipZFloat32Bits(sp::flipZFloat32Bits(bits)) == bits,
                 "flipZFloat32Bits must be unconditionally involutive")) {
      return false;
    }
  }

  // 2. Distance models: unity at NONE / rolloff=0, antitone for INVERSE_CLAMPED & LINEAR_CLAMPED,
  //    and overflow-safe on UINT64_MAX inputs.
  for (uint32_t m = 0u; m <= 6u; ++m) {
    if (!require(sp::computeDistanceGainMicro(m, 5000u, 1000u, 10000u, 0u) == 1000000u,
                 "zero rolloff must yield unity gain")) {
      return false;
    }
  }
  if (!require(
          sp::computeDistanceGainMicro(DXCA_DIST_NONE, 99999u, 1000u, 10000u, 2000u) == 1000000u &&
              sp::computeDistanceGainMicro(DXCA_DIST_INVERSE_CLAMPED,
                                           std::numeric_limits<uint64_t>::max(), 1000u,
                                           std::numeric_limits<uint64_t>::max(),
                                           std::numeric_limits<uint64_t>::max()) <= 1000000u,
          "DXCA_DIST_NONE unity & overflow-safe extreme distance bounds")) {
    return false;
  }
  uint32_t prevInv = 1000000u;
  uint32_t prevLin = 1000000u;
  for (uint64_t d = 500u; d <= 12000u; d += 500u) {
    const uint32_t gInv =
        sp::computeDistanceGainMicro(DXCA_DIST_INVERSE_CLAMPED, d, 1000u, 10000u, 1000000u);
    const uint32_t gLin =
        sp::computeDistanceGainMicro(DXCA_DIST_LINEAR_CLAMPED, d, 1000u, 10000u, 1000000u);
    if (!require(gInv <= prevInv && gLin <= prevLin,
                 "clamped distance models must be monotonically non-increasing")) {
      return false;
    }
    prevInv = gInv;
    prevLin = gLin;
  }
  if (!require(prevLin == 0u, "LINEAR_CLAMPED at >= maxDist with rolloff=1 must reach 0")) {
    return false;
  }

  // 3. Doppler pitch bounds & zero-velocity unity.
  if (!require(sp::computeDopplerPitchNano(34330000, 1000000, 0, 0) == 1000000000ull,
               "Doppler at zero velocity must equal 1000000000 nano")) {
    return false;
  }
  for (int64_t v : {-50000000ll, -34000000ll, -5000000ll, 0ll, 5000000ll, 34000000ll, 50000000ll}) {
    const uint64_t p = sp::computeDopplerPitchNano(34330000, 1000000, v, -v);
    if (!require(p >= 125000000ull && p <= 4000000000ull,
                 "Doppler pitch must stay in [125000000, 4000000000] nano")) {
      return false;
    }
  }

  // 4. CoreAudio AUHAL negotiation + BT pop-guard + focus attenuation.
  for (uint32_t req : {0u, 8000u, 44100u, 48000u, 96000u, 384000u}) {
    const uint32_t r = sp::negotiateAuhalRate(req, 48000u);
    if (!require(r >= 44100u && r <= 192000u, "AUHAL negotiated rate must be in [44100, 192000]")) {
      return false;
    }
  }
  if (!require(sp::negotiateAuhalPeriodFrames(128u, true, true) >= 512u &&
                   sp::negotiateAuhalPeriodFrames(0u, false, false) == 256u &&
                   sp::negotiateAuhalPeriodFrames(16u, false, false) == 64u &&
                   sp::negotiateAuhalPeriodFrames(8192u, false, false) == 2048u,
               "AUHAL period negotiation & BT pop-guard bounds")) {
    return false;
  }
  if (!require(sp::computeFocusGainMilli(0u) == 1000u && sp::computeFocusGainMilli(500u) == 500u &&
                   sp::computeFocusGainMilli(1000u) == 0u && sp::computeFocusGainMilli(5000u) == 0u,
               "focus gain attenuation invariants")) {
    return false;
  }

  // 5. WASAPI gain/pan, NaN pitch rejection, XAudio2/XACT stereo identity unity, -inf dB silence,
  //    -80 dB millibel resolution, Echo wet=0 silence, and SAPI XML saturating delta.
  float wGain = 1.0f;
  float wPan = 1.0f;
  const float chVols[2] = {0.25f, 1.0f};
  dxca::wasapi::computeStereoGainPan(chVols, 2u, 0.8f, true, wGain, wPan);
  if (!require(wGain == 0.0f && wPan == 0.0f, "WASAPI muted must produce (0, 0)")) {
    return false;
  }
  dxca::wasapi::computeStereoGainPan(chVols, 2u, 0.8f, false, wGain, wPan);
  if (!require(wGain > 0.7f && wGain <= 0.81f && wPan > 0.7f && wPan <= 1.0f,
               "WASAPI unmuted stereo gain/pan mismatch")) {
    return false;
  }
  if (!require(dxca::wasapi::computeSampleRatePitchRatio(std::numeric_limits<float>::quiet_NaN(),
                                                         48000u) == 0.0f,
               "WASAPI NaN sample rate must return 0.0f")) {
    return false;
  }
  const float id2x2[4] = {1.0f, 0.0f, 0.0f, 1.0f};
  const float negId2x2[4] = {-1.0f, 0.0f, 0.0f, -1.0f};
  float mGain = 0.0f, mPan = 1.0f;
  dxca::xaudio2::computeMatrixGainPan(2u, 2u, id2x2, 1.0f, mGain, mPan);
  if (!require(std::fabs(mGain - 1.0f) < 1e-3f && std::fabs(mPan) < 1e-3f,
               "2x2 stereo identity matrix must yield unity gain (no -6 dB drop)")) {
    return false;
  }
  dxca::xaudio2::computeMatrixGainPan(2u, 2u, negId2x2, 1.0f, mGain, mPan);
  if (!require(std::fabs(mGain - 1.0f) < 1e-3f && std::fabs(mPan) < 1e-3f,
               "2x2 phase-inverted stereo matrix must preserve magnitude")) {
    return false;
  }
  if (!require(dxca::xact::xactDbToLinear(-std::numeric_limits<float>::infinity()) == 0.0f &&
                   dxca::xact::xactDbToLinear(std::numeric_limits<float>::quiet_NaN()) == 0.0f &&
                   dxca::xact::clampXactLinearGain(std::numeric_limits<float>::quiet_NaN()) == 0.0f,
               "XACT -inf/NaN dB and NaN gain must map cleanly to silence")) {
    return false;
  }
  if (!require(dxca::efx_ir::mbToGainMicro(-8000, 1000000u) == 100u &&
                   dxca::dmusic::dmusAttenuationMbToWinmmVol(-7000) > 0u,
               "mbToGainMicro must preserve -70..-80 dB resolution without -60 dB cliff")) {
    return false;
  }
  // Echo wet=0% and Chorus wet=0% must render strict silence (no sentinel override to 1.0).
  {
    constexpr size_t kF = 512u;
    const auto burst = makeImpulseBurst(kF, 128u);
    const auto echoZero = dxca::dsound::lowerDsfxEcho(1u, 0.0f, 50.0f, 20.0f, 20.0f, 0);
    const auto chorusZero =
        dxca::dsound::lowerDsfxChorus(2u, 0.0f, 50.0f, 25.0f, 1.0f, 1, 10.0f, 2);
    dxca::dsp::AuxEffectState stE{}, stC{};
    std::vector<float> outE(kF * 2u, 0.0f), outC(kF * 2u, 0.0f);
    stE.processBlock(burst.data(), outE.data(), kF, 48000u, echoZero, 1.0f);
    stC.processBlock(burst.data(), outC.data(), kF, 48000u, chorusZero, 1.0f);
    if (!require(computeRms(outE) == 0.0f && computeRms(outC) == 0.0f,
                 "Echo and Chorus wet=0% must render strict silence")) {
      return false;
    }
  }
  // Wave C regressions: DSFXParamEq semitones->octaves, X3DAudio cone lpfReverb, and INI inline comments.
  {
    const auto eq = dxca::dsound::lowerDsfxParamEq(5u, 1000.0f, 12.0f, 6.0f);
    if (!require(std::fabs(eq.density - 1.0f) < 1e-4f,
                 "DSFXParamEq 12 semitones must lower to 1.0 octave width")) {
      return false;
    }
    dxca::xaudio2::X3dHandleState hs{};
    dxca::xaudio2::x3dAudioInit(0x3u, 343.5f, hs);
    dxca::xaudio2::X3dListenerDesc l{};
    dxca::xaudio2::X3dEmitterDesc e{};
    dxca::xaudio2::X3dCone cone{};
    cone.innerAngle = 0.5f;
    cone.outerAngle = 1.0f;
    cone.innerVolume = 1.0f;
    cone.outerVolume = 0.5f;
    cone.innerLpf = 0.0f;
    cone.outerLpf = 1.0f;
    cone.innerReverb = 1.0f;
    cone.outerReverb = 0.5f;
    e.cone = &cone;
    e.orientFront = {0.0f, 0.0f, 1.0f};
    e.position = {0.0f, 0.0f, 2.0f};  // Emitter faces +Z away from listener at origin -> outer cone
    dxca::xaudio2::X3dSettingsOut out{};
    dxca::xaudio2::x3dAudioCalculate(
        hs, l, e, dxca::xaudio2::kX3dCalculateLpfDirect | dxca::xaudio2::kX3dCalculateLpfReverb,
        out);
    if (!require(out.lpfReverbCoefficient < 0.9f,
                 "X3DAudioCalculate must apply cone LPF attenuation to lpfReverbCoefficient")) {
      return false;
    }
    dxca::config::ResolvedConfig cfg{};
    dxca::config::parseIniString(
        "[default]\nperiod_frames = 512 # inline comment\nlog_path = \"/tmp/a#b.log\" # tail\n",
        "game.exe", cfg);
    if (!require(cfg.pod.periodFrames == 512u && std::string_view(cfg.logPath) == "/tmp/a#b.log",
                 "config_parser must strip inline comments only outside quotes")) {
      return false;
    }
  }
  return require(std::fabs(dxca::xact::xactPitchCentsToRatio(5000.0f) - 4.0f) < 1e-4f &&
                     std::fabs(dxca::xact::xactPitchCentsToRatio(-5000.0f) - 0.25f) < 1e-4f &&
                     dxca::xact::clampXactLinearGain(99.0f) == 4.0f,
                 "XACT pitch/gain clamp bounds");
}

bool testMultichannelDownmixPcmOracle() {
  // Verify 5.1 & 7.1 Center-only and LFE-only PCM buffers survive decodePcmToFloat + MixerRt
  // fold-down symmetrically (L == R > 0) and all-channel full-scale never clips (> 1.0).
  auto renderSoloChannel = [](uint32_t fmt, uint32_t chCount, uint32_t soloCh, bool allOnes) {
    constexpr uint32_t kBufFrames = 512u;
    std::vector<float> pcm(kBufFrames * chCount, 0.0f);
    for (uint32_t f = 0u; f < kBufFrames; ++f) {
      if (allOnes) {
        for (uint32_t c = 0u; c < chCount; ++c) {
          pcm[f * chCount + c] = 1.0f;
        }
      } else {
        pcm[f * chCount + soloCh] = 0.8f;
      }
    }
    const uint32_t byteLen = static_cast<uint32_t>(pcm.size() * sizeof(float));
    uint32_t outCh = 0u;
    uint32_t outFrames = 0u;
    uint32_t inBpf = 0u;
    if (!dxca::dsp::computeDecodedLayout(fmt, byteLen, &outCh, &outFrames, &inBpf) || outCh != 2u ||
        outFrames != kBufFrames) {
      return std::vector<float>{};
    }
    std::vector<float> decoded(kBufFrames * 2u, 0.0f);
    if (!dxca::dsp::decodePcmToFloat(pcm.data(), byteLen, fmt, decoded.data(),
                                     static_cast<uint32_t>(decoded.size()))) {
      return std::vector<float>{};
    }

    auto mixer = std::make_unique<dxca::dsp::MixerRt>();
    mixer->reset();
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView.interleavedSamples = decoded.data();
    cmd.bufferView.frameCount = kBufFrames;
    cmd.bufferView.channels = 2u;
    cmd.bufferView.sampleRate = 48000u;
    cmd.bufferView.byteSize = byteLen;
    cmd.bufferView.bytesPerFrame = inBpf;
    cmd.bufferView.valid = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 1u;
    cmd.argU32 = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetParams;
    cmd.voiceId = 1u;
    cmd.voiceParams.gain = 1.0f;
    cmd.voiceParams.pitch = 1.0f;
    cmd.voiceParams.sourceRelative = 1u;
    cmd.voiceParams.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_SOURCE_REL;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    std::vector<float> out(256u * 2u, 0.0f);
    mixer->renderBlock(out.data(), 256u, 48000u, nullptr, 0u);
    return out;
  };

  for (auto [fmt, ch] : {std::pair{DXCA_FMT_51CHN_F32, 6u}, std::pair{DXCA_FMT_71CHN_F32, 8u}}) {
    const auto outCenter = renderSoloChannel(fmt, ch, 2u, false);
    const auto outLfe = renderSoloChannel(fmt, ch, 3u, false);
    const auto outAll = renderSoloChannel(fmt, ch, 0u, true);
    if (!require(!outCenter.empty() && computeRms(outCenter) > 0.05f &&
                     std::fabs(outCenter[200u] - outCenter[201u]) < 1e-5f,
                 "5.1/7.1 Center channel must fold symmetrically into L/R with positive energy")) {
      return false;
    }
    if (!require(!outLfe.empty() && computeRms(outLfe) > 0.02f &&
                     std::fabs(outLfe[200u] - outLfe[201u]) < 1e-5f,
                 "5.1/7.1 LFE channel must fold symmetrically into L/R with positive energy")) {
      return false;
    }
    if (!require(!outAll.empty() && allFiniteAndBounded(outAll, 1.001f),
                 "5.1/7.1 all-channel unity peak must stay <= 1.0")) {
      return false;
    }
  }
  return true;
}

bool testPeripheralSemanticsMidiDmusSapiAsio() {
  namespace ps = dxca::generated::peripheral_sem;

  // 1. WinMM / DLSSynth volume word & dB bounds.
  if (!require(ps::winmmVolWordToMilli(0u) == 0u && ps::winmmVolWordToMilli(0xFFFFFFFFu) == 1000u &&
                   ps::winmmVolWordToMilli(0x80008000u) <= 1000u &&
                   ps::clampDlsSynthGainCenti(-99999) == -4800 &&
                   ps::clampDlsSynthGainCenti(99999) == 1200 &&
                   ps::clampDlsSynthVolumeCenti(-12000, -4800) == -12000 &&
                   ps::clampDlsSynthVolumeCenti(0, 1200) == 1200,
               "WinMM / DLSSynth volume & dB bounds mismatch")) {
    return false;
  }

  // 2. DirectMusic tempo, attenuation -> WinMM volume word, and MUSIC_TIME -> microseconds.
  if (!require(ps::clampDmusTempoMilli(10) == 250u && ps::clampDmusTempoMilli(99999) == 4000u &&
                   dxca::dmusic::dmusAttenuationMbToWinmmVol(-10000) == 0u &&
                   dxca::dmusic::dmusAttenuationMbToWinmmVol(0) == 0xFFFFFFFFu &&
                   dxca::dmusic::musicTimeToMicros(768, 120.0) == 500000ull &&
                   dxca::dmusic::musicTimeToMicros(0, 120.0) == 0ull,
               "DirectMusic tempo / volume / musicTime lowering mismatch")) {
    return false;
  }

  // 3. SAPI 5 rate/pitch/volume sanitization & monotonic say WPM.
  uint32_t prevWpm = 0u;
  for (int32_t r = -15; r <= 15; ++r) {
    const uint32_t wpm = ps::sapiRateToSayWpm(r);
    if (!require(wpm >= 80u && wpm <= 420u && wpm >= prevWpm,
                 "SAPI say WPM must be monotonic and bounded in [80, 420]")) {
      return false;
    }
    prevWpm = wpm;
  }
  const auto sp = ps::sanitizeSapiVoiceParams(-50, 50, 250u);
  if (!require(sp.rate == -10 && sp.pitch == 10 && sp.volume == 100u &&
                   ps::sapiVolumeToGainMilli(0u) == 0u && ps::sapiVolumeToGainMilli(100u) == 1000u,
               "SAPI voice parameter sanitization bounds mismatch")) {
    return false;
  }

  // 4. ASIO latencies & Int32LSB sample scaling bounds.
  long inLat = 0, outLat = 0;
  dxca::asio::computeLatencies(100, &inLat, &outLat);
  if (!require(inLat >= 64 && inLat <= 2048 && (inLat % 64) == 0 && outLat == inLat * 2,
               "ASIO latencies must be 64-aligned with output == 2 * input")) {
    return false;
  }
  const float testFloats[6] = {-2.0f, -1.0f, 0.0f,
                               1.0f,  2.0f,  std::numeric_limits<float>::quiet_NaN()};
  int32_t ch0[3]{}, ch1[3]{};
  dxca::asio::deinterleaveFloat32ToPlanarInt32(testFloats, ch0, ch1, 3u);
  return require(ch0[0] == -2147483647 && ch1[0] == -2147483647 && ch0[1] == 0 &&
                     ch1[1] == 2147483647 && ch0[2] == 2147483647 && ch1[2] == 0,
                 "ASIO planar float32 -> Int32LSB clamping/NaN bounds mismatch");
}

bool testCompleteEax10To50AndI3dl2Suite() {
  namespace efx = dxca::efx_ir;

  // 1. All 30 canonical EAX 1/2/3/4/5 + I3DL2 acoustic environment presets produce valid FDN reverb tails
  //    and distinct acoustic rooms (PaddedCell vs Hangar tail energy!).
  constexpr size_t kFrames = 24000u;
  const auto burst = makeImpulseBurst(kFrames, 128u);
  auto tailRmsForPreset = [&](uint32_t env) -> float {
    const auto p = efx::lookupEaxEnvPreset(env);
    const auto ir = efx::lowerEaxReverbIr(
        static_cast<int32_t>(p.roomMb), static_cast<int32_t>(p.roomHfMb), 0,
        static_cast<int32_t>(p.reflMb), static_cast<int32_t>(p.reverbMb),
        static_cast<int32_t>(p.airAbsMb), static_cast<int64_t>(p.envSizeMilli),
        static_cast<int64_t>(p.diffusionMilli), static_cast<int64_t>(p.decayTimeMs),
        static_cast<int64_t>(p.decayHfRatioMilli), static_cast<int64_t>(p.reflDelayUs),
        static_cast<int64_t>(p.reverbDelayUs), 0, 0x20u, true,
        static_cast<int64_t>(p.densityMilli));
    const auto payload = efx::packReverbPayload(1u, DXCA_EFX_EFFECT_EAXREVERB, ir);
    dxca::dsp::FdnReverbState fdn{};
    std::vector<float> out(kFrames * 2u, 0.0f);
    fdn.processBlock(burst.data(), out.data(), kFrames, 48000u, payload, 1.0f);
    if (!allFiniteAndBounded(out, 16.0f)) {
      return -1.0f;
    }
    // Measure late tail RMS in second half [12000..24000) frames
    double sumSq = 0.0;
    for (size_t i = 24000u; i < out.size(); ++i) {
      sumSq += static_cast<double>(out[i]) * static_cast<double>(out[i]);
    }
    return static_cast<float>(std::sqrt(sumSq / static_cast<double>(out.size() - 24000u)));
  };
  for (uint32_t env = 0u; env < 30u; ++env) {
    const float tail = tailRmsForPreset(env);
    if (!require(tail >= 0.0f && std::isfinite(tail),
                 "EAX/I3DL2 preset must render finite bounded reverb")) {
      return false;
    }
  }
  const float paddedTail = tailRmsForPreset(1u);   // PaddedCell (decay 0.17s)
  const float hangarTail = tailRmsForPreset(10u);  // Hangar (decay 10.05s)
  if (!require(hangarTail > paddedTail * 5.0f && hangarTail > 1e-4f,
               "EAX Hangar preset must have substantially longer late tail than PaddedCell")) {
    return false;
  }

  // 2. EAX 1.0 buffer mix semantics (< 0 auto -> 1000, 0 -> dry, 500 -> half).
  if (!require(efx::lowerEax10BufferMixMilli(-1000) == 1000u &&
                   efx::lowerEax10BufferMixMilli(0) == 0u &&
                   efx::lowerEax10BufferMixMilli(500) == 500u &&
                   efx::lowerEax10BufferMixMilli(5000) == 1000u,
               "EAX 1.0 buffer mix lowering mismatch")) {
    return false;
  }

  // 3. Unified EAX 2.0/3.0/4.0/5.0 source lowering (occlusion direct/room ratio, exclusion, outsideVolHF).
  const auto unitySrc = efx::lowerEaxSourceParams(0, 0, 0, 0, 0, 0, 0, 1000, 1500, 0, 1000, 0);
  const auto exclSrc =
      efx::lowerEaxSourceParams(0, 0, 0, 0, 0, 0, -10000, 1000, 1500, -1200, 2500, 3000);
  const auto occDirZero = efx::lowerEaxSourceParams(0, 0, 0, 0, 0, -4000, 0, 0, 1500, 0, 1000, 0);
  const auto occDirFull =
      efx::lowerEaxSourceParams(0, 0, 0, 0, 0, -4000, 0, 1000, 1500, 0, 1000, 0);
  if (!require(unitySrc.directGainMicro == 1000000u && unitySrc.roomSendGainMilli == 1000u &&
                   unitySrc.coneOuterGainHfMilli == 1000u && exclSrc.directGainMicro == 1000000u &&
                   exclSrc.roomSendGainMilli == 0u && exclSrc.coneOuterGainHfMilli < 300u &&
                   exclSrc.airAbsMilli == 2500u && exclSrc.roomRolloffMilli == 3000u &&
                   occDirZero.directGainMicro == 1000000u && occDirFull.directGainMicro < 20000u,
               "EAX 2-5 source occlusion/exclusion/coneHF/airAbs lowering mismatch")) {
    return false;
  }

  // 4. EAX 4.0 vs EAX 5.0 session, slot gain, and per-slot send gain contracts.
  const auto s4 = efx::sanitizeEax45Session(4, 4, 1500);
  const auto s5 = efx::sanitizeEax45Session(5, 4, 750);
  const auto sBad = efx::sanitizeEax45Session(3, 2, 0);
  if (!require(s4.valid && s4.version == 4u && s4.maxActiveSends == 2u &&
                   s4.macroFxMilli == 1000u && s5.valid && s5.version == 5u &&
                   s5.maxActiveSends == 4u && s5.macroFxMilli == 750u && !sBad.valid &&
                   efx::computeEax45SlotGainMilli(0, 0) == 1000u &&
                   efx::computeEax45SlotGainMilli(-10000, 0) == 0u &&
                   efx::computeEax45SlotGainMilli(0, -10000) == 0u &&
                   efx::computeEax45SendGainMilli(0, 0, 0) == 1000u &&
                   efx::computeEax45SendGainMilli(-10000, 0, 0) == 0u &&
                   efx::computeEax45SendGainMilli(0, -10000, 0) == 0u &&
                   efx::computeEax45SendGainMilli(0, 0, -10000) == 0u,
               "EAX 4.0/5.0 session, slot gain, or per-slot send gain invariant failed")) {
    return false;
  }

  // 5. EAX 4.0/5.0 Equalizer, AutoWah, RingMod, FreqShifter lowering + AuxEffectState PCM oracle.
  uint64_t prevRes = 0u;
  for (int32_t resMb = 200; resMb <= 6000; resMb += 400) {
    const auto w = efx::lowerEaxAutoWahIr(60000, 60000, resMb, 2000);
    if (!require(
            w.resonanceCenti >= prevRes && w.resonanceCenti >= 200u && w.resonanceCenti <= 100000u,
            "EAX AutoWah resonance must be monotonic and bounded in [200, 100000] centi-Q")) {
      return false;
    }
    prevRes = w.resonanceCenti;
  }
  const auto eqFlat = efx::packEqualizerPayload(
      1u, efx::lowerEaxEqualizerIr(0, 200, 0, 500, 1000, 0, 3000, 1000, 0, 6000));
  const auto eqBoost = efx::packEqualizerPayload(
      2u, efx::lowerEaxEqualizerIr(1200, 400, 1200, 1000, 1000, 1200, 3000, 1000, 1200, 4000));
  const auto wahEff = efx::packAutoWahPayload(3u, efx::lowerEaxAutoWahIr(20000, 50000, 4000, 1200));
  const auto rmEff = efx::packRingModPayload(4u, efx::lowerEaxRingModIr(220000, 100, 0u));
  const auto fsEff = efx::packFreqShifterPayload(5u, efx::lowerEaxFreqShifterIr(150000, 1u, 0u));
  constexpr size_t kEffF = 2048u;
  std::vector<float> sine(kEffF * 2u, 0.0f);
  for (size_t i = 0u; i < kEffF; ++i) {
    const float s = 0.2f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
    sine[i * 2u] = s;
    sine[i * 2u + 1u] = s;
  }
  auto runEff = [&](const DxcaCmdEfxEffectPayload& eff) -> float {
    dxca::dsp::AuxEffectState st{};
    std::vector<float> out(kEffF * 2u, 0.0f);
    st.processBlock(sine.data(), out.data(), kEffF, 48000u, eff, 1.0f);
    return allFiniteAndBounded(out, 16.0f) ? computeRms(out) : -1.0f;
  };
  const float rmsFlat = runEff(eqFlat);
  const float rmsBoost = runEff(eqBoost);
  const float rmsWah = runEff(wahEff);
  const float rmsRm = runEff(rmEff);
  const float rmsFs = runEff(fsEff);
  if (!require(rmsFlat > 0.05f && rmsBoost > rmsFlat * 1.5f && rmsWah > 0.001f && rmsRm > 0.05f &&
                   rmsFs > 0.05f,
               "EAX 4/5 Equalizer/AutoWah/RingMod/FreqShifter PCM oracle failed")) {
    return false;
  }

  // 6. EAX Deferred Commit FSM (bidirectional TLA+<->C++ table) never leaks uncommitted writes.
  {
    const auto tDef = efx::stepEaxDeferred(false, "SetDeferred");
    const auto tDef2 = efx::stepEaxDeferred(true, "SetDeferred");
    const auto tCom = efx::stepEaxDeferred(true, "Commit");
    const auto tComClean = efx::stepEaxDeferred(false, "Commit");
    const auto tImm = efx::stepEaxDeferred(true, "SetImmediate");
    if (!require(tDef.nextDirty && !tDef.publishesLive && tDef.updatesStaged && tDef2.nextDirty &&
                     !tDef2.publishesLive && !tCom.nextDirty && tCom.publishesLive &&
                     !tComClean.nextDirty && !tComClean.publishesLive && !tImm.nextDirty &&
                     tImm.publishesLive,
                 "EAX deferred commit transition table violated NoUncommittedLiveLeak")) {
      return false;
    }
  }

  // 7. EAX Environment-Size Scaling (ulFlags bits 0..4) & EAX 3.0 Extended Reverb (LF decay + echo/mod).
  {
    const auto same =
        efx::scaleEaxReverbByEnvSize(7500, 7500, 1490, 7000, 11000, -2602, 200, 0x3Fu);
    const auto doubled =
        efx::scaleEaxReverbByEnvSize(7500, 15000, 1490, 7000, 11000, -2602, 200, 0x1Fu);
    const auto noFlags =
        efx::scaleEaxReverbByEnvSize(7500, 15000, 1490, 7000, 11000, -2602, 200, 0u);
    if (!require(same.decayTimeMs == 1490u && same.reflDelayUs == 7000u &&
                     same.reverbDelayUs == 11000u && doubled.decayTimeMs > same.decayTimeMs &&
                     doubled.reflDelayUs > same.reflDelayUs &&
                     doubled.reverbDelayUs > same.reverbDelayUs && doubled.reflMb < same.reflMb &&
                     doubled.reverbMb < same.reverbMb && noFlags.decayTimeMs == 1490u &&
                     noFlags.reflMb == -2602,
                 "EAX environment size scaling flag semantics mismatch")) {
      return false;
    }
    const auto r30Base = efx::lowerEax30ReverbIr(-1000, -100, 0, -2602, 200, -5, 7500, 500, 1490,
                                                 830, 200, 7000, 11000, 0, 0, 0, 0x3Fu);
    const auto r30Ext = efx::lowerEax30ReverbIr(-1000, -100, 0, -2602, 200, -5, 7500, 500, 1490,
                                                830, 1800, 7000, 11000, 1000, 1000, 0, 0x3Fu);
    const auto r30Muted = efx::lowerEax30ReverbIr(-10000, 0, 0, 0, 0, -5, 7500, 1000, 1490, 830,
                                                  1000, 7000, 11000, 500, 500, 0, 0x3Fu);
    if (!require(r30Ext.gainLfMilli > r30Base.gainLfMilli &&
                     r30Ext.diffusionMilli > r30Base.diffusionMilli && r30Muted.gainMilli == 0u,
                 "EAX 3.0 extended reverb LF decay / echo+mod diffusion lowering mismatch")) {
      return false;
    }
  }

  // 8. EAX Source HF LPF Filters (Obstruction/Occlusion/Exclusion LF Ratio) + Real MixerRt PCM Oracle.
  {
    const auto fUnity = efx::computeEaxSourceFilterParams(0, 0, 0, 0, 0, 250, 0, 1000);
    const auto fMuffled =
        efx::computeEaxSourceFilterParams(-1000, -500, -2000, 0, -2000, 0, -2000, 0);
    const auto fFlatAtten =
        efx::computeEaxSourceFilterParams(0, 0, -2000, 1000, -2000, 1000, -2000, 1000);
    if (!require(fUnity.directLpGainHfMilli == 1000u && fUnity.roomLpGainHfMilli == 1000u &&
                     fFlatAtten.directLpGainHfMilli == 1000u &&
                     fFlatAtten.roomLpGainHfMilli == 1000u && fMuffled.directLpGainHfMilli < 100u &&
                     fMuffled.roomLpGainHfMilli < 100u,
                 "EAX source HF LPF filter parameter calculation mismatch")) {
      return false;
    }
    // Verify MixerRt actually attenuates a 10 kHz sine through the EAX Direct LPF filter.
    auto renderHfTone = [](float gainHf) -> float {
      auto mixer = std::make_unique<dxca::dsp::MixerRt>();
      mixer->reset();
      constexpr uint32_t kN = 1024u;
      std::vector<float> pcm(kN);
      for (uint32_t i = 0u; i < kN; ++i) {
        pcm[i] = 0.5f * std::sin(2.0f * 3.14159265f * 10000.0f * static_cast<float>(i) / 48000.0f);
      }
      dxca::dsp::RtCommand cmd{};
      cmd.op = dxca::dsp::RtOp::BindBuffer;
      cmd.argU32 = 1u;
      cmd.bufferView.interleavedSamples = pcm.data();
      cmd.bufferView.frameCount = kN;
      cmd.bufferView.channels = 1u;
      cmd.bufferView.sampleRate = 48000u;
      cmd.bufferView.byteSize = kN * sizeof(float);
      cmd.bufferView.bytesPerFrame = sizeof(float);
      cmd.bufferView.valid = 1u;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::SetEfxFilter;
      cmd.efxFilter.filterId = DXCA_DSOUND_EAX_FILTER_BASE;
      cmd.efxFilter.filterType = DXCA_EFX_FILTER_LOWPASS;
      cmd.efxFilter.gain = 1.0f;
      cmd.efxFilter.gainHf = gainHf;
      cmd.efxFilter.gainLf = 1.0f;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceCreate;
      cmd.voiceId = 1u;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
      cmd.voiceId = 1u;
      cmd.argU32 = 1u;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetParams;
      cmd.voiceId = 1u;
      cmd.voiceParams.gain = 1.0f;
      cmd.voiceParams.pitch = 1.0f;
      cmd.voiceParams.looping = 1u;
      cmd.voiceParams.sourceRelative = 1u;
      cmd.voiceParams.paramMask =
          DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
      cmd.voiceId = 1u;
      cmd.voiceEfx.directFilterId = DXCA_DSOUND_EAX_FILTER_BASE;
      cmd.voiceEfx.updateMask = DXCA_VEFX_DIRECT_FILTER;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoicePlay;
      cmd.voiceId = 1u;
      mixer->tryPushCommand(cmd);

      std::vector<float> out(kN * 2u, 0.0f);
      mixer->renderBlock(out.data(), kN, 48000u, nullptr, 0u);
      return allFiniteAndBounded(out, 2.0f) ? computeRms(out) : -1.0f;
    };
    const float rmsBright = renderHfTone(1.0f);
    const float rmsMuffled =
        renderHfTone(static_cast<float>(fMuffled.directLpGainHfMilli) * 0.001f);
    if (!require(rmsBright > 0.1f && rmsMuffled > 0.0f && rmsMuffled < rmsBright * 0.2f,
                 "EAX Direct LPF filter must strongly attenuate 10 kHz tone in MixerRt")) {
      return false;
    }
  }

  // 9. EAX 4/5 Slot Lock, EAX 3-5 Per-Source 3D Rolloff/Doppler, and EAX 5.0 8-Speaker 2D Mix.
  {
    const auto f2 = efx::computeEaxSource3dFactors(2000, 3000, 1500, 2000, 2u);
    const auto f3 = efx::computeEaxSource3dFactors(2000, 3000, 1500, 2000, 3u);
    const auto f3Zero = efx::computeEaxSource3dFactors(2000, 0, 1500, 0, 3u);
    const auto spLeft = efx::computeEax50SpeakerGainPanMilli(0, -10000, -10000, -10000, -10000,
                                                             -10000, -10000, -10000);
    const auto spRight = efx::computeEax50SpeakerGainPanMilli(-10000, 0, -10000, -10000, -10000,
                                                              -10000, -10000, -10000);
    const auto spMute = efx::computeEax50SpeakerGainPanMilli(-10000, -10000, -10000, -10000, -10000,
                                                             -10000, -10000, -10000);
    if (!require(efx::eax45SlotWriteAllowed(false, false) &&
                     !efx::eax45SlotWriteAllowed(true, false) &&
                     efx::eax45SlotWriteAllowed(true, true) && f2.effectiveRolloffMilli == 2000u &&
                     f2.effectiveDopplerMilli == 1500u && f3.effectiveRolloffMilli == 6000u &&
                     f3.effectiveDopplerMilli == 3000u && f3Zero.effectiveRolloffMilli == 2000u &&
                     f3Zero.effectiveDopplerMilli == 1500u && spLeft.gainMilli == 1000u &&
                     spLeft.panMilli == -1000 && spRight.gainMilli == 1000u &&
                     spRight.panMilli == 1000 && spMute.gainMilli == 0u && spMute.panMilli == 0,
                 "EAX 4/5 slot lock, 3D rolloff/doppler, or 5.0 8-speaker mix invariant failed")) {
      return false;
    }
  }

  // 10. Per-Voice Inline LPF Non-Aliasing & Atomic Batch Commit Drain in MixerRt.
  {
    auto mixer = std::make_unique<dxca::dsp::MixerRt>();
    mixer->reset();
    constexpr uint32_t kN = 1024u;
    std::vector<float> pcm(kN);
    for (uint32_t i = 0u; i < kN; ++i) {
      pcm[i] = 0.5f * std::sin(2.0f * 3.14159265f * 10000.0f * static_cast<float>(i) / 48000.0f);
    }
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {pcm.data(), kN, 1u, 48000u, kN * sizeof(float), sizeof(float), 1u};
    mixer->tryPushCommand(cmd);

    // Voice 1 = muffled (inline gainHf = 0.05), Voice 2 = bright (inline gainHf = 1.0).
    for (uint32_t vid : {1u, 2u}) {
      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceCreate;
      cmd.voiceId = vid;
      mixer->tryPushCommand(cmd);
      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
      cmd.voiceId = vid;
      cmd.argU32 = 1u;
      mixer->tryPushCommand(cmd);
      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetParams;
      cmd.voiceId = vid;
      cmd.voiceParams.gain = 1.0f;
      cmd.voiceParams.pitch = 1.0f;
      cmd.voiceParams.looping = 1u;
      cmd.voiceParams.sourceRelative = 1u;
      cmd.voiceParams.paramMask =
          DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
      mixer->tryPushCommand(cmd);
      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
      cmd.voiceId = vid;
      cmd.voiceEfx.inlineFilterFlags = 1u;
      cmd.voiceEfx.directInlineGain = 1.0f;
      cmd.voiceEfx.directInlineGainHf = (vid == 1u) ? 0.05f : 1.0f;
      cmd.voiceEfx.updateMask = DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_INLINE_FILTERS;
      mixer->tryPushCommand(cmd);
    }
    // Play only Voice 1 AFTER Voice 2 configured its bright inline filter -> Voice 1 MUST stay muffled!
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);
    std::vector<float> outMuffled(kN * 2u, 0.0f);
    mixer->renderBlock(outMuffled.data(), kN, 48000u, nullptr, 0u);
    const float rmsV1 = computeRms(outMuffled);

    // Now stop Voice 1 and play Voice 2 -> Voice 2 MUST remain bright!
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceStop;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 2u;
    mixer->tryPushCommand(cmd);
    std::vector<float> outBright(kN * 2u, 0.0f);
    mixer->renderBlock(outBright.data(), kN, 48000u, nullptr, 0u);
    const float rmsV2 = computeRms(outBright);
    if (!require(rmsV2 > 0.1f && rmsV1 > 0.0f && rmsV1 < rmsV2 * 0.2f,
                 "Per-voice inline LPF filters must never alias across concurrent voices")) {
      return false;
    }

    // Atomic batch commit: open batch with Voice 2 gain=0.05 without BatchEnd -> render must NOT tear!
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 2u;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::BatchBegin;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetParams;
    cmd.voiceId = 2u;
    cmd.voiceParams.gain = 0.05f;
    cmd.voiceParams.paramMask = DXCA_VPARAM_GAIN;
    mixer->tryPushCommand(cmd);

    std::vector<float> outMidBatch(256u * 2u, 0.0f);
    mixer->renderBlock(outMidBatch.data(), 256u, 48000u, nullptr, 0u);
    const float rmsMid = computeRms(outMidBatch);

    // Now close the batch with BatchEnd -> next block must atomically observe gain=0.05!
    cmd = {};
    cmd.op = dxca::dsp::RtOp::BatchEnd;
    mixer->tryPushCommand(cmd);
    std::vector<float> outPostBatch(256u * 2u, 0.0f);
    mixer->renderBlock(outPostBatch.data(), 256u, 48000u, nullptr, 0u);
    const float rmsPost = computeRms(outPostBatch);
    return require(rmsMid > 0.15f && rmsPost > 0.0f && rmsPost < rmsMid * 0.15f,
                   "MixerRt must hold off open BatchBegin until BatchEnd to prevent torn commits");
  }
}

bool testXAudio2PhaseX1QueueInfiniteLoopAndExitLoop() {
  auto mixer = std::make_unique<dxca::dsp::MixerRt>();
  mixer->reset();
  constexpr uint32_t kBufFrames = 256u;
  std::vector<float> pcm(kBufFrames);
  for (uint32_t i = 0u; i < kBufFrames; ++i) {
    pcm[i] = 0.5f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
  }
  dxca::dsp::RtCommand cmd{};
  cmd.op = dxca::dsp::RtOp::BindBuffer;
  cmd.argU32 = 1u;
  cmd.bufferView = {pcm.data(),    kBufFrames, 1u, 48000u, kBufFrames * sizeof(float),
                    sizeof(float), 1u};
  mixer->tryPushCommand(cmd);

  cmd = {};
  cmd.op = dxca::dsp::RtOp::VoiceCreate;
  cmd.voiceId = 1u;
  mixer->tryPushCommand(cmd);

  cmd = {};
  cmd.op = dxca::dsp::RtOp::VoiceQueueBuffer;
  cmd.voiceId = 1u;
  cmd.argU32 = 1u;
  cmd.argSeq = 1u;
  mixer->tryPushCommand(cmd);

  cmd = {};
  cmd.op = dxca::dsp::RtOp::VoiceSetParams;
  cmd.voiceId = 1u;
  cmd.voiceParams.gain = 1.0f;
  cmd.voiceParams.pitch = 1.0f;
  cmd.voiceParams.looping = 1u;
  cmd.voiceParams.sourceRelative = 1u;
  cmd.voiceParams.paramMask =
      DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
  mixer->tryPushCommand(cmd);

  cmd = {};
  cmd.op = dxca::dsp::RtOp::VoicePlay;
  cmd.voiceId = 1u;
  mixer->tryPushCommand(cmd);

  std::array<DxcaSharedCursorSlot, 4u> cursors{};
  std::vector<float> out(kBufFrames * 2u, 0.0f);
  // Render 4 consecutive blocks (4x buffer length): queueMode + looping must wrap continuously!
  for (uint32_t block = 0u; block < 4u; ++block) {
    mixer->renderBlock(out.data(), kBufFrames, 48000u, cursors.data(),
                       static_cast<uint32_t>(cursors.size()));
    const float rms = computeRms(out);
    if (!require(rms > 0.2f && cursors[1].voiceState == DXCA_VOICE_PLAYING &&
                     cursors[1].buffersProcessed == 0u,
                 "XAudio2 queued infinite loop must keep playing across buffer wrap boundaries")) {
      return false;
    }
  }

  // ExitLoop: clear looping -> voice must finish cleanly and retire buffer 1.
  cmd = {};
  cmd.op = dxca::dsp::RtOp::VoiceSetParams;
  cmd.voiceId = 1u;
  cmd.voiceParams.looping = 0u;
  cmd.voiceParams.paramMask = DXCA_VPARAM_LOOPING;
  mixer->tryPushCommand(cmd);
  for (uint32_t block = 0u; block < 2u; ++block) {
    mixer->renderBlock(out.data(), kBufFrames, 48000u, cursors.data(),
                       static_cast<uint32_t>(cursors.size()));
  }
  return require(
      cursors[1].voiceState == DXCA_VOICE_STOPPED && cursors[1].buffersProcessed == 1u,
      "XAudio2 ExitLoop must terminate queued infinite loop and increment buffersProcessed");
}

bool testXAudio2PhaseX3FiltersPcmOracle() {
  // Verify MixerRt Notch, 1-pole LP, and 1-pole HP biquad filters actively shape audio.
  auto renderFiltered = [](uint32_t filterType, float gainHf, float gainLf, float toneHz) -> float {
    auto mixer = std::make_unique<dxca::dsp::MixerRt>();
    mixer->reset();
    constexpr uint32_t kN = 1024u;
    std::vector<float> pcm(kN);
    for (uint32_t i = 0u; i < kN; ++i) {
      pcm[i] = 0.5f * std::sin(2.0f * 3.14159265f * toneHz * static_cast<float>(i) / 48000.0f);
    }
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {pcm.data(), kN, 1u, 48000u, kN * sizeof(float), sizeof(float), 1u};
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::SetEfxFilter;
    cmd.efxFilter.filterId = DXCA_XAUDIO2_FILTER_BASE;
    cmd.efxFilter.filterType = filterType;
    cmd.efxFilter.gain = 1.0f;
    cmd.efxFilter.gainHf = gainHf;
    cmd.efxFilter.gainLf = gainLf;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 1u;
    cmd.argU32 = 1u;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetParams;
    cmd.voiceId = 1u;
    cmd.voiceParams.gain = 1.0f;
    cmd.voiceParams.pitch = 1.0f;
    cmd.voiceParams.looping = 1u;
    cmd.voiceParams.sourceRelative = 1u;
    cmd.voiceParams.paramMask =
        DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
    cmd.voiceId = 1u;
    cmd.voiceEfx.directFilterId = DXCA_XAUDIO2_FILTER_BASE;
    cmd.voiceEfx.updateMask = DXCA_VEFX_DIRECT_FILTER;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    std::vector<float> out(kN * 2u, 0.0f);
    mixer->renderBlock(out.data(), kN, 48000u, nullptr, 0u);
    return allFiniteAndBounded(out, 4.0f) ? computeRms(out) : -1.0f;
  };

  // Notch at fc = 250 + 14000 * 0.5^2 = 3750 Hz: attenuates 3750 Hz strongly while passing 250 Hz!
  const float notchAtCenter = renderFiltered(DXCA_EFX_FILTER_NOTCH, 0.5f, 0.25f, 3750.0f);
  const float notchOffCenter = renderFiltered(DXCA_EFX_FILTER_NOTCH, 0.5f, 0.25f, 250.0f);
  // 1-pole LP attenuates 10 kHz relative to 200 Hz; 1-pole HP attenuates 150 Hz relative to 10 kHz.
  const float lp1Hi = renderFiltered(DXCA_EFX_FILTER_LOWPASS_1P, 0.1f, 1.0f, 10000.0f);
  const float lp1Lo = renderFiltered(DXCA_EFX_FILTER_LOWPASS_1P, 0.1f, 1.0f, 200.0f);
  const float hp1Lo = renderFiltered(DXCA_EFX_FILTER_HIGHPASS_1P, 1.0f, 0.2f, 150.0f);
  const float hp1Hi = renderFiltered(DXCA_EFX_FILTER_HIGHPASS_1P, 1.0f, 0.2f, 10000.0f);
  return require(notchOffCenter > 0.2f && notchAtCenter >= 0.0f &&
                     notchAtCenter < notchOffCenter * 0.25f && lp1Lo > 0.2f &&
                     lp1Hi < lp1Lo * 0.25f && hp1Hi > 0.2f && hp1Lo < hp1Hi * 0.25f,
                 "MixerRt Notch / LowPassOnePole / HighPassOnePole PCM oracle failed");
}

}  // namespace

int main() {
  if (!testMbMonotonicityAndBounds()) {
    return 1;
  }
  if (!testEax20ParityAndRmsMonotonicity()) {
    return 1;
  }
  if (!testXAudio2ReverbDisableLateFieldAndFx()) {
    return 1;
  }
  if (!testAllAuxEffectsStabilityAndSilence()) {
    return 1;
  }
  if (!testSpatialDistanceDopplerAndAuhal()) {
    return 1;
  }
  if (!testMultichannelDownmixPcmOracle()) {
    return 1;
  }
  if (!testPeripheralSemanticsMidiDmusSapiAsio()) {
    return 1;
  }
  if (!testCompleteEax10To50AndI3dl2Suite()) {
    return 1;
  }
  if (!testXAudio2PhaseX1QueueInfiniteLoopAndExitLoop()) {
    return 1;
  }
  if (!testXAudio2PhaseX3FiltersPcmOracle()) {
    return 1;
  }
  std::printf(
      "dxca-semantic-lowering-spec: PASS (Phases S1+S2+S3 + Complete EAX 1.0-5.0 & I3DL2 + XA2 "
      "X1-X3)\n");
  return 0;
}
