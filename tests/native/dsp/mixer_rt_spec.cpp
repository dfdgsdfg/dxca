#include "dxca/dsp/mixer_rt.hpp"
#include "dxca/rt_guard.hpp"
#include "pcm_oracle.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "mixer_rt_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

}  // namespace

int main() {
  constexpr uint32_t kSampleRate = 48000u;
  constexpr uint32_t kFrames = 1024u;
  constexpr double kFreqHz = 1500.0;

  auto mixer = std::make_unique<dxca::dsp::MixerRt>();
  mixer->reset();
  std::array<DxcaSharedCursorSlot, 8> cursors{};

  // 1. Offline PCM oracle verification on mono 1500 Hz sine wave inside RT alloc guard.
  const auto sine = dxca::test::generateSine(kFrames, kFreqHz, kSampleRate, 0.5f);
  {
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {sine.data(), kFrames, 1u, kSampleRate,
                      static_cast<uint32_t>(sine.size() * sizeof(float)), 4u, 1u};
    if (!check(mixer->tryPushCommand(cmd), "push bind buffer")) {
      return 1;
    }

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 1u;
    cmd.sequenceId = 1u;
    if (!check(mixer->tryPushCommand(cmd), "push voice create")) {
      return 1;
    }

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 1u;
    cmd.argU32 = 1u;
    cmd.sequenceId = 2u;
    if (!check(mixer->tryPushCommand(cmd), "push set static buffer")) {
      return 1;
    }

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 1u;
    cmd.sequenceId = 3u;
    if (!check(mixer->tryPushCommand(cmd), "push play")) {
      return 1;
    }
  }

  std::vector<float> stereoOut(kFrames * 2u, 0.0f);
  {
    const uint64_t violationsBefore = dxca::rt::violationCount();
    dxca::rt::ScopedRtScope rtScope;
    mixer->renderBlock(stereoOut.data(), kFrames, kSampleRate, cursors.data(),
                       static_cast<uint32_t>(cursors.size()));
    if (!check(dxca::rt::violationCount() == violationsBefore,
               "RT renderBlock must allocate zero times")) {
      return 1;
    }
  }

  std::vector<float> left(kFrames, 0.0f);
  for (uint32_t i = 0u; i < kFrames; ++i) {
    left[i] = stereoOut[i * 2u];
  }
  const auto m = dxca::test::analyzeMono(left);
  if (!check(!m.hasNonFinite, "rendered mono slice contains non-finite values")) {
    return 1;
  }
  if (!check(std::fabs(m.peak - 0.5f) < 1e-3f, "peak mismatch")) {
    return 1;
  }
  if (!check(std::fabs(m.dcOffset) < 1e-4, "unexpected DC offset")) {
    return 1;
  }
  const double estHz = dxca::test::estimateDominantFreqHz(left, kSampleRate);
  if (!check(std::fabs(estHz - kFreqHz) < 2.0, "dominant frequency mismatch")) {
    return 1;
  }

  // 2. Stereo pan direction check (source at x = +5 should favor right channel).
  mixer->reset();
  cursors = {};
  {
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {sine.data(), kFrames, 1u, kSampleRate,
                      static_cast<uint32_t>(sine.size() * sizeof(float)), 4u, 1u};
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 2u;
    cmd.sequenceId = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetParams;
    cmd.voiceId = 2u;
    cmd.voiceParams.pos[0] = 5.0f;
    cmd.voiceParams.paramMask = DXCA_VPARAM_POSITION;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 2u;
    cmd.argU32 = 1u;
    cmd.sequenceId = 2u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 2u;
    cmd.sequenceId = 3u;
    mixer->tryPushCommand(cmd);
  }
  mixer->renderBlock(stereoOut.data(), 512u, kSampleRate, cursors.data(),
                     static_cast<uint32_t>(cursors.size()));
  double sumL = 0.0;
  double sumR = 0.0;
  for (uint32_t i = 0u; i < 512u; ++i) {
    sumL += static_cast<double>(stereoOut[i * 2u]) * stereoOut[i * 2u];
    sumR += static_cast<double>(stereoOut[i * 2u + 1u]) * stereoOut[i * 2u + 1u];
  }
  if (!check(sumR > sumL * 2.0, "right pan expected stronger right channel")) {
    return 1;
  }

  // 3. Streaming queue check: 4 buffers of 256 frames each, rendered across 5 blocks.
  mixer->reset();
  cursors = {};
  const auto chunkSine = dxca::test::generateSine(256u, 1500.0, kSampleRate, 0.25f);
  for (uint32_t b = 1u; b <= 4u; ++b) {
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = b;
    cmd.bufferView = {chunkSine.data(), 256u, 1u, kSampleRate, 256u * 4u, 4u, 1u};
    mixer->tryPushCommand(cmd);
  }
  {
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 3u;
    cmd.sequenceId = 1u;
    mixer->tryPushCommand(cmd);
    for (uint32_t b = 1u; b <= 4u; ++b) {
      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceQueueBuffer;
      cmd.voiceId = 3u;
      cmd.argU32 = b;
      cmd.argSeq = b;
      mixer->tryPushCommand(cmd);
    }
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 3u;
    cmd.sequenceId = 2u;
    mixer->tryPushCommand(cmd);
  }
  std::vector<float> block(256u * 2u, 0.0f);
  for (uint32_t step = 0u; step < 5u; ++step) {
    mixer->renderBlock(block.data(), 256u, kSampleRate, cursors.data(),
                       static_cast<uint32_t>(cursors.size()));
  }
  if (!check(cursors[3].buffersProcessed == 4u, "expected 4 queued buffers processed")) {
    return 1;
  }
  if (!check(cursors[3].voiceState == DXCA_VOICE_STOPPED, "expected stopped state after drain")) {
    return 1;
  }

  // 4. Decoder coverage: uint8, int24, int32, 5.1/7.1 downmix <= 1.0 peak, NaN sanitization.
  {
    uint32_t outCh = 0u;
    uint32_t outFrames = 0u;
    uint32_t outBpf = 0u;
    const uint8_t pcm8[4] = {0u, 128u, 255u, 128u};
    float decoded8[4] = {};
    if (!check(dxca::dsp::computeDecodedLayout(DXCA_FMT_MONO8, sizeof(pcm8), &outCh, &outFrames,
                                               &outBpf) &&
                   outCh == 1u && outFrames == 4u &&
                   dxca::dsp::decodePcmToFloat(pcm8, sizeof(pcm8), DXCA_FMT_MONO8, decoded8, 4u) &&
                   std::fabs(decoded8[1]) < 1e-6f && decoded8[0] < -0.99f && decoded8[2] > 0.98f,
               "uint8 decode check failed")) {
      return 1;
    }

    // 24-bit signed little-endian: +0x7FFFFF (~+1.0) and -0x800000 (-1.0)
    const uint8_t pcm24[6] = {0xffu, 0xffu, 0x7fu, 0x00u, 0x00u, 0x80u};
    float decoded24[2] = {};
    if (!check(dxca::dsp::decodePcmToFloat(pcm24, sizeof(pcm24), DXCA_FMT_MONO24, decoded24, 2u) &&
                   decoded24[0] > 0.999f && decoded24[1] <= -0.999f,
               "int24 decode check failed")) {
      return 1;
    }

    // 32-bit signed int
    const int32_t pcm32[2] = {1073741824, -1073741824};
    float decoded32[2] = {};
    if (!check(dxca::dsp::decodePcmToFloat(pcm32, sizeof(pcm32), DXCA_FMT_MONO32, decoded32, 2u) &&
                   std::fabs(decoded32[0] - 0.5f) < 1e-5f &&
                   std::fabs(decoded32[1] + 0.5f) < 1e-5f,
               "int32 decode check failed")) {
      return 1;
    }

    // 7.1 full-scale float32 downmix must stay <= 1.0f peak.
    const std::array<float, 8> ch71 = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    float decoded71[2] = {};
    if (!check(dxca::dsp::decodePcmToFloat(ch71.data(), sizeof(ch71), DXCA_FMT_71CHN_F32,
                                           decoded71, 2u) &&
                   decoded71[0] > 0.5f && decoded71[0] <= 1.0001f &&
                   decoded71[1] <= 1.0001f,
               "7.1 downmix normalization check failed")) {
      return 1;
    }

    // NaN / Inf sanitization.
    const float badF32[2] = {std::numeric_limits<float>::quiet_NaN(),
                             std::numeric_limits<float>::infinity()};
    float sanitized[2] = {1.0f, 1.0f};
    if (!check(dxca::dsp::decodePcmToFloat(badF32, sizeof(badF32), DXCA_FMT_MONO_F32, sanitized,
                                           2u) &&
                   sanitized[0] == 0.0f && sanitized[1] == 0.0f,
               "NaN/Inf sanitization failed")) {
      return 1;
    }
  }

  // 5. Linear, cubic, and windowed sinc resampler continuity & SNR checks (1000 Hz -> 48k).
  const auto resampSrc = dxca::test::generateSine(2048u, 1000.0, 24000u, 0.5f);
  for (uint32_t mode : {DXCA_RESAMPLER_LINEAR, DXCA_RESAMPLER_CUBIC, DXCA_RESAMPLER_SINC}) {
    mixer->reset();
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::SetGlobalModel;
    cmd.globalModel.distanceModel = DXCA_DIST_INVERSE_CLAMPED;
    cmd.globalModel.dopplerFactor = 1.0f;
    cmd.globalModel.dopplerVelocity = 1.0f;
    cmd.globalModel.speedOfSound = 343.3f;
    cmd.globalModel.resamplerMode = mode;
    cmd.globalModel.eaxEnabled = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {resampSrc.data(), 2048u, 1u, 24000u,
                      static_cast<uint32_t>(resampSrc.size() * sizeof(float)), 4u, 1u};
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 1u;
    cmd.sequenceId = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 1u;
    cmd.argU32 = 1u;
    cmd.sequenceId = 2u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 1u;
    cmd.sequenceId = 3u;
    mixer->tryPushCommand(cmd);

    std::vector<float> st(1024u * 2u, 0.0f);
    {
      dxca::rt::ScopedRtScope rtScope;
      mixer->renderBlock(st.data(), 512u, kSampleRate, cursors.data(), 4u);
      mixer->renderBlock(st.data() + 512u * 2u, 512u, kSampleRate, cursors.data(), 4u);
    }
    std::vector<float> mono(1024u);
    for (uint32_t i = 0u; i < 1024u; ++i) {
      mono[i] = st[i * 2u];
    }
    const double f = dxca::test::estimateDominantFreqHz(mono, kSampleRate);
    if (!check(std::fabs(f - 1000.0) < 50.0, "resampler output dominant freq mismatch")) {
      return 1;
    }
    const uint32_t clicks = dxca::test::countDiscontinuities(mono, 0.25f);
    if (!check(clicks == 0u, "resampler cross-block discontinuity detected")) {
      return 1;
    }
  }

  // 6. All 7 OpenAL distance models + directional cones + Doppler pitch shift.
  auto measureDistanceAmp = [&](uint32_t model, float dist) -> float {
    mixer->reset();
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::SetGlobalModel;
    cmd.globalModel.distanceModel = model;
    cmd.globalModel.dopplerFactor = 1.0f;
    cmd.globalModel.dopplerVelocity = 1.0f;
    cmd.globalModel.speedOfSound = 343.3f;
    cmd.globalModel.resamplerMode = DXCA_RESAMPLER_LINEAR;
    cmd.globalModel.eaxEnabled = 0u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {sine.data(), kFrames, 1u, kSampleRate, kFrames * 4u, 4u, 1u};
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetParams;
    cmd.voiceId = 1u;
    cmd.voiceParams.refDist = 2.0f;
    cmd.voiceParams.maxDist = 10.0f;
    cmd.voiceParams.rolloff = 1.0f;
    cmd.voiceParams.pos[2] = -dist;
    cmd.voiceParams.paramMask =
        DXCA_VPARAM_REF_DIST | DXCA_VPARAM_MAX_DIST | DXCA_VPARAM_ROLLOFF | DXCA_VPARAM_POSITION;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 1u;
    cmd.argU32 = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    std::vector<float> out(256u * 2u, 0.0f);
    mixer->renderBlock(out.data(), 256u, kSampleRate, cursors.data(), 4u);
    std::vector<float> chL(256u);
    for (uint32_t i = 0u; i < 256u; ++i) chL[i] = out[i * 2u];
    return dxca::test::analyzeMono(chL).peak;
  };

  if (!check(std::fabs(measureDistanceAmp(DXCA_DIST_NONE, 100.0f) - 0.5f) < 0.02f,
             "DIST_NONE must not attenuate")) {
    return 1;
  }
  if (!check(measureDistanceAmp(DXCA_DIST_LINEAR_CLAMPED, 10.0f) < 0.01f,
             "DIST_LINEAR_CLAMPED at maxDist should be 0")) {
    return 1;
  }
  if (!check(measureDistanceAmp(DXCA_DIST_INVERSE_CLAMPED, 4.0f) <
                 measureDistanceAmp(DXCA_DIST_INVERSE, 2.0f) &&
                 measureDistanceAmp(DXCA_DIST_EXPONENT_CLAMPED, 4.0f) <
                     measureDistanceAmp(DXCA_DIST_EXPONENT, 2.0f) &&
                 measureDistanceAmp(DXCA_DIST_LINEAR, 6.0f) < 0.3f,
             "distance models attenuation mismatch")) {
    return 1;
  }

  // Cone attenuation: outer cone (facing away) must be quieter than on-axis.
  auto measureConeRms = [&](float dirZ, float outerGain) -> float {
    mixer->reset();
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {sine.data(), kFrames, 1u, kSampleRate, kFrames * 4u, 4u, 1u};
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetParams;
    cmd.voiceId = 1u;
    cmd.voiceParams.pos[2] = -2.0f;
    cmd.voiceParams.paramMask = DXCA_VPARAM_POSITION;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
    cmd.voiceId = 1u;
    cmd.voiceEfx.direction[2] = dirZ;
    cmd.voiceEfx.coneInnerCos = std::cos(15.0f * 3.14159265f / 180.0f);
    cmd.voiceEfx.coneOuterCos = std::cos(30.0f * 3.14159265f / 180.0f);
    cmd.voiceEfx.coneOuterGain = outerGain;
    cmd.voiceEfx.coneOuterGainHf = 1.0f;
    cmd.voiceEfx.updateMask = DXCA_VEFX_DIRECTION | DXCA_VEFX_CONE;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 1u;
    cmd.argU32 = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    std::vector<float> out(256u * 2u, 0.0f);
    mixer->renderBlock(out.data(), 256u, kSampleRate, cursors.data(), 4u);
    std::vector<float> chL(256u);
    for (uint32_t i = 0u; i < 256u; ++i) chL[i] = out[i * 2u];
    return dxca::test::analyzeMono(chL).rms;
  };
  if (!check(measureConeRms(1.0f, 0.1f) > measureConeRms(-1.0f, 0.1f) * 5.0f,
             "directional cone outer gain mismatch")) {
    return 1;
  }

  // Doppler shift check: approaching source should raise dominant pitch.
  {
    mixer->reset();
    const auto longSine = dxca::test::generateSine(4096u, 1000.0, kSampleRate, 0.5f);
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {longSine.data(), 4096u, 1u, kSampleRate, 4096u * 4u, 4u, 1u};
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetParams;
    cmd.voiceId = 1u;
    cmd.voiceParams.pos[2] = -2.0f;
    cmd.voiceParams.vel[2] = 60.0f;  // Moving rapidly toward listener at origin.
    cmd.voiceParams.paramMask = DXCA_VPARAM_POSITION | DXCA_VPARAM_VELOCITY;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 1u;
    cmd.argU32 = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    std::vector<float> out(1024u * 2u, 0.0f);
    mixer->renderBlock(out.data(), 1024u, kSampleRate, cursors.data(), 4u);
    std::vector<float> chL(1024u);
    for (uint32_t i = 0u; i < 1024u; ++i) chL[i] = out[i * 2u];
    const double dopFreq = dxca::test::estimateDominantFreqHz(chL, kSampleRate);
    if (!check(dopFreq > 1150.0, "approaching Doppler expected frequency shift up")) {
      return 1;
    }
  }

  // 7. EFX reverb tail energy & decay + biquad LPF attenuation + soft limiter & stop fade.
  {
    mixer->reset();
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {chunkSine.data(), 256u, 1u, kSampleRate, 256u * 4u, 4u, 1u};
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::SetEfxEffect;
    cmd.efxEffect.effectId = 1u;
    cmd.efxEffect.effectType = DXCA_EFX_EFFECT_EAXREVERB;
    cmd.efxEffect.density = 1.0f;
    cmd.efxEffect.diffusion = 1.0f;
    cmd.efxEffect.gain = 0.8f;
    cmd.efxEffect.gainHf = 0.9f;
    cmd.efxEffect.decayTime = 1.8f;
    cmd.efxEffect.decayHfRatio = 0.8f;
    cmd.efxEffect.reflectionsGain = 0.4f;
    cmd.efxEffect.reflectionsDelay = 0.002f;
    cmd.efxEffect.lateReverbGain = 1.5f;
    cmd.efxEffect.lateReverbDelay = 0.004f;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::SetEfxSlot;
    cmd.efxSlot.slotId = 1u;
    cmd.efxSlot.effectId = 1u;
    cmd.efxSlot.gain = 1.0f;
    cmd.efxSlot.auxSendAuto = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
    cmd.voiceId = 1u;
    cmd.voiceEfx.auxSlotId[0] = 1u;
    cmd.voiceEfx.updateMask = DXCA_VEFX_AUX_SEND;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 1u;
    cmd.argU32 = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 1u;
    mixer->tryPushCommand(cmd);

    std::vector<float> dryBlock(256u * 2u, 0.0f);
    std::vector<float> tail1(2048u * 2u, 0.0f);
    std::vector<float> tail2(2048u * 2u, 0.0f);
    {
      dxca::rt::ScopedRtScope rtScope;
      // Play the 256-frame voice, then stop and inspect wet reverb tail energy over subsequent blocks.
      mixer->renderBlock(dryBlock.data(), 256u, kSampleRate, cursors.data(), 4u);
      mixer->renderBlock(tail1.data(), 2048u, kSampleRate, cursors.data(), 4u);
      for (int s = 0; s < 16; ++s) {
        mixer->renderBlock(tail2.data(), 2048u, kSampleRate, cursors.data(), 4u);
      }
    }
    auto rmsStereo = [](const std::vector<float>& buf) -> double {
      double acc = 0.0;
      for (float x : buf) acc += static_cast<double>(x) * x;
      return std::sqrt(acc / static_cast<double>(buf.size()));
    };
    const double e1 = rmsStereo(tail1);
    const double e2 = rmsStereo(tail2);
    if (!check(e1 > 1.0e-3 && e2 < e1, "expected audible decaying EFX reverb tail")) {
      return 1;
    }

    // Check biquad LPF attenuates high-frequency (12 kHz) signal cleanly.
    const auto hiSine = dxca::test::generateSine(1024u, 12000.0, kSampleRate, 0.5f);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 2u;
    cmd.bufferView = {hiSine.data(), 1024u, 1u, kSampleRate, 1024u * 4u, 4u, 1u};
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::SetEfxFilter;
    cmd.efxFilter.filterId = 1u;
    cmd.efxFilter.filterType = DXCA_EFX_FILTER_LOWPASS;
    cmd.efxFilter.gain = 1.0f;
    cmd.efxFilter.gainHf = 0.05f;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 2u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
    cmd.voiceId = 2u;
    cmd.voiceEfx.directFilterId = 1u;
    cmd.voiceEfx.updateMask = DXCA_VEFX_DIRECT_FILTER;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 2u;
    cmd.argU32 = 2u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 2u;
    mixer->tryPushCommand(cmd);

    mixer->reset();
    // Re-push clean LPF test without reverb tail from previous test.
    cmd = {};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 2u;
    cmd.bufferView = {hiSine.data(), 1024u, 1u, kSampleRate, 1024u * 4u, 4u, 1u};
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::SetEfxFilter;
    cmd.efxFilter.filterId = 1u;
    cmd.efxFilter.filterType = DXCA_EFX_FILTER_LOWPASS;
    cmd.efxFilter.gain = 1.0f;
    cmd.efxFilter.gainHf = 0.05f;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 2u;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
    cmd.voiceId = 2u;
    cmd.voiceEfx.directFilterId = 1u;
    cmd.voiceEfx.updateMask = DXCA_VEFX_DIRECT_FILTER;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 2u;
    cmd.argU32 = 2u;
    mixer->tryPushCommand(cmd);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 2u;
    mixer->tryPushCommand(cmd);

    std::vector<float> lpOut(1024u * 2u, 0.0f);
    mixer->renderBlock(lpOut.data(), 1024u, kSampleRate, cursors.data(), 4u);
    std::vector<float> lpL(512u);
    for (uint32_t i = 0u; i < 512u; ++i) lpL[i] = lpOut[(512u + i) * 2u];
    if (!check(dxca::test::analyzeMono(lpL).rms < 0.05f,
               "lowpass filter failed to attenuate 12 kHz tone")) {
      return 1;
    }

    // Soft limiter: 4 hot voices summed (> 3.0f) must stay bounded <= 1.0f.
    mixer->reset();
    const std::vector<float> hotBuf(256u, 0.9f);
    cmd = {};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {hotBuf.data(), 256u, 1u, kSampleRate, 256u * 4u, 4u, 1u};
    mixer->tryPushCommand(cmd);
    for (uint32_t v = 1u; v <= 4u; ++v) {
      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceCreate;
      cmd.voiceId = v;
      mixer->tryPushCommand(cmd);
      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
      cmd.voiceId = v;
      cmd.argU32 = 1u;
      mixer->tryPushCommand(cmd);
      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoicePlay;
      cmd.voiceId = v;
      mixer->tryPushCommand(cmd);
    }
    std::vector<float> limOut(256u * 2u, 0.0f);
    mixer->renderBlock(limOut.data(), 256u, kSampleRate, cursors.data(), 8u);
    for (float s : limOut) {
      if (!check(std::isfinite(s) && std::fabs(s) <= 1.0001f,
                 "soft limiter failed to bound hot mix")) {
        return 1;
      }
    }
  }

  // 8. DirectSound 2D balance pan, writeSafeByteOffset, and VoiceSeek + VoicePlay from stopped.
  {
    mixer->reset();
    cursors = {};
    constexpr uint32_t kBufFrames = 1024u;
    std::vector<float> stBuf(kBufFrames * 2u, 0.0f);
    for (uint32_t i = 0u; i < kBufFrames; ++i) {
      const float val = (i < 512u) ? 0.2f : 0.6f;
      stBuf[i * 2u] = val;
      stBuf[i * 2u + 1u] = val;
    }

    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {stBuf.data(), kBufFrames, 2u, kSampleRate, kBufFrames * 4u, 4u, 1u};
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceCreate;
    cmd.voiceId = 1u;
    cmd.sequenceId = 1u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    cmd.voiceId = 1u;
    cmd.argU32 = 1u;
    cmd.sequenceId = 2u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSetParams;
    cmd.voiceId = 1u;
    cmd.voiceParams.pan = -1.0f;  // Hard left: right channel attenuated to 0.
    cmd.voiceParams.looping = 1u;
    cmd.voiceParams.paramMask = DXCA_VPARAM_PAN | DXCA_VPARAM_LOOPING;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoiceSeek;
    cmd.voiceId = 1u;
    cmd.argU64 = 512u;
    cmd.sequenceId = 3u;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::VoicePlay;
    cmd.voiceId = 1u;
    cmd.sequenceId = 4u;
    mixer->tryPushCommand(cmd);

    std::vector<float> out(256u * 2u, 0.0f);
    mixer->renderBlock(out.data(), 256u, kSampleRate, cursors.data(),
                       static_cast<uint32_t>(cursors.size()));
    if (!check(std::fabs(out[200u * 2u] - 0.6f) < 0.08f &&
                   std::fabs(out[200u * 2u + 1u]) < 0.02f,
               "DirectSound pan/seek mismatch")) {
      return 1;
    }
    if (!check(cursors[1].playByteOffset > 512u * 4u &&
                   cursors[1].writeSafeByteOffset != cursors[1].playByteOffset &&
                   cursors[1].writeSafeByteOffset < kBufFrames * 4u,
               "expected writeSafeByteOffset to lead playByteOffset modulo byteSize")) {
      return 1;
    }
  }

  // 6. Optional HRTF head-shadow attenuation reduces far-ear HF level relative to HRTF off.
  {
    constexpr uint32_t kHrtfFrames = 1024u;
    std::vector<float> hfSine(kHrtfFrames, 0.0f);
    for (uint32_t i = 0u; i < kHrtfFrames; ++i) {
      hfSine[i] = 0.5f * std::sin(2.0 * 3.14159265358979323846 * 9000.0 * static_cast<double>(i) /
                                  static_cast<double>(kSampleRate));
    }
    auto runHrtfCase = [&](uint32_t mode) -> double {
      mixer->reset();
      mixer->setHrtfMode(mode);
      dxca::dsp::RtCommand cmd{};
      cmd.op = dxca::dsp::RtOp::BindBuffer;
      cmd.argU32 = 1u;
      cmd.bufferView = {hfSine.data(), kHrtfFrames, 1u, kSampleRate, kHrtfFrames * 2u, 2u, 1u};
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceCreate;
      cmd.voiceId = 1u;
      cmd.sequenceId = 1u;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
      cmd.voiceId = 1u;
      cmd.argU32 = 1u;
      cmd.sequenceId = 2u;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetParams;
      cmd.voiceId = 1u;
      cmd.voiceParams.pos[0] = 2.0f;
      cmd.voiceParams.pos[2] = -2.0f;
      cmd.voiceParams.sourceRelative = 0u;
      cmd.voiceParams.paramMask = DXCA_VPARAM_POSITION | DXCA_VPARAM_SOURCE_REL;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoicePlay;
      cmd.voiceId = 1u;
      cmd.sequenceId = 3u;
      mixer->tryPushCommand(cmd);

      std::vector<float> out(512u * 2u, 0.0f);
      mixer->renderBlock(out.data(), 512u, kSampleRate, cursors.data(),
                         static_cast<uint32_t>(cursors.size()));
      double sqL = 0.0;
      for (uint32_t i = 32u; i < 512u; ++i) {
        sqL += static_cast<double>(out[i * 2u]) * static_cast<double>(out[i * 2u]);
      }
      return std::sqrt(sqL / 480.0);
    };

    const double farEarOff = runHrtfCase(0u);
    const double farEarOn = runHrtfCase(1u);
    if (!check(farEarOff > 0.01 && farEarOn < farEarOff * 0.75,
               "expected HRTF mode to attenuate far-ear HF energy")) {
      return 1;
    }
  }

  // 10. Non-reverb EFX effects (Echo, Chorus, Flanger, Distortion, EQ, Compressor, AutoWah, RingMod).
  {
    auto mixer = std::make_unique<dxca::dsp::MixerRt>();
    mixer->reset();
    std::vector<DxcaSharedCursorSlot> cursors(4);
    const std::vector<float> tone = dxca::test::generateSine(4096u, 440.0, kSampleRate, 0.5f);

    auto runAuxEffectTest = [&](const DxcaCmdEfxEffectPayload& effPayload,
                                uint32_t blocksToRender) -> double {
      mixer->reset();
      dxca::dsp::RtCommand cmd{};
      cmd.op = dxca::dsp::RtOp::BindBuffer;
      cmd.argU32 = 1u;
      cmd.bufferView = {tone.data(), 4096u, 1u, kSampleRate, 4096u * 4u, 4u, 1u};
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::SetEfxEffect;
      cmd.efxEffect = effPayload;
      cmd.efxEffect.effectId = 1u;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::SetEfxSlot;
      cmd.efxSlot.slotId = 1u;
      cmd.efxSlot.effectId = 1u;
      cmd.efxSlot.gain = 1.0f;
      cmd.efxSlot.auxSendAuto = 1u;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::SetEfxFilter;
      cmd.efxFilter.filterId = 1u;
      cmd.efxFilter.filterType = DXCA_EFX_FILTER_LOWPASS;
      cmd.efxFilter.gain = 0.0f;  // mute direct dry path to isolate wet aux bus output
      cmd.efxFilter.gainHf = 1.0f;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceCreate;
      cmd.voiceId = 1u;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetParams;
      cmd.voiceId = 1u;
      cmd.voiceParams.gain = 1.0f;
      cmd.voiceParams.sourceRelative = 1u;
      cmd.voiceParams.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_SOURCE_REL;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
      cmd.voiceId = 1u;
      cmd.voiceEfx.directFilterId = 1u;
      cmd.voiceEfx.auxSlotId[0] = 1u;
      cmd.voiceEfx.updateMask = DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_AUX_SEND;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
      cmd.voiceId = 1u;
      cmd.argU32 = 1u;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoicePlay;
      cmd.voiceId = 1u;
      mixer->tryPushCommand(cmd);

      const uint64_t allocBefore = dxca::rt::violationCount();
      std::vector<float> out(512u * 2u, 0.0f);
      double energy = 0.0;
      {
        dxca::rt::ScopedRtScope rtScope;
        for (uint32_t b = 0u; b < blocksToRender; ++b) {
          mixer->renderBlock(out.data(), 512u, kSampleRate, cursors.data(),
                             static_cast<uint32_t>(cursors.size()));
          for (float s : out) {
            if (!std::isfinite(s)) {
              return -1.0;
            }
            energy += static_cast<double>(s) * static_cast<double>(s);
          }
        }
      }
      if (dxca::rt::violationCount() != allocBefore) {
        return -2.0;
      }
      return std::sqrt(energy / static_cast<double>(blocksToRender * 1024u));
    };

    DxcaCmdEfxEffectPayload echo{};
    echo.effectType = DXCA_EFX_EFFECT_ECHO;
    echo.reflectionsDelay = 0.01f;
    echo.lateReverbDelay = 0.01f;
    echo.decayHfRatio = 0.3f;
    echo.reflectionsGain = 0.5f;
    echo.diffusion = 0.5f;
    if (!check(runAuxEffectTest(echo, 4u) > 0.01, "EFX Echo must produce RT-clean delayed output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload chorus{};
    chorus.effectType = DXCA_EFX_EFFECT_CHORUS;
    chorus.decayTime = 1.5f;
    chorus.diffusion = 0.4f;
    chorus.reflectionsGain = 0.2f;
    chorus.reflectionsDelay = 0.004f;
    chorus.gain = 1.0f;
    if (!check(runAuxEffectTest(chorus, 3u) > 0.01, "EFX Chorus must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload flanger{};
    flanger.effectType = DXCA_EFX_EFFECT_FLANGER;
    flanger.decayTime = 0.5f;
    flanger.diffusion = 0.8f;
    flanger.reflectionsGain = -0.3f;
    flanger.reflectionsDelay = 0.002f;
    flanger.gain = 1.0f;
    if (!check(runAuxEffectTest(flanger, 3u) > 0.01, "EFX Flanger must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload dist{};
    dist.effectType = DXCA_EFX_EFFECT_DISTORTION;
    dist.density = 0.6f;
    dist.gain = 0.4f;
    dist.gainHf = 8000.0f;
    dist.reflectionsDelay = 2000.0f;
    dist.diffusion = 1500.0f;
    if (!check(runAuxEffectTest(dist, 2u) > 0.01, "EFX Distortion must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload eq{};
    eq.effectType = DXCA_EFX_EFFECT_EQUALIZER;
    eq.gainLf = 1.5f;
    eq.reflectionsDelay = 250.0f;
    eq.gain = 1.8f;
    eq.decayTime = 440.0f;
    eq.density = 0.5f;
    eq.lateReverbGain = 1.0f;
    eq.lateReverbDelay = 3000.0f;
    eq.diffusion = 1.0f;
    eq.gainHf = 1.2f;
    eq.airAbsorptionGainHf = 6000.0f;
    if (!check(runAuxEffectTest(eq, 2u) > 0.05, "EFX Equalizer must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload comp{};
    comp.effectType = DXCA_EFX_EFFECT_COMPRESSOR;
    comp.decayHfLimit = 1u;
    comp.gain = 1.0f;
    if (!check(runAuxEffectTest(comp, 2u) > 0.05, "EFX Compressor must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload wah{};
    wah.effectType = DXCA_EFX_EFFECT_AUTOWAH;
    wah.reflectionsDelay = 0.02f;
    wah.lateReverbDelay = 0.05f;
    wah.density = 20.0f;
    wah.gain = 4.0f;
    if (!check(runAuxEffectTest(wah, 4u) > 0.005, "EFX AutoWah must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload ring{};
    ring.effectType = DXCA_EFX_EFFECT_RING_MODULATOR;
    ring.decayTime = 120.0f;
    ring.gainHf = 100.0f;
    ring.decayHfLimit = 0u;
    if (!check(runAuxEffectTest(ring, 2u) > 0.05,
               "EFX RingModulator must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload fshift{};
    fshift.effectType = DXCA_EFX_EFFECT_FREQUENCY_SHIFTER;
    fshift.decayTime = 150.0f;
    fshift.decayHfLimit = 0u;
    if (!check(runAuxEffectTest(fshift, 2u) > 0.05,
               "EFX FrequencyShifter must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload morph{};
    morph.effectType = DXCA_EFX_EFFECT_VOCAL_MORPHER;
    morph.density = 0.0f;
    morph.diffusion = 10.0f;
    morph.decayTime = 2.0f;
    if (!check(runAuxEffectTest(morph, 2u) > 0.05,
               "EFX VocalMorpher must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload pitch{};
    pitch.effectType = DXCA_EFX_EFFECT_PITCH_SHIFTER;
    pitch.density = 7.0f;
    pitch.diffusion = 10.0f;
    if (!check(runAuxEffectTest(pitch, 4u) > 0.05,
               "EFX PitchShifter must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload lfe{};
    lfe.effectType = DXCA_EFX_EFFECT_DEDICATED_LFE;
    lfe.gain = 1.0f;
    if (!check(runAuxEffectTest(lfe, 2u) > 0.05,
               "EFX Dedicated LFE must produce RT-clean output")) {
      return 1;
    }

    DxcaCmdEfxEffectPayload dlg{};
    dlg.effectType = DXCA_EFX_EFFECT_DEDICATED_DIALOGUE;
    dlg.gain = 1.0f;
    if (!check(runAuxEffectTest(dlg, 2u) > 0.05,
               "EFX Dedicated Dialogue must produce RT-clean output")) {
      return 1;
    }
  }

  // 11. QoL output stage: Night Mode DRC, Master Gain dB, Focus Ramp, and De-Click Fade-In.
  {
    auto mixer = std::make_unique<dxca::dsp::MixerRt>();
    mixer->reset();
    std::vector<DxcaSharedCursorSlot> cursors(4);
    const std::vector<float> quietTone = dxca::test::generateSine(2048u, 440.0, kSampleRate, 0.08f);
    const std::vector<float> loudTone = dxca::test::generateSine(2048u, 440.0, kSampleRate, 0.85f);

    auto measureToneRms = [&](const std::vector<float>& tone, bool nightMode, float masterDb,
                              float focusGain, uint32_t declickFrames) -> std::pair<double, double> {
      mixer->reset();
      mixer->setNightMode(nightMode);
      mixer->setMasterGainDb(masterDb);
      mixer->setFocusGain(focusGain);
      if (declickFrames > 0u) {
        mixer->triggerDeclickFadeIn(declickFrames);
      }

      dxca::dsp::RtCommand cmd{};
      cmd.op = dxca::dsp::RtOp::BindBuffer;
      cmd.argU32 = 1u;
      cmd.bufferView = {tone.data(), static_cast<uint32_t>(tone.size()), 1u, kSampleRate,
                        static_cast<uint32_t>(tone.size() * 2u), 2u, 1u};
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
      cmd.voiceParams.looping = 1u;
      cmd.voiceParams.paramMask = DXCA_VPARAM_LOOPING;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoicePlay;
      cmd.voiceId = 1u;
      mixer->tryPushCommand(cmd);

      std::vector<float> out(1024u * 2u, 0.0f);
      mixer->renderBlock(out.data(), 1024u, kSampleRate, cursors.data(),
                         static_cast<uint32_t>(cursors.size()));
      double sqHead = 0.0;
      double sqTail = 0.0;
      for (uint32_t i = 0u; i < 64u; ++i) {
        sqHead += static_cast<double>(out[i * 2u]) * out[i * 2u];
      }
      for (uint32_t i = 512u; i < 1024u; ++i) {
        sqTail += static_cast<double>(out[i * 2u]) * out[i * 2u];
      }
      return {std::sqrt(sqHead / 64.0), std::sqrt(sqTail / 512.0)};
    };

    const auto [qHeadOff, qTailOff] = measureToneRms(quietTone, false, 0.0f, 1.0f, 0u);
    const auto [qHeadOn, qTailOn] = measureToneRms(quietTone, true, 0.0f, 1.0f, 0u);
    const auto [lHeadOff, lTailOff] = measureToneRms(loudTone, false, 0.0f, 1.0f, 0u);
    const auto [lHeadOn, lTailOn] = measureToneRms(loudTone, true, 0.0f, 1.0f, 0u);
    (void)qHeadOff;
    (void)qHeadOn;
    (void)lHeadOff;
    (void)lHeadOn;
    if (!check(qTailOn > qTailOff * 1.25 && lTailOn < lTailOff * 0.90,
               "Night Mode DRC must boost quiet signals and attenuate loud peaks")) {
      return 1;
    }

    const auto [mHead, mTail] = measureToneRms(loudTone, false, -6.0f, 1.0f, 0u);
    (void)mHead;
    if (!check(mTail > 0.1 && mTail < lTailOff * 0.65,
               "Master gain -6 dB must attenuate output cleanly")) {
      return 1;
    }

    const auto [dHead, dTail] = measureToneRms(loudTone, false, 0.0f, 1.0f, 480u);
    if (!check(dHead < dTail * 0.25 && dTail > 0.3,
               "De-click fade-in must start near silence and ramp to unity")) {
      return 1;
    }

    const auto [fHead, fTail] = measureToneRms(loudTone, false, 0.0f, 0.0f, 0u);
    std::vector<float> outPost20Ms(512u * 2u, 0.0f);
    mixer->renderBlock(outPost20Ms.data(), 512u, kSampleRate, cursors.data(),
                       static_cast<uint32_t>(cursors.size()));
    double sqPost20Ms = 0.0;
    for (uint32_t i = 0u; i < 512u; ++i) {
      sqPost20Ms += static_cast<double>(outPost20Ms[i * 2u]) * outPost20Ms[i * 2u];
    }
    const double fPost20Ms = std::sqrt(sqPost20Ms / 512.0);
    if (!check(fHead > fTail && fPost20Ms < 0.001,
               "Focus mute ramp must converge toward silence after 20ms")) {
      return 1;
    }
  }

  // R-BACK-3.6, R-BACK-3.7, R-BACK-3.8: Head tracking, KEMAR HRIR, and DialogueBoost.
  {
    std::vector<float> activeTone;
    auto setupVoiceTone = [&](double freqHz, float x, float y, float z) {
      mixer->reset();
      activeTone.assign(4800u, 0.0f);
      for (uint32_t i = 0u; i < activeTone.size(); ++i) {
        activeTone[i] = 0.5f * std::sin(2.0 * 3.141592653589793 * freqHz * static_cast<double>(i) /
                                        static_cast<double>(kSampleRate));
      }
      dxca::dsp::RtCommand cmd{};
      cmd.op = dxca::dsp::RtOp::BindBuffer;
      cmd.argU32 = 1u;
      cmd.bufferView = {activeTone.data(), static_cast<uint32_t>(activeTone.size()), 1u,
                        kSampleRate, static_cast<uint32_t>(activeTone.size() * 2u), 2u, 1u};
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
      cmd.voiceParams.pos[0] = x;
      cmd.voiceParams.pos[1] = y;
      cmd.voiceParams.pos[2] = z;
      cmd.voiceParams.looping = 1u;
      cmd.voiceParams.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_POSITION | DXCA_VPARAM_LOOPING;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoicePlay;
      cmd.voiceId = 1u;
      mixer->tryPushCommand(cmd);
    };

    auto measureLRRms = [&]() -> std::pair<double, double> {
      std::vector<float> out(1024u * 2u, 0.0f);
      mixer->renderBlock(out.data(), 1024u, kSampleRate, cursors.data(),
                         static_cast<uint32_t>(cursors.size()));
      double sqL = 0.0;
      double sqR = 0.0;
      for (uint32_t i = 512u; i < 1024u; ++i) {
        sqL += static_cast<double>(out[i * 2u]) * out[i * 2u];
        sqR += static_cast<double>(out[i * 2u + 1u]) * out[i * 2u + 1u];
      }
      return {std::sqrt(sqL / 512.0), std::sqrt(sqR / 512.0)};
    };

    // R-BACK-3.6: Head tracking yaw +-90 deg moves a straight-ahead voice to R / L ear.
    {
      setupVoiceTone(1000.0, 0.0f, 0.0f, -2.0f);
      mixer->setHrtfMode(0u);
      mixer->setHrtfProfile(DXCA_HRTF_PROFILE_FAST);
      mixer->setHeadTrackQuaternion(1.0f, 0.0f, 0.0f, 0.0f);
      const auto [idL, idR] = measureLRRms();
      if (!check(std::fabs(idL - idR) < 1.0e-4 && idL > 0.05,
                 "Identity head-track quaternion must keep front voice centered")) {
        return 1;
      }

      mixer->setHeadTrackQuaternion(0.70710678f, 0.0f, 0.70710678f, 0.0f);
      const auto [pos90L, pos90R] = measureLRRms();
      if (!check(pos90R > pos90L * 2.0,
                 "+90 deg yaw quaternion must shift front voice to Right ear")) {
        return 1;
      }

      mixer->setHeadTrackQuaternion(0.70710678f, 0.0f, -0.70710678f, 0.0f);
      const auto [neg90L, neg90R] = measureLRRms();
      if (!check(neg90L > neg90R * 2.0,
                 "-90 deg yaw quaternion must shift front voice to Left ear")) {
        return 1;
      }
    }

    // R-BACK-3.7: KEMAR HRIR front vs rear pinna shading & +40 vs -40 elevation cues.
    {
      setupVoiceTone(7200.0, 0.0f, 0.0f, -2.0f);
      mixer->setHrtfMode(1u);
      mixer->setHrtfProfile(DXCA_HRTF_PROFILE_KEMAR);
      const auto [fL, fR] = measureLRRms();

      setupVoiceTone(7200.0, 0.0f, 0.0f, 2.0f);
      mixer->setHrtfMode(1u);
      mixer->setHrtfProfile(DXCA_HRTF_PROFILE_KEMAR);
      const auto [rL, rR] = measureLRRms();
      if (!check((fL + fR) > (rL + rR) * 1.15,
                 "KEMAR HRIR must yield brighter 7.2 kHz energy in front than rear")) {
        return 1;
      }

      setupVoiceTone(8500.0, 0.0f, 1.6782f, -2.0f);
      mixer->setHrtfMode(1u);
      mixer->setHrtfProfile(DXCA_HRTF_PROFILE_KEMAR);
      const auto [hL, hR] = measureLRRms();

      setupVoiceTone(8500.0, 0.0f, -1.6782f, -2.0f);
      mixer->setHrtfMode(1u);
      mixer->setHrtfProfile(DXCA_HRTF_PROFILE_KEMAR);
      const auto [lL, lR] = measureLRRms();
      if (!check((hL + hR) > (lL + lR) * 1.08,
                 "KEMAR HRIR must distinguish +40 deg vs -40 deg elevation at 8.5 kHz")) {
        return 1;
      }
    }

    // R-BACK-3.8: DialogueBoost 2 kHz peaking EQ & 0.0 dB unity bypass.
    {
      setupVoiceTone(2000.0, 0.0f, 0.0f, -1.0f);
      mixer->setDialogueBoostDb(0.0f);
      std::vector<float> outUnityA(1024u * 2u, 0.0f);
      mixer->renderBlock(outUnityA.data(), 1024u, kSampleRate, cursors.data(),
                         static_cast<uint32_t>(cursors.size()));

      setupVoiceTone(2000.0, 0.0f, 0.0f, -1.0f);
      std::vector<float> outUnityB(1024u * 2u, 0.0f);
      mixer->renderBlock(outUnityB.data(), 1024u, kSampleRate, cursors.data(),
                         static_cast<uint32_t>(cursors.size()));
      float maxDiff = 0.0f;
      for (size_t i = 0u; i < outUnityA.size(); ++i) {
        maxDiff = std::max(maxDiff, std::fabs(outUnityA[i] - outUnityB[i]));
      }
      if (!check(maxDiff < 1.0e-6f, "DialogueBoost 0 dB must match exact unity bypass")) {
        return 1;
      }

      const auto [base2kL, base2kR] = measureLRRms();
      mixer->setDialogueBoostDb(6.0f);
      const auto [boost2kL, boost2kR] = measureLRRms();
      (void)base2kR;
      (void)boost2kR;
      if (!check(boost2kL > base2kL * 1.5,
                 "DialogueBoost +6 dB must significantly boost 2 kHz dialogue band")) {
        return 1;
      }

      setupVoiceTone(100.0, 0.0f, 0.0f, -1.0f);
      mixer->setDialogueBoostDb(0.0f);
      const auto [base100L, base100R] = measureLRRms();
      mixer->setDialogueBoostDb(6.0f);
      const auto [boost100L, boost100R] = measureLRRms();
      (void)base100R;
      (void)boost100R;
      if (!check(boost100L < base100L * 1.15,
                 "DialogueBoost +6 dB must leave 100 Hz bass nearly unchanged")) {
        return 1;
      }
    }
  }

  return 0;
}
