#include "dxca/dsp/mixer_rt.hpp"
#include "dxca/rt_guard.hpp"
#include "pbt_harness.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace {

constexpr uint64_t kSeed = 0x4458434145465831ull;
constexpr uint32_t kBlockFrames = 256u;
constexpr uint32_t kCursorSlots = 32u;

std::atomic<uint32_t> gRtViolations{0u};

void onRtViolation(std::size_t) {
  gRtViolations.fetch_add(1u, std::memory_order_relaxed);
}

struct DecodedSlab {
  std::vector<float> samples;
  dxca::dsp::RtBufferView view{};
};

float pickAdversarialFloat(dxca::test::SplitMix64& rng, float lo, float hi) {
  const uint32_t mode = rng.range(0u, 8u);
  switch (mode) {
    case 0u:
      return std::numeric_limits<float>::quiet_NaN();
    case 1u:
      return std::numeric_limits<float>::infinity();
    case 2u:
      return -std::numeric_limits<float>::infinity();
    case 3u:
      return -10.0f;
    case 4u:
      return 0.0f;
    case 5u:
      return 1000.0f;
    default: {
      const float t = static_cast<float>(rng.range(0u, 1001u)) / 1000.0f;
      return lo + t * (hi - lo);
    }
  }
}

bool makeDecodedSlab(uint32_t fmt, uint32_t sampleRate, bool includeNanPcm, DecodedSlab* out) {
  constexpr uint32_t kFrames = 512u;
  uint32_t inCh = 1u;
  uint32_t bps = 2u;
  bool isFloat = false;
  switch (fmt) {
    case DXCA_FMT_MONO8:
      inCh = 1u;
      bps = 1u;
      break;
    case DXCA_FMT_MONO16:
      inCh = 1u;
      bps = 2u;
      break;
    case DXCA_FMT_MONO24:
      inCh = 1u;
      bps = 3u;
      break;
    case DXCA_FMT_MONO32:
      inCh = 1u;
      bps = 4u;
      break;
    case DXCA_FMT_MONO_F32:
      inCh = 1u;
      bps = 4u;
      isFloat = true;
      break;
    case DXCA_FMT_STEREO16:
      inCh = 2u;
      bps = 2u;
      break;
    case DXCA_FMT_QUAD16:
      inCh = 4u;
      bps = 2u;
      break;
    case DXCA_FMT_51CHN16:
      inCh = 6u;
      bps = 2u;
      break;
    case DXCA_FMT_71CHN16:
      inCh = 8u;
      bps = 2u;
      break;
    default:
      return false;
  }

  std::vector<uint8_t> raw(kFrames * inCh * bps, 0u);
  for (uint32_t f = 0u; f < kFrames; ++f) {
    const double s =
        std::sin(2.0 * 3.14159265358979323846 * 440.0 * static_cast<double>(f) / 48000.0) * 0.5;
    for (uint32_t c = 0u; c < inCh; ++c) {
      const size_t off = (static_cast<size_t>(f) * inCh + c) * bps;
      if (isFloat) {
        float fv = static_cast<float>(s);
        if (includeNanPcm && (f == 13u || f == 97u)) {
          fv = (f == 13u) ? std::numeric_limits<float>::quiet_NaN()
                          : std::numeric_limits<float>::infinity();
        }
        std::memcpy(&raw[off], &fv, sizeof(fv));
      } else if (bps == 1u) {
        raw[off] = static_cast<uint8_t>(static_cast<int>(s * 120.0) + 128);
      } else if (bps == 2u) {
        const int16_t iv = static_cast<int16_t>(s * 20000.0);
        raw[off + 0] = static_cast<uint8_t>(iv & 0xff);
        raw[off + 1] = static_cast<uint8_t>((iv >> 8) & 0xff);
      } else if (bps == 3u) {
        const int32_t iv = static_cast<int32_t>(s * 4000000.0);
        raw[off + 0] = static_cast<uint8_t>(iv & 0xff);
        raw[off + 1] = static_cast<uint8_t>((iv >> 8) & 0xff);
        raw[off + 2] = static_cast<uint8_t>((iv >> 16) & 0xff);
      } else if (bps == 4u) {
        const int32_t iv = static_cast<int32_t>(s * 1000000000.0);
        raw[off + 0] = static_cast<uint8_t>(iv & 0xff);
        raw[off + 1] = static_cast<uint8_t>((iv >> 8) & 0xff);
        raw[off + 2] = static_cast<uint8_t>((iv >> 16) & 0xff);
        raw[off + 3] = static_cast<uint8_t>((iv >> 24) & 0xff);
      }
    }
  }

  uint32_t outCh = 0u;
  uint32_t outFrames = 0u;
  uint32_t outBpf = 0u;
  if (!dxca::dsp::computeDecodedLayout(fmt, static_cast<uint32_t>(raw.size()), &outCh, &outFrames,
                                       &outBpf)) {
    return false;
  }
  out->samples.assign(static_cast<size_t>(outFrames) * outCh, 0.0f);
  if (!dxca::dsp::decodePcmToFloat(raw.data(), static_cast<uint32_t>(raw.size()), fmt,
                                   out->samples.data(),
                                   static_cast<uint32_t>(out->samples.size()))) {
    return false;
  }
  for (float v : out->samples) {
    if (!std::isfinite(v)) {
      return false;
    }
  }
  out->view.interleavedSamples = out->samples.data();
  out->view.frameCount = outFrames;
  out->view.channels = outCh;
  out->view.sampleRate = sampleRate;
  out->view.byteSize = static_cast<uint32_t>(raw.size());
  out->view.bytesPerFrame = outBpf;
  out->view.valid = 1u;
  return true;
}

double computeRms(const std::vector<float>& stereo) {
  double sum = 0.0;
  for (float v : stereo) {
    sum += static_cast<double>(v) * static_cast<double>(v);
  }
  return std::sqrt(sum / static_cast<double>(stereo.size()));
}

}  // namespace

int main() {
  dxca::rt::setViolationHandler(&onRtViolation);
  dxca::test::SplitMix64 rng(kSeed);
  dxca::test::ScenarioHits hits;
  dxca::test::TraceRecorder trace;

  const uint32_t formats[] = {
      DXCA_FMT_MONO8,   DXCA_FMT_MONO16, DXCA_FMT_MONO24,  DXCA_FMT_MONO32, DXCA_FMT_MONO_F32,
      DXCA_FMT_STEREO16, DXCA_FMT_QUAD16, DXCA_FMT_51CHN16, DXCA_FMT_71CHN16,
  };
  const uint32_t sampleRates[] = {22050u, 44100u, 48000u, 96000u};

  auto mixer = std::make_unique<dxca::dsp::MixerRt>();

  for (uint32_t c = 0u; c < 96u; ++c) {
    trace.clear();
    mixer->reset();
    std::array<DxcaSharedCursorSlot, kCursorSlots> cursorTable{};
    std::vector<std::unique_ptr<DecodedSlab>> ownedSlabs;
    std::array<uint32_t, 17> totalQueuedByVoice{};
    std::array<bool, 17> voiceAllocated{};
    std::array<bool, 17> voiceLooping{};

    uint32_t seq = 1u;
    uint32_t outRate = 48000u;
    std::vector<float> outStereo(kBlockFrames * 2u, 0.0f);

    // Pre-seed 8 multi-format decoded slabs (including NaN/Inf MONO_F32).
    for (uint32_t b = 1u; b <= 8u; ++b) {
      auto slab = std::make_unique<DecodedSlab>();
      const bool nanF32 = (b == 5u);
      const uint32_t fmt = nanF32 ? DXCA_FMT_MONO_F32 : formats[b % 9u];
      if (!makeDecodedSlab(fmt, 48000u, nanF32, slab.get())) {
        std::fprintf(stderr, "mixer_efx_prop_spec failure: decode/NaN sanitize failed\n");
        return 1;
      }
      if (nanF32) {
        hits.hit("nan_pcm_sanitized");
      }
      dxca::dsp::RtCommand cmd{};
      cmd.op = dxca::dsp::RtOp::BindBuffer;
      cmd.argU32 = b;
      cmd.sequenceId = seq++;
      cmd.bufferView = slab->view;
      mixer->tryPushCommand(cmd);
      ownedSlabs.push_back(std::move(slab));
    }

    for (uint32_t step = 0u; step < 80u; ++step) {
      const uint32_t op = rng.range(0u, 11u);
      switch (op) {
        case 0u: {
          dxca::dsp::RtCommand cmd{};
          cmd.op = dxca::dsp::RtOp::SetGlobalModel;
          cmd.sequenceId = seq++;
          cmd.globalModel.distanceModel = rng.range(0u, 7u);
          cmd.globalModel.resamplerMode = rng.range(0u, 3u);
          cmd.globalModel.eaxEnabled = rng.coin(7, 8) ? 1u : 0u;
          cmd.globalModel.dopplerFactor = rng.coin(1, 4) ? 8.0f : 1.0f;
          cmd.globalModel.dopplerVelocity = 1.0f;
          cmd.globalModel.speedOfSound = rng.coin(1, 4) ? 30.0f : 343.3f;
          mixer->tryPushCommand(cmd);
          if (cmd.globalModel.dopplerFactor > 1.0f) {
            hits.hit("doppler_extreme");
          }
          trace.record(step, "global_model", cmd.globalModel.resamplerMode,
                       cmd.globalModel.distanceModel);
          break;
        }
        case 1u: {
          // Mutate EFX reverb (mix valid and adversarial NaN/Inf/extreme parameters).
          dxca::dsp::RtCommand cmd{};
          cmd.op = dxca::dsp::RtOp::SetEfxEffect;
          cmd.sequenceId = seq++;
          auto& e = cmd.efxEffect;
          e.effectId = rng.range(1u, 5u);
          const uint32_t types[] = {DXCA_EFX_EFFECT_NULL, DXCA_EFX_EFFECT_REVERB,
                                    DXCA_EFX_EFFECT_EAXREVERB};
          e.effectType = types[rng.range(0u, 3u)];
          if (rng.coin(1, 4)) {
            hits.hit("adversarial_efx_params");
            e.density = pickAdversarialFloat(rng, 0.0f, 1.0f);
            e.diffusion = pickAdversarialFloat(rng, 0.0f, 1.0f);
            e.gain = pickAdversarialFloat(rng, 0.0f, 1.0f);
            e.gainHf = pickAdversarialFloat(rng, 0.0f, 1.0f);
            e.gainLf = pickAdversarialFloat(rng, 0.0f, 1.0f);
            e.decayTime = pickAdversarialFloat(rng, 0.1f, 20.0f);
            e.decayHfRatio = pickAdversarialFloat(rng, 0.1f, 2.0f);
            e.reflectionsGain = pickAdversarialFloat(rng, 0.0f, 3.16f);
            e.reflectionsDelay = pickAdversarialFloat(rng, 0.0f, 0.3f);
            e.lateReverbGain = pickAdversarialFloat(rng, 0.0f, 10.0f);
            e.lateReverbDelay = pickAdversarialFloat(rng, 0.0f, 0.1f);
            e.airAbsorptionGainHf = pickAdversarialFloat(rng, 0.892f, 1.0f);
            e.roomRolloffFactor = pickAdversarialFloat(rng, 0.0f, 10.0f);
          } else {
            e.density = 0.85f;
            e.diffusion = 0.9f;
            e.gain = 0.45f;
            e.gainHf = 0.82f;
            e.gainLf = 0.95f;
            e.decayTime = 1.6f;
            e.decayHfRatio = 0.78f;
            e.reflectionsGain = 0.14f;
            e.reflectionsDelay = 0.01f;
            e.lateReverbGain = 1.25f;
            e.lateReverbDelay = 0.015f;
            e.airAbsorptionGainHf = 0.994f;
          }
          e.decayHfLimit = rng.coin(1, 2) ? 1u : 0u;
          mixer->tryPushCommand(cmd);

          dxca::dsp::RtCommand scmd{};
          scmd.op = dxca::dsp::RtOp::SetEfxSlot;
          scmd.sequenceId = seq++;
          scmd.efxSlot.slotId = rng.range(1u, 5u);
          scmd.efxSlot.effectId = e.effectId;
          scmd.efxSlot.gain = rng.coin(1, 5) ? pickAdversarialFloat(rng, 0.0f, 1.0f) : 1.0f;
          scmd.efxSlot.auxSendAuto = 1u;
          mixer->tryPushCommand(scmd);
          hits.hit("effect_slot_rebind");
          trace.record(step, "efx_set", e.effectId, scmd.efxSlot.slotId);
          break;
        }
        case 2u: {
          dxca::dsp::RtCommand cmd{};
          cmd.op = dxca::dsp::RtOp::SetEfxFilter;
          cmd.sequenceId = seq++;
          cmd.efxFilter.filterId = rng.range(1u, 5u);
          cmd.efxFilter.filterType = rng.range(0u, 4u);
          cmd.efxFilter.gain = rng.coin(1, 4) ? pickAdversarialFloat(rng, 0.0f, 1.0f) : 0.85f;
          cmd.efxFilter.gainHf = rng.coin(1, 4) ? pickAdversarialFloat(rng, 0.0f, 1.0f) : 0.65f;
          cmd.efxFilter.gainLf = rng.coin(1, 4) ? pickAdversarialFloat(rng, 0.0f, 1.0f) : 0.70f;
          mixer->tryPushCommand(cmd);
          if (cmd.efxFilter.filterType != DXCA_EFX_FILTER_NULL) {
            hits.hit("efx_filter_biquad");
          }
          trace.record(step, "filter_set", cmd.efxFilter.filterId, cmd.efxFilter.filterType);
          break;
        }
        case 3u:
        case 4u: {
          const uint32_t vid = rng.range(1u, 17u);
          if (!voiceAllocated[vid]) {
            dxca::dsp::RtCommand vc{};
            vc.op = dxca::dsp::RtOp::VoiceCreate;
            vc.voiceId = vid;
            vc.sequenceId = seq++;
            mixer->tryPushCommand(vc);
            voiceAllocated[vid] = true;
            totalQueuedByVoice[vid] = 0u;
          }
          if (rng.coin(1, 2)) {
            // Queue streaming buffers
            dxca::dsp::RtCommand q{};
            q.op = dxca::dsp::RtOp::VoiceQueueBuffer;
            q.voiceId = vid;
            q.sequenceId = seq++;
            q.argU32 = rng.range(1u, 9u);
            q.argSeq = ++totalQueuedByVoice[vid];
            mixer->tryPushCommand(q);
          } else {
            dxca::dsp::RtCommand sb{};
            sb.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
            sb.voiceId = vid;
            sb.sequenceId = seq++;
            sb.argU32 = rng.range(1u, 9u);
            mixer->tryPushCommand(sb);

            dxca::dsp::RtCommand vp{};
            vp.op = dxca::dsp::RtOp::VoiceSetParams;
            vp.voiceId = vid;
            vp.sequenceId = seq++;
            vp.voiceParams.gain = 0.25f;
            vp.voiceParams.pitch = 0.75f + 0.5f * static_cast<float>(rng.range(0u, 5u)) * 0.25f;
            vp.voiceParams.looping = 1u;
            vp.voiceParams.pos[0] = static_cast<float>(static_cast<int32_t>(rng.range(0u, 11u)) - 5);
            vp.voiceParams.vel[0] = rng.coin(1, 3) ? 120.0f : 0.0f;
            vp.voiceParams.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH |
                                       DXCA_VPARAM_LOOPING | DXCA_VPARAM_POSITION |
                                       DXCA_VPARAM_VELOCITY;
            mixer->tryPushCommand(vp);
            voiceLooping[vid] = true;
            totalQueuedByVoice[vid] = 0u;
          }
          dxca::dsp::RtCommand ve{};
          ve.op = dxca::dsp::RtOp::VoiceSetEfx;
          ve.voiceId = vid;
          ve.sequenceId = seq++;
          ve.voiceEfx.directFilterId = rng.range(0u, 5u);
          ve.voiceEfx.auxSlotId[0] = rng.range(1u, 5u);
          ve.voiceEfx.auxFilterId[0] = rng.range(0u, 5u);
          ve.voiceEfx.direction[2] = -1.0f;
          ve.voiceEfx.coneInnerCos = 0.9f;
          ve.voiceEfx.coneOuterCos = 0.2f;
          ve.voiceEfx.coneOuterGain = 0.4f;
          ve.voiceEfx.coneOuterGainHf = 0.6f;
          ve.voiceEfx.airAbsorptionFactor = 1.5f;
          ve.voiceEfx.roomRolloffFactor = 0.5f;
          ve.voiceEfx.updateMask = DXCA_VEFX_DIRECT_FILTER | DXCA_VEFX_AUX_SEND |
                                   DXCA_VEFX_CONE | DXCA_VEFX_DIRECTION | DXCA_VEFX_AIR_ROOM;
          mixer->tryPushCommand(ve);

          dxca::dsp::RtCommand pl{};
          pl.op = dxca::dsp::RtOp::VoicePlay;
          pl.voiceId = vid;
          pl.sequenceId = seq++;
          mixer->tryPushCommand(pl);
          hits.hit("efx_reverb_active");
          trace.record(step, "voice_setup_play", vid);
          break;
        }
        case 5u: {
          const uint32_t vid = rng.range(1u, 17u);
          const uint32_t mode = rng.range(0u, 4u);
          dxca::dsp::RtCommand cmd{};
          cmd.voiceId = vid;
          cmd.sequenceId = seq++;
          if (mode == 0u) {
            cmd.op = dxca::dsp::RtOp::VoicePause;
          } else if (mode == 1u) {
            cmd.op = dxca::dsp::RtOp::VoiceStop;
          } else if (mode == 2u) {
            cmd.op = dxca::dsp::RtOp::VoiceRewind;
          } else {
            cmd.op = dxca::dsp::RtOp::VoiceSeek;
            cmd.argU64 = rng.range(0u, 400u);
          }
          mixer->tryPushCommand(cmd);
          break;
        }
        case 6u: {
          const uint32_t nextRate = sampleRates[rng.range(0u, 4u)];
          if (nextRate != outRate) {
            outRate = nextRate;
            hits.hit("sample_rate_switch");
          }
          break;
        }
        default: {
          const uint64_t epochBefore = mixer->completedRenderEpoch();
          gRtViolations.store(0u, std::memory_order_relaxed);
          {
            dxca::rt::ScopedRtScope rtScope;
            mixer->renderBlock(outStereo.data(), kBlockFrames, outRate, cursorTable.data(),
                               kCursorSlots);
          }
          if (gRtViolations.load(std::memory_order_acquire) != 0u) {
            trace.dumpFailure(kSeed, c, step, "RT allocation inside MixerRt::renderBlock");
            return 1;
          }
          for (float s : outStereo) {
            if (!std::isfinite(s) || std::fabs(s) > 1.05f) {
              trace.dumpFailure(kSeed, c, step, "non-finite or out-of-range sample in renderBlock");
              return 1;
            }
          }
          if (mixer->completedRenderEpoch() != epochBefore + 1u) {
            trace.dumpFailure(kSeed, c, step, "renderEpoch failed to increment monotonically");
            return 1;
          }
          for (uint32_t vid = 1u; vid <= 16u; ++vid) {
            if (voiceLooping[vid] && cursorTable[vid].playByteOffset > 0u) {
              hits.hit("static_loop_wrap");
            }
          }
          trace.record(step, "render", outRate);
          break;
        }
      }
    }

    // Deterministic streaming queue drain + EAXREVERB tail decay check on every 16th case.
    if ((c % 16u) == 0u) {
      mixer->reset();
      std::array<DxcaSharedCursorSlot, kCursorSlots> dc{};
      uint32_t dseq = 1u;
      auto slab = std::make_unique<DecodedSlab>();
      if (!makeDecodedSlab(DXCA_FMT_MONO16, 48000u, false, slab.get())) {
        return 1;
      }
      dxca::dsp::RtCommand bc{};
      bc.op = dxca::dsp::RtOp::BindBuffer;
      bc.argU32 = 1u;
      bc.sequenceId = dseq++;
      bc.bufferView = slab->view;
      mixer->tryPushCommand(bc);
      ownedSlabs.push_back(std::move(slab));

      dxca::dsp::RtCommand ec{};
      ec.op = dxca::dsp::RtOp::SetEfxEffect;
      ec.sequenceId = dseq++;
      ec.efxEffect.effectId = 1u;
      ec.efxEffect.effectType = DXCA_EFX_EFFECT_EAXREVERB;
      ec.efxEffect.density = 1.0f;
      ec.efxEffect.diffusion = 1.0f;
      ec.efxEffect.gain = 0.5f;
      ec.efxEffect.gainHf = 0.8f;
      ec.efxEffect.gainLf = 1.0f;
      ec.efxEffect.decayTime = 0.6f;
      ec.efxEffect.decayHfRatio = 0.8f;
      ec.efxEffect.reflectionsGain = 0.2f;
      ec.efxEffect.reflectionsDelay = 0.005f;
      ec.efxEffect.lateReverbGain = 1.2f;
      ec.efxEffect.lateReverbDelay = 0.01f;
      ec.efxEffect.airAbsorptionGainHf = 0.994f;
      mixer->tryPushCommand(ec);

      dxca::dsp::RtCommand sc{};
      sc.op = dxca::dsp::RtOp::SetEfxSlot;
      sc.sequenceId = dseq++;
      sc.efxSlot = {1u, 1u, 1.0f, 1u};
      mixer->tryPushCommand(sc);

      dxca::dsp::RtCommand vc{};
      vc.op = dxca::dsp::RtOp::VoiceCreate;
      vc.voiceId = 1u;
      vc.sequenceId = dseq++;
      mixer->tryPushCommand(vc);

      dxca::dsp::RtCommand ve{};
      ve.op = dxca::dsp::RtOp::VoiceSetEfx;
      ve.voiceId = 1u;
      ve.sequenceId = dseq++;
      ve.voiceEfx.auxSlotId[0] = 1u;
      ve.voiceEfx.updateMask = DXCA_VEFX_AUX_SEND;
      mixer->tryPushCommand(ve);

      for (uint32_t q = 1u; q <= 2u; ++q) {
        dxca::dsp::RtCommand qc{};
        qc.op = dxca::dsp::RtOp::VoiceQueueBuffer;
        qc.voiceId = 1u;
        qc.sequenceId = dseq++;
        qc.argU32 = 1u;
        qc.argSeq = q;
        mixer->tryPushCommand(qc);
      }
      dxca::dsp::RtCommand pc{};
      pc.op = dxca::dsp::RtOp::VoicePlay;
      pc.voiceId = 1u;
      pc.sequenceId = dseq++;
      mixer->tryPushCommand(pc);

      std::vector<float> buf(kBlockFrames * 2u, 0.0f);
      double activeRms = 0.0;
      for (int blk = 0; blk < 12; ++blk) {
        dxca::rt::ScopedRtScope rtScope;
        mixer->renderBlock(buf.data(), kBlockFrames, 48000u, dc.data(), kCursorSlots);
        activeRms = std::max(activeRms, computeRms(buf));
        if (dc[1].buffersProcessed > 2u) {
          std::fprintf(stderr, "mixer_efx_prop_spec failure: buffersProcessed exceeded queued count\n");
          return 1;
        }
      }
      if (dc[1].buffersProcessed == 2u && dc[1].voiceState == DXCA_VOICE_STOPPED) {
        hits.hit("queue_drain_stop");
      }

      // Render 64 blocks of pure reverb decay tail and confirm finite decay.
      double tailRms = 0.0;
      for (int blk = 0; blk < 64; ++blk) {
        dxca::rt::ScopedRtScope rtScope;
        mixer->renderBlock(buf.data(), kBlockFrames, 48000u, dc.data(), kCursorSlots);
        for (float s : buf) {
          if (!std::isfinite(s) || std::fabs(s) > 1.05f) {
            std::fprintf(stderr, "mixer_efx_prop_spec failure: FDN tail diverged\n");
            return 1;
          }
        }
        if (blk == 63) {
          tailRms = computeRms(buf);
        }
      }
      if (activeRms > 0.05 && tailRms < activeRms * 0.25) {
        hits.hit("reverb_tail_decay");
      }
    }
  }

  if (!hits.requireAll({"efx_reverb_active", "efx_filter_biquad", "adversarial_efx_params",
                        "nan_pcm_sanitized", "queue_drain_stop", "static_loop_wrap",
                        "doppler_extreme", "sample_rate_switch", "effect_slot_rebind",
                        "reverb_tail_decay"})) {
    return 1;
  }

  std::printf(
      "[mixer-efx-prop] PASS advEfx=%llu biquad=%llu queueDrain=%llu loopWrap=%llu "
      "doppler=%llu rateSwitch=%llu tailDecay=%llu\n",
      static_cast<unsigned long long>(hits.count("adversarial_efx_params")),
      static_cast<unsigned long long>(hits.count("efx_filter_biquad")),
      static_cast<unsigned long long>(hits.count("queue_drain_stop")),
      static_cast<unsigned long long>(hits.count("static_loop_wrap")),
      static_cast<unsigned long long>(hits.count("doppler_extreme")),
      static_cast<unsigned long long>(hits.count("sample_rate_switch")),
      static_cast<unsigned long long>(hits.count("reverb_tail_decay")));
  return 0;
}
