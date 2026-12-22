#include "dsp/mixer_rt.hpp"
#include "dxca/rt_guard.hpp"

#include <time.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace {

bool runVoiceTier(uint32_t voiceCount, uint32_t iters) {
  constexpr uint32_t kSampleRate = 48000u;
  constexpr uint32_t kBlockFrames = 256u;
  constexpr uint32_t kWarmup = 100u;
  constexpr uint32_t kBufFrames = 4096u;
  constexpr double kPeriodNs = 5333333.333;

  auto mixer = std::make_unique<dxca::dsp::MixerRt>();
  mixer->reset();
  std::array<DxcaSharedCursorSlot, dxca::dsp::kMaxVoices> cursors{};

  std::vector<float> sineBuf(kBufFrames, 0.0f);
  for (uint32_t i = 0u; i < kBufFrames; ++i) {
    const double phase = 2.0 * 3.14159265358979323846 * 440.0 * i / kSampleRate;
    sineBuf[i] = static_cast<float>(std::sin(phase) * 0.25);
  }

  {
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = 1u;
    cmd.bufferView = {sineBuf.data(),
                      kBufFrames,
                      1u,
                      kSampleRate,
                      static_cast<uint32_t>(sineBuf.size() * sizeof(float)),
                      4u,
                      1u};
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::SetEfxEffect;
    cmd.efxEffect.effectId = 1u;
    cmd.efxEffect.effectType = DXCA_EFX_EFFECT_EAXREVERB;
    cmd.efxEffect.density = 1.0f;
    cmd.efxEffect.diffusion = 1.0f;
    cmd.efxEffect.gain = 0.32f;
    cmd.efxEffect.gainHf = 0.89f;
    cmd.efxEffect.gainLf = 1.0f;
    cmd.efxEffect.decayTime = 1.49f;
    cmd.efxEffect.decayHfRatio = 0.83f;
    cmd.efxEffect.reflectionsGain = 0.05f;
    cmd.efxEffect.reflectionsDelay = 0.007f;
    cmd.efxEffect.lateReverbGain = 1.26f;
    cmd.efxEffect.lateReverbDelay = 0.011f;
    cmd.efxEffect.airAbsorptionGainHf = 0.994f;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::SetEfxFilter;
    cmd.efxFilter.filterId = 1u;
    cmd.efxFilter.filterType = DXCA_EFX_FILTER_LOWPASS;
    cmd.efxFilter.gain = 1.0f;
    cmd.efxFilter.gainHf = 0.65f;
    cmd.efxFilter.gainLf = 1.0f;
    mixer->tryPushCommand(cmd);

    cmd = {};
    cmd.op = dxca::dsp::RtOp::SetEfxSlot;
    cmd.efxSlot.slotId = 1u;
    cmd.efxSlot.effectId = 1u;
    cmd.efxSlot.gain = 1.0f;
    cmd.efxSlot.auxSendAuto = 1u;
    mixer->tryPushCommand(cmd);

    for (uint32_t v = 1u; v <= voiceCount; ++v) {
      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceCreate;
      cmd.voiceId = v;
      cmd.sequenceId = 1u;
      mixer->tryPushCommand(cmd);

      const float angle =
          (2.0f * 3.14159265f * static_cast<float>(v)) / static_cast<float>(voiceCount);
      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetParams;
      cmd.voiceId = v;
      cmd.voiceParams.gain = 0.5f;
      cmd.voiceParams.pitch = 0.95f + 0.1f * static_cast<float>(v % 5u) / 4.0f;
      cmd.voiceParams.minGain = 0.0f;
      cmd.voiceParams.maxGain = 1.0f;
      cmd.voiceParams.refDist = 1.0f;
      cmd.voiceParams.maxDist = 100.0f;
      cmd.voiceParams.rolloff = 1.0f;
      cmd.voiceParams.pos[0] = 3.0f * std::cos(angle);
      cmd.voiceParams.pos[1] = 0.0f;
      cmd.voiceParams.pos[2] = 3.0f * std::sin(angle);
      cmd.voiceParams.vel[0] = 1.0f;
      cmd.voiceParams.looping = 1u;
      cmd.voiceParams.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_MIN_GAIN |
                                  DXCA_VPARAM_MAX_GAIN | DXCA_VPARAM_REF_DIST |
                                  DXCA_VPARAM_MAX_DIST | DXCA_VPARAM_ROLLOFF |
                                  DXCA_VPARAM_POSITION | DXCA_VPARAM_VELOCITY | DXCA_VPARAM_LOOPING;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
      cmd.voiceId = v;
      cmd.voiceEfx.auxSlotId[0] = 1u;
      cmd.voiceEfx.auxFilterId[0] = (v % 4u == 0u) ? 1u : 0u;
      cmd.voiceEfx.updateMask = DXCA_VEFX_AUX_SEND;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
      cmd.voiceId = v;
      cmd.argU32 = 1u;
      cmd.sequenceId = 2u;
      mixer->tryPushCommand(cmd);

      cmd = {};
      cmd.op = dxca::dsp::RtOp::VoicePlay;
      cmd.voiceId = v;
      cmd.sequenceId = 3u;
      mixer->tryPushCommand(cmd);
    }
  }

  std::vector<float> out(kBlockFrames * 2u, 0.0f);
  for (uint32_t i = 0u; i < kWarmup; ++i) {
    mixer->renderBlock(out.data(), kBlockFrames, kSampleRate, cursors.data(),
                       static_cast<uint32_t>(cursors.size()));
  }

  std::vector<uint64_t> samplesNs(iters, 0u);
  const uint64_t violBefore = dxca::rt::violationCount();
  {
    dxca::rt::ScopedRtScope rtScope;
    for (uint32_t i = 0u; i < iters; ++i) {
      const uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
      mixer->renderBlock(out.data(), kBlockFrames, kSampleRate, cursors.data(),
                         static_cast<uint32_t>(cursors.size()));
      const uint64_t t1 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
      samplesNs[i] = t1 - t0;
    }
  }
  const uint64_t violAfter = dxca::rt::violationCount();
  if (violAfter != violBefore) {
    std::fprintf(stderr, "[dxca-bench] FAIL: RT alloc violation count delta=%llu\n",
                 static_cast<unsigned long long>(violAfter - violBefore));
    return false;
  }

  for (float s : out) {
    if (!std::isfinite(s) || std::fabs(s) > 1.0001f) {
      std::fprintf(stderr, "[dxca-bench] FAIL: invalid output sample %.6f\n", s);
      return false;
    }
  }
  if (mixer->underrunCount() != 0u) {
    std::fprintf(stderr, "[dxca-bench] FAIL: underruns=%llu\n",
                 static_cast<unsigned long long>(mixer->underrunCount()));
    return false;
  }

  std::sort(samplesNs.begin(), samplesNs.end());
  double sumNs = 0.0;
  for (uint64_t ns : samplesNs) {
    sumNs += static_cast<double>(ns);
  }
  const double meanNs = sumNs / static_cast<double>(samplesNs.size());
  const uint64_t p50Ns = samplesNs[samplesNs.size() / 2u];
  const uint64_t p99Ns = samplesNs[(samplesNs.size() * 99u) / 100u];
  const uint64_t maxNs = samplesNs.back();
  const double pctPeriod = (meanNs / kPeriodNs) * 100.0;

  std::printf(
      "[dxca-bench] voices=%3u mean=%8.0f ns (%5.2f%% of 5.33ms) p50=%llu ns p99=%llu ns max=%llu "
      "ns\n",
      voiceCount, meanNs, pctPeriod, static_cast<unsigned long long>(p50Ns),
      static_cast<unsigned long long>(p99Ns), static_cast<unsigned long long>(maxNs));

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_UNDEFINED__)
  constexpr bool kSanitizerBuild = true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
  constexpr bool kSanitizerBuild = true;
#else
  constexpr bool kSanitizerBuild = false;
#endif
#else
  constexpr bool kSanitizerBuild = false;
#endif
  if (!kSanitizerBuild && meanNs >= 533000.0) {
    std::fprintf(stderr, "[dxca-bench] FAIL: mean %.0f ns >= 533000 ns (10%% period gate)\n",
                 meanNs);
    return false;
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  uint32_t iters = 1000u;
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::strcmp(argv[i], "--iters") == 0) {
      const long v = std::strtol(argv[i + 1], nullptr, 10);
      if (v > 0 && v <= 100000) {
        iters = static_cast<uint32_t>(v);
      }
    }
  }

  for (uint32_t voices : {32u, 64u, 128u}) {
    if (!runVoiceTier(voices, iters)) {
      return 1;
    }
  }
  return 0;
}
