// SPDX-License-Identifier: LGPL-2.1-or-later
#include "asio/asio_core.hpp"
#include "avrt/avrt_policy.hpp"
#include "dxca/coreaudio/coremidi_input.hpp"
#include "dxca/dsp/mixer_rt.hpp"
#include "dxca/rt_guard.hpp"
#include "dxca/runtime/audio_session.hpp"
#include "pbt_harness.hpp"
#include "wasapi/wasapi_math.hpp"
#include "xaudio2/xaudio2_math.hpp"

#include <time.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr double kPeriodNs = 5333333.333;
constexpr uint32_t kBlockFrames = 256u;
constexpr uint32_t kSampleRate = 48000u;

std::atomic<uint32_t> gRtViolations{0u};

void onRtViolation(std::size_t) {
  gRtViolations.fetch_add(1u, std::memory_order_relaxed);
}

struct LatencyStats {
  std::string lane;
  uint64_t samples = 0u;
  double meanNs = 0.0;
  uint64_t p50Ns = 0u;
  uint64_t p95Ns = 0u;
  uint64_t p99Ns = 0u;
  uint64_t maxNs = 0u;
  uint32_t worstCase = 0u;
  uint32_t worstStep = 0u;
};

struct SampleRecord {
  uint64_t ns = 0u;
  uint32_t caseIdx = 0u;
  uint32_t stepIdx = 0u;
};

LatencyStats summarize(const std::string& lane, const std::vector<SampleRecord>& records) {
  LatencyStats st{};
  st.lane = lane;
  st.samples = records.size();
  if (records.empty()) {
    return st;
  }
  std::vector<uint64_t> sorted;
  sorted.reserve(records.size());
  double sum = 0.0;
  uint64_t worstNs = 0u;
  uint32_t worstCase = 0u;
  uint32_t worstStep = 0u;
  for (const auto& rec : records) {
    sorted.push_back(rec.ns);
    sum += static_cast<double>(rec.ns);
    if (rec.ns >= worstNs) {
      worstNs = rec.ns;
      worstCase = rec.caseIdx;
      worstStep = rec.stepIdx;
    }
  }
  std::sort(sorted.begin(), sorted.end());
  const size_t n = sorted.size();
  st.meanNs = sum / static_cast<double>(n);
  st.p50Ns = sorted[n / 2u];
  st.p95Ns = sorted[(n * 95u) / 100u];
  st.p99Ns = sorted[(n * 99u) / 100u];
  st.maxNs = sorted.back();
  st.worstCase = worstCase;
  st.worstStep = worstStep;
  return st;
}

template <class Fn>
uint64_t measureNs(Fn&& fn) {
  const uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
  fn();
  const uint64_t t1 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
  return t1 - t0;
}

struct FuzzSlab {
  std::vector<float> samples;
  dxca::dsp::RtBufferView view{};
};

bool buildFuzzSlab(uint32_t fmt, bool injectDenormals, FuzzSlab* out) {
  constexpr uint32_t kFrames = 512u;
  uint32_t ch = 1u;
  uint32_t bps = 2u;
  bool isFloat = false;
  switch (fmt) {
    case DXCA_FMT_MONO16:
      ch = 1u;
      bps = 2u;
      break;
    case DXCA_FMT_STEREO16:
      ch = 2u;
      bps = 2u;
      break;
    case DXCA_FMT_MONO_F32:
      ch = 1u;
      bps = 4u;
      isFloat = true;
      break;
    case DXCA_FMT_STEREO_F32:
      ch = 2u;
      bps = 4u;
      isFloat = true;
      break;
    default:
      return false;
  }

  std::vector<uint8_t> raw(kFrames * ch * bps, 0u);
  for (uint32_t f = 0u; f < kFrames; ++f) {
    const double s =
        std::sin(2.0 * 3.14159265358979323846 * 440.0 * static_cast<double>(f) / kSampleRate) * 0.2;
    for (uint32_t c = 0u; c < ch; ++c) {
      const size_t off = (static_cast<size_t>(f) * ch + c) * bps;
      if (isFloat) {
        float fv = static_cast<float>(s);
        if (injectDenormals && (f % 17u == 0u)) {
          fv = 1.0e-38f;
        }
        std::memcpy(&raw[off], &fv, sizeof(fv));
      } else {
        const int16_t iv = static_cast<int16_t>(s * 20000.0);
        raw[off + 0u] = static_cast<uint8_t>(iv & 0xff);
        raw[off + 1u] = static_cast<uint8_t>((iv >> 8) & 0xff);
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
  out->view.interleavedSamples = out->samples.data();
  out->view.frameCount = outFrames;
  out->view.channels = outCh;
  out->view.sampleRate = kSampleRate;
  out->view.byteSize = static_cast<uint32_t>(raw.size());
  out->view.bytesPerFrame = outBpf;
  out->view.valid = 1u;
  return true;
}

bool runDspEfxFuzzLane(uint64_t seed,
                       uint32_t cases,
                       uint32_t steps,
                       dxca::test::ScenarioHits& hits,
                       LatencyStats& outStats) {
  static constexpr std::array<uint32_t, 8> kEfxTypes{
      DXCA_EFX_EFFECT_EAXREVERB, DXCA_EFX_EFFECT_REVERB,    DXCA_EFX_EFFECT_ECHO,
      DXCA_EFX_EFFECT_CHORUS,    DXCA_EFX_EFFECT_FLANGER,   DXCA_EFX_EFFECT_DISTORTION,
      DXCA_EFX_EFFECT_EQUALIZER, DXCA_EFX_EFFECT_COMPRESSOR,
  };
  static constexpr std::array<uint32_t, 4> kFilterTypes{
      DXCA_EFX_FILTER_LOWPASS,
      DXCA_EFX_FILTER_HIGHPASS,
      DXCA_EFX_FILTER_BANDPASS,
      DXCA_EFX_FILTER_NULL,
  };

  dxca::test::SplitMix64 rng(seed ^ 0x1111ull);
  auto mixer = std::make_unique<dxca::dsp::MixerRt>();
  mixer->reset();
  std::array<DxcaSharedCursorSlot, dxca::dsp::kMaxVoices> cursors{};

  std::array<FuzzSlab, 4> slabs{};
  if (!buildFuzzSlab(DXCA_FMT_MONO16, false, &slabs[0]) ||
      !buildFuzzSlab(DXCA_FMT_STEREO16, false, &slabs[1]) ||
      !buildFuzzSlab(DXCA_FMT_MONO_F32, true, &slabs[2]) ||
      !buildFuzzSlab(DXCA_FMT_STEREO_F32, true, &slabs[3])) {
    return false;
  }

  for (uint32_t b = 0u; b < 4u; ++b) {
    dxca::dsp::RtCommand cmd{};
    cmd.op = dxca::dsp::RtOp::BindBuffer;
    cmd.argU32 = b + 1u;
    cmd.bufferView = slabs[b].view;
    mixer->tryPushCommand(cmd);
  }

  dxca::dsp::RtCommand initCmd{};
  initCmd.op = dxca::dsp::RtOp::SetEfxEffect;
  initCmd.efxEffect.effectId = 1u;
  initCmd.efxEffect.effectType = DXCA_EFX_EFFECT_EAXREVERB;
  initCmd.efxEffect.density = 1.0f;
  initCmd.efxEffect.diffusion = 0.9f;
  initCmd.efxEffect.gain = 0.35f;
  initCmd.efxEffect.gainHf = 0.85f;
  initCmd.efxEffect.gainLf = 1.0f;
  initCmd.efxEffect.decayTime = 1.4f;
  initCmd.efxEffect.decayHfRatio = 0.8f;
  initCmd.efxEffect.lateReverbGain = 1.1f;
  initCmd.efxEffect.lateReverbDelay = 0.01f;
  mixer->tryPushCommand(initCmd);

  initCmd = {};
  initCmd.op = dxca::dsp::RtOp::SetEfxFilter;
  initCmd.efxFilter.filterId = 1u;
  initCmd.efxFilter.filterType = DXCA_EFX_FILTER_LOWPASS;
  initCmd.efxFilter.gain = 1.0f;
  initCmd.efxFilter.gainHf = 0.7f;
  initCmd.efxFilter.gainLf = 1.0f;
  mixer->tryPushCommand(initCmd);

  initCmd = {};
  initCmd.op = dxca::dsp::RtOp::SetEfxSlot;
  initCmd.efxSlot.slotId = 1u;
  initCmd.efxSlot.effectId = 1u;
  initCmd.efxSlot.gain = 1.0f;
  initCmd.efxSlot.auxSendAuto = 1u;
  mixer->tryPushCommand(initCmd);

  constexpr uint32_t kActiveVoices = 64u;
  for (uint32_t v = 1u; v <= kActiveVoices; ++v) {
    dxca::dsp::RtCommand vc{};
    vc.op = dxca::dsp::RtOp::VoiceCreate;
    vc.voiceId = v;
    vc.sequenceId = v;
    mixer->tryPushCommand(vc);

    dxca::dsp::RtCommand vp{};
    vp.op = dxca::dsp::RtOp::VoiceSetParams;
    vp.voiceId = v;
    vp.voiceParams.gain = 0.35f;
    vp.voiceParams.pitch = 0.9f + 0.25f * static_cast<float>(v % 7u) / 6.0f;
    vp.voiceParams.minGain = 0.0f;
    vp.voiceParams.maxGain = 1.0f;
    vp.voiceParams.refDist = 1.0f;
    vp.voiceParams.maxDist = 80.0f;
    vp.voiceParams.rolloff = 1.0f;
    vp.voiceParams.pos[0] = 2.5f * std::cos(static_cast<float>(v));
    vp.voiceParams.pos[2] = 2.5f * std::sin(static_cast<float>(v));
    vp.voiceParams.vel[0] = 1.0f;
    vp.voiceParams.looping = 1u;
    vp.voiceParams.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_MIN_GAIN |
                               DXCA_VPARAM_MAX_GAIN | DXCA_VPARAM_REF_DIST |
                               DXCA_VPARAM_MAX_DIST | DXCA_VPARAM_ROLLOFF |
                               DXCA_VPARAM_POSITION | DXCA_VPARAM_VELOCITY | DXCA_VPARAM_LOOPING;
    mixer->tryPushCommand(vp);

    dxca::dsp::RtCommand ve{};
    ve.op = dxca::dsp::RtOp::VoiceSetEfx;
    ve.voiceId = v;
    ve.voiceEfx.auxSlotId[0] = 1u;
    ve.voiceEfx.auxFilterId[0] = (v % 3u == 0u) ? 1u : 0u;
    ve.voiceEfx.updateMask = DXCA_VEFX_AUX_SEND;
    mixer->tryPushCommand(ve);

    dxca::dsp::RtCommand vb{};
    vb.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
    vb.voiceId = v;
    vb.argU32 = (v % 4u) + 1u;
    mixer->tryPushCommand(vb);

    dxca::dsp::RtCommand pl{};
    pl.op = dxca::dsp::RtOp::VoicePlay;
    pl.voiceId = v;
    mixer->tryPushCommand(pl);
  }

  std::vector<float> out(kBlockFrames * 2u, 0.0f);
  for (uint32_t w = 0u; w < 16u; ++w) {
    mixer->renderBlock(out.data(), kBlockFrames, kSampleRate, cursors.data(),
                       static_cast<uint32_t>(cursors.size()));
  }

  std::vector<SampleRecord> records;
  records.reserve(static_cast<size_t>(cases) * steps);
  uint64_t prevEpoch = mixer->completedRenderEpoch();
  uint32_t cmdSeq = 1000u;

  for (uint32_t c = 0u; c < cases; ++c) {
    for (uint32_t s = 0u; s < steps; ++s) {
      const uint32_t vid = 1u + rng.range(0u, kActiveVoices);
      const uint32_t action = rng.range(0u, 4u);
      if (action == 0u) {
        dxca::dsp::RtCommand vp{};
        vp.op = dxca::dsp::RtOp::VoiceSetParams;
        vp.voiceId = vid;
        vp.sequenceId = ++cmdSeq;
        vp.voiceParams.gain = 0.1f + 0.6f * static_cast<float>(rng.range(0u, 100u)) / 100.0f;
        vp.voiceParams.pitch = 0.5f + 1.5f * static_cast<float>(rng.range(0u, 100u)) / 100.0f;
        vp.voiceParams.pos[0] = static_cast<float>(static_cast<int32_t>(rng.range(0u, 40u)) - 20);
        vp.voiceParams.pos[2] = static_cast<float>(static_cast<int32_t>(rng.range(0u, 40u)) - 20);
        vp.voiceParams.vel[0] = static_cast<float>(static_cast<int32_t>(rng.range(0u, 20u)) - 10);
        vp.voiceParams.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH |
                                   DXCA_VPARAM_POSITION | DXCA_VPARAM_VELOCITY;
        mixer->tryPushCommand(vp);
        hits.hit("dsp_voice_churn");
      } else if (action == 1u) {
        const uint32_t efxType = kEfxTypes[rng.range(0u, static_cast<uint32_t>(kEfxTypes.size()))];
        dxca::dsp::RtCommand eff{};
        eff.op = dxca::dsp::RtOp::SetEfxEffect;
        eff.sequenceId = ++cmdSeq;
        eff.efxEffect.effectId = 1u;
        eff.efxEffect.effectType = efxType;
        eff.efxEffect.density = 0.8f;
        eff.efxEffect.diffusion = 0.85f;
        eff.efxEffect.gain = 0.35f;
        eff.efxEffect.gainHf = 0.8f;
        eff.efxEffect.gainLf = 0.9f;
        eff.efxEffect.decayTime = 1.2f;
        eff.efxEffect.decayHfRatio = 0.8f;
        eff.efxEffect.lateReverbGain = 0.9f;
        eff.efxEffect.lateReverbDelay = 0.01f;
        mixer->tryPushCommand(eff);
        if (efxType == DXCA_EFX_EFFECT_EAXREVERB || efxType == DXCA_EFX_EFFECT_REVERB) {
          hits.hit("dsp_efx_reverb");
        } else {
          hits.hit("dsp_efx_mod_eq");
        }
      } else if (action == 2u) {
        dxca::dsp::RtCommand flt{};
        flt.op = dxca::dsp::RtOp::SetEfxFilter;
        flt.sequenceId = ++cmdSeq;
        flt.efxFilter.filterId = 1u;
        flt.efxFilter.filterType =
            kFilterTypes[rng.range(0u, static_cast<uint32_t>(kFilterTypes.size()))];
        flt.efxFilter.gain = 0.95f;
        flt.efxFilter.gainHf = 0.5f + 0.5f * static_cast<float>(rng.range(0u, 100u)) / 100.0f;
        flt.efxFilter.gainLf = 0.5f + 0.5f * static_cast<float>(rng.range(0u, 100u)) / 100.0f;
        mixer->tryPushCommand(flt);
        hits.hit("dsp_filter_switch");
      } else {
        dxca::dsp::RtCommand vc{};
        vc.voiceId = vid;
        vc.sequenceId = ++cmdSeq;
        if (rng.coin(1u, 3u)) {
          vc.op = dxca::dsp::RtOp::VoiceSeek;
          vc.argU32 = rng.range(0u, 400u);
        } else if (rng.coin(1u, 2u)) {
          vc.op = dxca::dsp::RtOp::VoiceStop;
        } else {
          vc.op = dxca::dsp::RtOp::VoicePlay;
        }
        mixer->tryPushCommand(vc);
        if (vc.op == dxca::dsp::RtOp::VoiceStop) {
          dxca::dsp::RtCommand pl{};
          pl.op = dxca::dsp::RtOp::VoicePlay;
          pl.voiceId = vid;
          pl.sequenceId = ++cmdSeq;
          mixer->tryPushCommand(pl);
        }
        hits.hit("dsp_voice_churn");
      }

      const uint64_t violBefore = gRtViolations.load(std::memory_order_acquire);
      const uint64_t dt = measureNs([&]() {
        dxca::rt::ScopedRtScope rtScope;
        mixer->renderBlock(out.data(), kBlockFrames, kSampleRate, cursors.data(),
                           static_cast<uint32_t>(cursors.size()));
      });
      if (gRtViolations.load(std::memory_order_acquire) != violBefore) {
        std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(dsp-efx-fuzz): RT alloc violation at c=%u s=%u\n",
                     c, s);
        return false;
      }
      const uint64_t curEpoch = mixer->completedRenderEpoch();
      if (curEpoch <= prevEpoch) {
        std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(dsp-efx-fuzz): epoch stalled at c=%u s=%u\n",
                     c, s);
        return false;
      }
      prevEpoch = curEpoch;
      for (float sample : out) {
        if (!std::isfinite(sample) || std::fabs(sample) > 1.05f) {
          std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(dsp-efx-fuzz): bad sample %.6f at c=%u s=%u\n",
                       sample, c, s);
          return false;
        }
      }
      records.push_back(SampleRecord{dt, c, s});
    }
  }

  if (mixer->underrunCount() != 0u) {
    std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(dsp-efx-fuzz): underruns=%llu\n",
                 static_cast<unsigned long long>(mixer->underrunCount()));
    return false;
  }
  outStats = summarize("dsp-efx-fuzz", records);
  return true;
}

bool runSessionRingChurnLane(uint64_t seed,
                             uint32_t cases,
                             uint32_t steps,
                             dxca::test::ScenarioHits& hits,
                             LatencyStats& outRenderStats,
                             LatencyStats& outDrainStats) {
  constexpr uint32_t kRingCap = 1024u;
  constexpr uint32_t kPoolBytes = 64u * 1024u;
  constexpr uint32_t kCursors = 8u;

  std::vector<uint8_t> pool(kPoolBytes, 0u);
  for (uint32_t i = 0u; i < kPoolBytes / sizeof(int16_t); ++i) {
    const int16_t sample = static_cast<int16_t>(
        std::sin(2.0 * 3.14159265358979323846 * 440.0 * static_cast<double>(i) / kSampleRate) *
        8000.0);
    pool[i * 2u] = static_cast<uint8_t>(sample & 0xff);
    pool[i * 2u + 1u] = static_cast<uint8_t>((sample >> 8) & 0xff);
  }

  dxca::test::SplitMix64 rng(seed ^ 0x2222ull);
  std::vector<SampleRecord> renderRecords;
  std::vector<SampleRecord> drainRecords;
  renderRecords.reserve(static_cast<size_t>(cases) * steps);
  drainRecords.reserve(static_cast<size_t>(cases) * steps);
  std::vector<float> stereo(kBlockFrames * 2u, 0.0f);

  for (uint32_t c = 0u; c < cases; ++c) {
    std::vector<uint8_t> ringMem(sizeof(DxcaSharedControlRingHeader) + kRingCap, 0u);
    std::vector<DxcaSharedCursorSlot> cursors(kCursors);
    auto* hdr = reinterpret_cast<DxcaSharedControlRingHeader*>(ringMem.data());
    hdr->magic = DXCA_CONTROL_RING_MAGIC;
    hdr->abiVersion = DXCA_ABI_VERSION;
    hdr->capacityBytes = kRingCap;
    uint8_t* ringData = reinterpret_cast<uint8_t*>(hdr + 1);

    DxcaSessionCreateDesc desc{};
    desc.config.abiVersion = DXCA_ABI_VERSION;
    desc.config.periodFrames = kBlockFrames;
    desc.config.sampleRate = kSampleRate;
    desc.config.maxVoices = 16u;
    desc.config.eaxEnabled = 1u;
    desc.config.asyncSubmitEnabled = 1u;
    desc.controlRingBytes = static_cast<uint32_t>(ringMem.size());
    desc.pcmPoolBytes = static_cast<uint32_t>(pool.size());
    desc.cursorSlotCount = kCursors;

    auto session = dxca::runtime::AudioSession::createSteppable(
        desc, ringMem.data(), pool.data(), cursors.data(), nullptr);
    if (!session) {
      return false;
    }

    uint32_t seq = 1u;
    auto pushPkt = [&](uint16_t op, uint32_t vid, const void* payload, uint32_t bytes) {
      const uint32_t mask = kRingCap - 1u;
      const uint32_t total = static_cast<uint32_t>(sizeof(DxcaControlPacketHeader)) + bytes;
      uint64_t w = __atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED);
      uint64_t r = __atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE);
      if ((kRingCap - static_cast<uint32_t>(w - r)) < total + 64u) {
        session->stepControlOnce();
        w = __atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED);
        r = __atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE);
      }
      const uint32_t contig = kRingCap - static_cast<uint32_t>(w & mask);
      if (contig < total) {
        hits.hit("session_ring_wrap");
        if (contig >= sizeof(DxcaControlPacketHeader)) {
          DxcaControlPacketHeader nop{};
          nop.opcode = DXCA_CMD_NOP;
          nop.payloadBytes = contig - static_cast<uint32_t>(sizeof(DxcaControlPacketHeader));
          std::memcpy(&ringData[w & mask], &nop, sizeof(nop));
        }
        w += contig;
      }
      DxcaControlPacketHeader pkt{};
      pkt.opcode = op;
      pkt.payloadBytes = bytes;
      pkt.voiceId = vid;
      pkt.sequenceId = seq++;
      std::memcpy(&ringData[w & mask], &pkt, sizeof(pkt));
      if (payload && bytes > 0u) {
        std::memcpy(&ringData[(w + sizeof(pkt)) & mask], payload, bytes);
      }
      __atomic_store_n(&hdr->writeOffset, w + total, __ATOMIC_RELEASE);
      if (__atomic_load_n(&hdr->doorbellState, __ATOMIC_SEQ_CST) != DXCA_DOORBELL_AWAKE) {
        session->wakeControlFromSleep();
        hits.hit("session_sleep_wake");
      }
    };

    for (uint32_t vid = 1u; vid <= 4u; ++vid) {
      pushPkt(DXCA_CMD_VOICE_CREATE, vid, nullptr, 0u);
    }
    session->stepControlOnce();

    for (uint32_t s = 0u; s < steps; ++s) {
      const uint32_t vid = 1u + rng.range(0u, 4u);
      const uint32_t bufId = 1u + rng.range(0u, 4u);
      const uint32_t op = rng.range(0u, 5u);
      if (op == 0u) {
        DxcaCmdBufferDataPayload bp{};
        bp.bufferId = bufId;
        bp.format = DXCA_FMT_MONO16;
        bp.sampleRate = kSampleRate;
        bp.poolOffset = (bufId - 1u) * 4096u;
        bp.byteLength = 4096u;
        pushPkt(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp));
        DxcaCmdVoiceBufferPayload vb{bufId, 0u};
        pushPkt(DXCA_CMD_VOICE_QUEUE_BUFFER, vid, &vb, sizeof(vb));
        pushPkt(DXCA_CMD_VOICE_PLAY, vid, nullptr, 0u);
      } else if (op == 1u) {
        DxcaCmdBufferDeletePayload del{bufId, 0u};
        pushPkt(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del));
      } else if (op == 2u) {
        DxcaCmdVoiceParamsPayload vp{};
        vp.gain = 0.45f;
        vp.pitch = 0.9f + 0.2f * static_cast<float>(rng.range(0u, 10u)) / 10.0f;
        vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH;
        pushPkt(DXCA_CMD_VOICE_SET_PARAMS, vid, &vp, sizeof(vp));
      } else if (op == 3u) {
        DxcaCmdEfxEffectPayload eff{};
        eff.effectId = 1u;
        eff.effectType = DXCA_EFX_EFFECT_REVERB;
        eff.density = 0.9f;
        eff.diffusion = 0.8f;
        eff.gain = 0.3f;
        eff.decayTime = 1.2f;
        pushPkt(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff));
        hits.hit("session_efx_update");
      } else {
        pushPkt(DXCA_CMD_VOICE_STOP, vid, nullptr, 0u);
        pushPkt(DXCA_CMD_VOICE_REWIND, vid, nullptr, 0u);
      }

      const uint64_t drainDt = measureNs([&]() { session->stepControlOnce(); });
      drainRecords.push_back(SampleRecord{drainDt, c, s});

      if (rng.coin(1u, 3u)) {
        (void)session->tryEnterControlSleep(nullptr, nullptr);
      }

      const uint64_t violBefore = gRtViolations.load(std::memory_order_acquire);
      const uint64_t renderDt = measureNs([&]() {
        dxca::rt::ScopedRtScope rtScope;
        session->stepRenderBlock(stereo.data(), kBlockFrames, kSampleRate);
      });
      if (gRtViolations.load(std::memory_order_acquire) != violBefore) {
        std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(session-ring-churn): RT alloc violation at c=%u s=%u\n",
                     c, s);
        return false;
      }
      for (float sample : stereo) {
        if (!std::isfinite(sample) || std::fabs(sample) > 1.05f) {
          std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(session-ring-churn): bad sample at c=%u s=%u\n",
                       c, s);
          return false;
        }
      }
      renderRecords.push_back(SampleRecord{renderDt, c, s});
    }

    session->stepControlOnce();
    {
      dxca::rt::ScopedRtScope rtScope;
      session->stepRenderBlock(stereo.data(), kBlockFrames, kSampleRate);
      session->stepRenderBlock(stereo.data(), kBlockFrames, kSampleRate);
    }
    session->stepControlOnce();
    if (session->reclaimedSlabCount() > 0u) {
      hits.hit("session_slab_reclaim");
    }
    if (session->droppedPacketCount() != 0u || session->pendingRetiredSlabCount() != 0u) {
      std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(session-ring-churn): dropped=%llu leaked=%zu at c=%u\n",
                   static_cast<unsigned long long>(session->droppedPacketCount()),
                   session->pendingRetiredSlabCount(), c);
      return false;
    }
  }

  outRenderStats = summarize("session-ring-render", renderRecords);
  outDrainStats = summarize("session-control-drain", drainRecords);
  return true;
}

bool runAsioXa2CodecFuzzLane(uint64_t seed,
                             uint32_t cases,
                             uint32_t steps,
                             dxca::test::ScenarioHits& hits,
                             LatencyStats& outStats) {
  dxca::test::SplitMix64 rng(seed ^ 0x3333ull);
  std::vector<SampleRecord> records;
  records.reserve(static_cast<size_t>(cases) * steps);

  std::array<int32_t, kBlockFrames> ch0{};
  std::array<int32_t, kBlockFrames> ch1{};
  std::array<float, kBlockFrames * 2u> inter{};
  std::array<int32_t, kBlockFrames> dec0{};
  std::array<int32_t, kBlockFrames> dec1{};

  std::vector<uint8_t> msBuf(256u, 0u);
  std::vector<uint8_t> imaBuf(256u, 0u);
  std::vector<int16_t> outMs;
  std::vector<int16_t> outIma;

  for (uint32_t c = 0u; c < cases; ++c) {
    for (uint32_t s = 0u; s < steps; ++s) {
      const uint32_t mode = (c * steps + s) % 3u;
      if (mode == 0u) {
        for (uint32_t i = 0u; i < kBlockFrames; ++i) {
          ch0[i] = static_cast<int32_t>((rng.nextU64() & 0x7FFFFFFFull)) - 0x40000000;
          ch1[i] = static_cast<int32_t>((rng.nextU64() & 0x7FFFFFFFull)) - 0x40000000;
        }
        const uint64_t dt = measureNs([&]() {
          dxca::asio::interleaveOutputPlanarInt32ToFloat32(ch0.data(), ch1.data(), inter.data(),
                                                          kBlockFrames);
          dxca::asio::deinterleaveFloat32ToPlanarInt32(inter.data(), dec0.data(), dec1.data(),
                                                      kBlockFrames);
        });
        for (uint32_t i = 0u; i < kBlockFrames; ++i) {
          if (std::abs(static_cast<int64_t>(dec0[i]) - static_cast<int64_t>(ch0[i])) > 512) {
            std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(asio-codec): Int32LSB round-trip drift\n");
            return false;
          }
        }
        hits.hit("codec_asio_256f");
        records.push_back(SampleRecord{dt, c, s});
      } else if (mode == 1u) {
        for (size_t i = 0u; i < msBuf.size(); ++i) {
          msBuf[i] = static_cast<uint8_t>(rng.nextU64() & 0xFFu);
          imaBuf[i] = msBuf[i];
        }
        msBuf[0] = static_cast<uint8_t>(rng.range(0u, 7u));
        msBuf[1] = 0x20u;
        msBuf[2] = 0x01u;
        imaBuf[2] = static_cast<uint8_t>(rng.range(0u, 88u));
        imaBuf[3] = 0u;

        bool okMs = false;
        bool okIma = false;
        const uint64_t dt = measureNs([&]() {
          okMs = dxca::xaudio2::decodeMsAdpcmToS16(msBuf, {1u, 256u, 0u, {}}, outMs);
          okIma = dxca::xaudio2::decodeImaAdpcmToS16(imaBuf, {1u, 256u, 0u}, outIma);
        });
        if (!okMs || !okIma || outMs.empty() || outIma.empty()) {
          std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(adpcm): decode failed\n");
          return false;
        }
        hits.hit("codec_ms_adpcm");
        hits.hit("codec_ima_adpcm");
        records.push_back(SampleRecord{dt, c, s});
      } else {
        dxca::xaudio2::X3dHandleState x3d{};
        dxca::xaudio2::x3dAudioInit(0x3u, 343.5f, x3d);
        dxca::xaudio2::X3dListenerDesc lst{};
        dxca::xaudio2::X3dEmitterDesc em{};
        em.position = {static_cast<float>(static_cast<int32_t>(rng.range(0u, 100u)) - 50) * 0.5f,
                       0.0f,
                       static_cast<float>(static_cast<int32_t>(rng.range(0u, 100u)) - 50) * 0.5f};
        em.channelCount = 2u;
        std::array<float, 2> az{0.0f, 3.1415926f};
        em.channelAzimuths = az.data();
        std::array<float, 4> mtx{};
        std::array<float, 4> dly{};
        dxca::xaudio2::X3dSettingsOut x3dOut{};
        x3dOut.matrixCoefficients = mtx.data();
        x3dOut.delayTimes = dly.data();
        x3dOut.srcChannelCount = 2u;
        x3dOut.dstChannelCount = 2u;

        dxca::xaudio2::DxcaXAudio2FxReverbParams rev{};
        rev.decayTime = 0.5f + static_cast<float>(rng.range(0u, 100u)) * 0.05f;
        dxca::xaudio2::DxcaFxEqParams eq{};
        eq.gain0 = 0.5f + static_cast<float>(rng.range(0u, 200u)) * 0.01f;

        dxca::xaudio2::EfxReverbScalarParams rOut{};
        dxca::xaudio2::FxEffectEfxMapping eqOut{};
        const uint64_t dt = measureNs([&]() {
          dxca::xaudio2::x3dAudioCalculate(
              x3d, lst, em,
              dxca::xaudio2::kX3dCalculateMatrix | dxca::xaudio2::kX3dCalculateLpfDirect |
                  dxca::xaudio2::kX3dCalculateReverb | dxca::xaudio2::kX3dCalculateDoppler,
              x3dOut);
          rOut = dxca::xaudio2::reverbParamsToEfx(rev);
          eqOut = dxca::xaudio2::fxEqParamsToEfx(eq);
        });
        if (!std::isfinite(rOut.decayTime) || !std::isfinite(eqOut.effect.gainLf) ||
            !std::isfinite(mtx[0])) {
          std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(x3d/fx): non-finite output\n");
          return false;
        }
        hits.hit("codec_x3d_fx");
        records.push_back(SampleRecord{dt, c, s});
      }
    }
  }

  outStats = summarize("asio-xaudio2-codec-fuzz", records);
  return true;
}

bool runCoreMidiWasapiFuzzLane(uint64_t seed,
                               uint32_t cases,
                               uint32_t steps,
                               dxca::test::ScenarioHits& hits,
                               LatencyStats& outStats) {
  static constexpr std::array<const char*, 5> kTasks{
      "Pro Audio", "Audio", "Capture", "Games", "Unknown",
  };

  dxca::test::SplitMix64 rng(seed ^ 0x4444ull);
  std::vector<SampleRecord> records;
  records.reserve(static_cast<size_t>(cases) * steps);

  for (uint32_t c = 0u; c < cases; ++c) {
    dxca::coreaudio::CoreMidiInput midi;
    if (!midi.open(0u, true) || !midi.start()) {
      return false;
    }
    std::deque<uint32_t> shadowQ;

    dxca::wasapi::WasapiRingTracker tracker;
    const uint32_t bufFrames = 1024u;
    tracker.reset(bufFrames, 8u, kSampleRate);
    tracker.onStart(1u);
    uint64_t rawByteOff = 0u;
    uint64_t prevClockPos = 0u;

    for (uint32_t s = 0u; s < steps; ++s) {
      const uint32_t burst = 36u;
      const uint32_t polls = rng.range(1u, 10u);
      const uint32_t taskIdx = rng.range(0u, static_cast<uint32_t>(kTasks.size()));
      const uint32_t writeReq = rng.range(16u, 256u);

      bool okAvrt = true;
      const uint64_t dt = measureNs([&]() {
        for (uint32_t b = 0u; b < burst; ++b) {
          const uint32_t msg = 0x903C7Fu + ((s * 64u + b) & 0x7Fu);
          midi.injectTestEvent(msg, nullptr, 0u);
          if (shadowQ.size() >= 1024u) {
            shadowQ.pop_front();
            hits.hit("midi_burst_drop");
          }
          shadowQ.push_back(msg);
        }
        DxcaMidiInEvent ev{};
        for (uint32_t p = 0u; p < polls; ++p) {
          if (midi.pollEvent(&ev)) {
            if (shadowQ.empty() || ev.shortMsg != shadowQ.front()) {
              okAvrt = false;
            }
            if (!shadowQ.empty()) {
              shadowQ.pop_front();
            }
          }
        }

        const uint32_t avail = tracker.availableWriteFrames();
        if (avail > 0u) {
          tracker.onReleaseWrite(std::min(avail, writeReq));
        }
        rawByteOff += 128u * 8u;
        tracker.observeCursor(rawByteOff, 1u, true);
        hits.hit("wasapi_wrap_pad");

        dxca::avrt::AvrtTaskProfile prof{};
        if (dxca::avrt::lookupAvrtTask(kTasks[taskIdx], prof)) {
          dxca::avrt::AvrtTaskProfile adj{};
          okAvrt = okAvrt && dxca::avrt::resolveAvrtPriority(prof, 1, adj);
          hits.hit("avrt_lookup_resolve");
        }
      });

      const uint32_t pad = tracker.currentPaddingFrames();
      const uint32_t availAfter = tracker.availableWriteFrames();
      const uint64_t clk = tracker.clockPositionBytes();
      if (!okAvrt || pad > bufFrames || (pad + availAfter != bufFrames) || clk < prevClockPos) {
        std::fprintf(stderr, "[dxca-fuzz-bench] FAIL(coremidi-wasapi): invariant violated at c=%u s=%u\n",
                     c, s);
        return false;
      }
      prevClockPos = clk;
      records.push_back(SampleRecord{dt, c, s});
    }
    midi.close();
  }

  outStats = summarize("coremidi-wasapi-fuzz", records);
  return true;
}

void printLane(const LatencyStats& st) {
  const double pct = (st.meanNs / kPeriodNs) * 100.0;
  std::printf(
      "[dxca-fuzz-bench] lane=%-23s samples=%5llu mean=%8.0f ns (%5.2f%% of 5.33ms) "
      "p50=%7llu ns p95=%7llu ns p99=%7llu ns max=%7llu ns (worst c=%u s=%u)\n",
      st.lane.c_str(), static_cast<unsigned long long>(st.samples), st.meanNs, pct,
      static_cast<unsigned long long>(st.p50Ns), static_cast<unsigned long long>(st.p95Ns),
      static_cast<unsigned long long>(st.p99Ns), static_cast<unsigned long long>(st.maxNs),
      st.worstCase, st.worstStep);
}

}  // namespace

int main(int argc, char** argv) {
  uint64_t seed = 0x4458434146555A5Aull;
  uint32_t cases = 48u;
  uint32_t steps = 48u;
  bool jsonMode = false;

  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--json") == 0) {
      jsonMode = true;
    } else if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
      seed = std::strtoull(argv[++i], nullptr, 0);
    } else if (std::strcmp(argv[i], "--cases") == 0 && i + 1 < argc) {
      const long v = std::strtol(argv[++i], nullptr, 10);
      cases = static_cast<uint32_t>(std::clamp<long>(v, 1L, 4096L));
    } else if (std::strcmp(argv[i], "--steps") == 0 && i + 1 < argc) {
      const long v = std::strtol(argv[++i], nullptr, 10);
      steps = static_cast<uint32_t>(std::clamp<long>(v, 4L, 2048L));
    }
  }

  dxca::rt::setViolationHandler(&onRtViolation);
  dxca::test::ScenarioHits hits;

  LatencyStats dspStats{};
  LatencyStats renderStats{};
  LatencyStats drainStats{};
  LatencyStats codecStats{};
  LatencyStats midiWasapiStats{};

  if (!runDspEfxFuzzLane(seed, cases, steps, hits, dspStats) ||
      !runSessionRingChurnLane(seed, cases, steps, hits, renderStats, drainStats) ||
      !runAsioXa2CodecFuzzLane(seed, cases, steps, hits, codecStats) ||
      !runCoreMidiWasapiFuzzLane(seed, cases, steps, hits, midiWasapiStats)) {
    return 1;
  }

  if (!hits.requireAll({
          "dsp_efx_reverb",
          "dsp_efx_mod_eq",
          "dsp_filter_switch",
          "dsp_voice_churn",
          "session_ring_wrap",
          "session_slab_reclaim",
          "session_efx_update",
          "session_sleep_wake",
          "codec_asio_256f",
          "codec_ms_adpcm",
          "codec_ima_adpcm",
          "codec_x3d_fx",
          "midi_burst_drop",
          "wasapi_wrap_pad",
          "avrt_lookup_resolve",
      })) {
    return 1;
  }

  if (jsonMode) {
    std::printf(
        "{\"schema\":\"dxca.fuzz_bench.v1\",\"seed\":%llu,\"cases\":%u,\"steps\":%u,\"lanes\":[",
        static_cast<unsigned long long>(seed), cases, steps);
    const std::array<const LatencyStats*, 5> all{
        &dspStats, &renderStats, &drainStats, &codecStats, &midiWasapiStats,
    };
    for (size_t i = 0u; i < all.size(); ++i) {
      const auto* st = all[i];
      std::printf(
          "%s{\"lane\":\"%s\",\"samples\":%llu,\"mean_ns\":%.0f,\"p50_ns\":%llu,"
          "\"p95_ns\":%llu,\"p99_ns\":%llu,\"max_ns\":%llu,\"worst_case\":%u,\"worst_step\":%u}",
          (i > 0u) ? "," : "", st->lane.c_str(), static_cast<unsigned long long>(st->samples),
          st->meanNs, static_cast<unsigned long long>(st->p50Ns),
          static_cast<unsigned long long>(st->p95Ns), static_cast<unsigned long long>(st->p99Ns),
          static_cast<unsigned long long>(st->maxNs), st->worstCase, st->worstStep);
    }
    std::printf("]}\n");
  } else {
    printLane(dspStats);
    printLane(renderStats);
    printLane(drainStats);
    printLane(codecStats);
    printLane(midiWasapiStats);
  }

  if (dspStats.meanNs >= 800000.0 || dspStats.p99Ns >= 2500000u ||
      renderStats.meanNs >= 533000.0 || drainStats.meanNs >= 500000.0 ||
      codecStats.meanNs >= 100000.0 || midiWasapiStats.meanNs >= 150000.0) {
    std::fprintf(stderr, "[dxca-fuzz-bench] FAIL: latency gate exceeded\n");
    return 1;
  }
  return 0;
}
