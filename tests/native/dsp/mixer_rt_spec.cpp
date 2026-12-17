#include "dxca/dsp/mixer_rt.hpp"
#include "dxca/rt_guard.hpp"
#include "pcm_oracle.hpp"

#include <array>
#include <cmath>
#include <cstdio>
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

  // 1. Offline PCM oracle verification on mono 1500 Hz sine wave.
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

  // 3. Streaming queue check: 4 buffers of 256 frames each, rendered across 5 blocks of 256 frames.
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

  return 0;
}
