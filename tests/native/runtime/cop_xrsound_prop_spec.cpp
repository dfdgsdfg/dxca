#include "dxca/runtime/audio_session.hpp"
#include "dxca/rt_guard.hpp"
#include "pbt_harness.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr uint64_t kSeed = 0x434F505852534E44ull;
constexpr uint32_t kNumTargets = 32u;
constexpr uint32_t kBufsPerTarget = 3u;
constexpr uint32_t kRingCap = 4096u;
constexpr uint32_t kPoolBytes = 512u * 1024u;
constexpr uint32_t kCursorSlots = 64u;
constexpr uint32_t kRenderFrames = 256u;
constexpr uint32_t kSampleRate = 48000u;

std::atomic<uint32_t> gRtViolations{0u};

void onRtViolation(std::size_t) {
  gRtViolations.fetch_add(1u, std::memory_order_relaxed);
}

struct ProducerCtx {
  DxcaSharedControlRingHeader* hdr = nullptr;
  uint8_t* data = nullptr;
  dxca::runtime::AudioSession* session = nullptr;
  uint32_t nextSeq = 1u;

  bool submit(uint16_t opcode,
              uint32_t voiceId,
              const void* payload,
              uint32_t payloadBytes,
              uint32_t* outSeq = nullptr) {
    const uint32_t mask = kRingCap - 1u;
    const uint32_t total = static_cast<uint32_t>(sizeof(DxcaControlPacketHeader)) + payloadBytes;
    for (int retry = 0; retry < 3; ++retry) {
      uint64_t w = __atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED);
      const uint64_t r = __atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE);
      const uint32_t used = static_cast<uint32_t>(w - r);
      const uint32_t contig = kRingCap - static_cast<uint32_t>(w & mask);
      const uint32_t need = (contig < total) ? (contig + total) : total;
      if ((kRingCap - used) >= need) {
        if (contig < total) {
          if (contig >= sizeof(DxcaControlPacketHeader)) {
            DxcaControlPacketHeader nop{};
            nop.opcode = DXCA_CMD_NOP;
            nop.payloadBytes = contig - static_cast<uint32_t>(sizeof(DxcaControlPacketHeader));
            std::memcpy(&data[w & mask], &nop, sizeof(nop));
          }
          w += contig;
        }
        const uint32_t seq = nextSeq++;
        DxcaControlPacketHeader pkt{};
        pkt.opcode = opcode;
        pkt.payloadBytes = payloadBytes;
        pkt.voiceId = voiceId;
        pkt.sequenceId = seq;
        std::memcpy(&data[w & mask], &pkt, sizeof(pkt));
        if (payload && payloadBytes > 0u) {
          std::memcpy(&data[(w + sizeof(pkt)) & mask], payload, payloadBytes);
        }
        __atomic_store_n(&hdr->writeOffset, w + total, __ATOMIC_RELEASE);
        if (outSeq) {
          *outSeq = seq;
        }
        return true;
      }
      session->stepControlOnce();
    }
    return false;
  }
};

struct CopTargetModel {
  uint32_t voiceId = 0u;
  std::array<uint32_t, kBufsPerTarget> bufIds{};
  bool rendering = false;
  bool isStereo = false;
  bool is2d = false;
  uint32_t sampleRate = 48000u;
  std::array<uint32_t, 16> fifo{};
  uint32_t fifoHead = 0u;
  uint32_t fifoCount = 0u;
  uint32_t nextQueueSeq = 0u;
  uint32_t unqueuedTotal = 0u;
  uint32_t lastLifecycleSeq = 0u;
  bool expectInitialCheck = false;
};

void writeTestPcmSlice(uint8_t* pool,
                       uint32_t poolOffset,
                       uint32_t byteLen,
                       bool stereo,
                       uint32_t sampleRate,
                       double freqHz) {
  auto* dst = reinterpret_cast<int16_t*>(pool + poolOffset);
  const uint32_t ch = stereo ? 2u : 1u;
  const uint32_t frames = byteLen / (ch * sizeof(int16_t));
  for (uint32_t f = 0u; f < frames; ++f) {
    const double t = static_cast<double>(f) / static_cast<double>(sampleRate);
    const int16_t s =
        static_cast<int16_t>(std::sin(2.0 * 3.14159265358979323846 * freqHz * t) * 10000.0);
    for (uint32_t c = 0u; c < ch; ++c) {
      dst[f * ch + c] = s;
    }
  }
}

void pushEaxPreset(ProducerCtx& prod, uint32_t envIdx) {
  struct Preset {
    float decay;
    float lateGain;
    float gainHf;
    float refGain;
    float diffusion;
  };
  static constexpr Preset kPresets[4] = {
      {1.49f, 1.26f, 0.89f, 0.05f, 1.0f},  // standard room
      {0.45f, 0.40f, 0.72f, 0.12f, 0.8f},  // tight indoor corridor
      {2.80f, 1.50f, 0.65f, 0.08f, 0.9f},  // Pripyat stone hall / cave
      {0.85f, 0.25f, 0.94f, 0.02f, 0.6f},  // outdoor yard
  };
  const Preset& pr = kPresets[envIdx % 4u];
  DxcaCmdEfxEffectPayload eff{};
  eff.effectId = 63u;
  eff.effectType = DXCA_EFX_EFFECT_EAXREVERB;
  eff.density = 1.0f;
  eff.diffusion = pr.diffusion;
  eff.gain = 0.35f;
  eff.gainHf = pr.gainHf;
  eff.gainLf = 1.0f;
  eff.decayTime = pr.decay;
  eff.decayHfRatio = 0.83f;
  eff.reflectionsGain = pr.refGain;
  eff.reflectionsDelay = 0.007f;
  eff.lateReverbGain = pr.lateGain;
  eff.lateReverbDelay = 0.011f;
  eff.airAbsorptionGainHf = 0.994f;
  eff.decayHfLimit = 1u;
  prod.submit(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff));

  DxcaCmdEfxSlotPayload slot{1u, 63u, 1.0f, 1u};
  prod.submit(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot));
}

}  // namespace

int main() {
  dxca::rt::setViolationHandler(&onRtViolation);
  dxca::test::SplitMix64 rng(kSeed);
  dxca::test::ScenarioHits hits;
  dxca::test::TraceRecorder trace;

  std::vector<uint8_t> pcmPool(kPoolBytes, 0u);
  std::vector<uint8_t> ringMem(sizeof(DxcaSharedControlRingHeader) + kRingCap, 0u);
  std::vector<DxcaSharedCursorSlot> cursorTable(kCursorSlots);
  std::vector<float> outStereo(kRenderFrames * 2u, 0.0f);

  for (uint32_t c = 0u; c < 24u; ++c) {
    trace.clear();
    std::fill(ringMem.begin(), ringMem.end(), 0u);
    std::fill(cursorTable.begin(), cursorTable.end(), DxcaSharedCursorSlot{});

    auto* hdr = reinterpret_cast<DxcaSharedControlRingHeader*>(ringMem.data());
    hdr->magic = DXCA_CONTROL_RING_MAGIC;
    hdr->abiVersion = DXCA_ABI_VERSION;
    hdr->capacityBytes = kRingCap;
    uint8_t* ringData = reinterpret_cast<uint8_t*>(hdr + 1);

    DxcaSessionCreateDesc desc{};
    desc.config.abiVersion = DXCA_ABI_VERSION;
    desc.config.periodFrames = kRenderFrames;
    desc.config.sampleRate = kSampleRate;
    desc.config.maxVoices = 32u;
    desc.config.eaxEnabled = 1u;
    desc.config.asyncSubmitEnabled = 1u;
    desc.controlRingBytes = static_cast<uint32_t>(ringMem.size());
    desc.pcmPoolBytes = kPoolBytes;
    desc.cursorSlotCount = kCursorSlots;

    auto session = dxca::runtime::AudioSession::createSteppable(
        desc, ringMem.data(), pcmPool.data(), cursorTable.data(), nullptr);
    if (!session) {
      std::fprintf(stderr, "cop_xrsound_prop_spec failure: createSteppable failed\n");
      return 1;
    }

    ProducerCtx prod{hdr, ringData, session.get()};

    // CSoundRender_CoreA initialization: listener + EAX 2.0 slot 1 + 32 TargetA sources.
    {
      DxcaCmdListenerPayload lp{};
      lp.at[2] = -1.0f;
      lp.up[1] = 1.0f;
      lp.gain = 1.0f;
      prod.submit(DXCA_CMD_SET_LISTENER, 0u, &lp, sizeof(lp));
      pushEaxPreset(prod, 0u);
    }

    std::array<CopTargetModel, kNumTargets> targets{};
    for (uint32_t t = 0u; t < kNumTargets; ++t) {
      targets[t].voiceId = t + 1u;
      for (uint32_t b = 0u; b < kBufsPerTarget; ++b) {
        targets[t].bufIds[b] = t * kBufsPerTarget + b + 1u;
      }
      prod.submit(DXCA_CMD_VOICE_CREATE, targets[t].voiceId, nullptr, 0u);
      DxcaCmdVoiceEfxPayload vefx{};
      vefx.auxSlotId[0] = 1u;
      vefx.updateMask = DXCA_VEFX_AUX_SEND;
      prod.submit(DXCA_CMD_VOICE_SET_EFX, targets[t].voiceId, &vefx, sizeof(vefx));

      DxcaCmdVoiceParamsPayload vp{};
      vp.minGain = 0.0f;
      vp.maxGain = 1.0f;
      vp.gain = 0.15f;
      vp.pitch = 1.0f;
      vp.looping = 0u;
      vp.paramMask = DXCA_VPARAM_MIN_GAIN | DXCA_VPARAM_MAX_GAIN | DXCA_VPARAM_GAIN |
                     DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING;
      prod.submit(DXCA_CMD_VOICE_SET_PARAMS, targets[t].voiceId, &vp, sizeof(vp));
    }
    session->stepControlOnce();

    uint64_t prevReclaimed = 0u;

    for (uint32_t step = 0u; step < 150u; ++step) {
      const uint32_t op = rng.range(0u, 11u);
      switch (op) {
        case 0u:
        case 1u: {
          // CSoundRender_TargetA::start — 3 x alBufferData + alSourceQueueBuffers(3) + alSourcePlay
          const uint32_t ti = rng.range(0u, kNumTargets);
          auto& tgt = targets[ti];
          if (!tgt.rendering) {
            tgt.isStereo = rng.coin(1, 3);
            tgt.sampleRate = rng.coin(1, 4) ? 44100u : 48000u;
            const uint32_t fmt = tgt.isStereo ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
            const uint32_t byteLen = tgt.isStereo ? 1024u : 512u;
            tgt.fifoHead = 0u;
            tgt.fifoCount = 0u;
            for (uint32_t b = 0u; b < kBufsPerTarget; ++b) {
              const uint32_t bid = tgt.bufIds[b];
              const uint32_t offset = bid * 4096u;
              writeTestPcmSlice(pcmPool.data(), offset, byteLen, tgt.isStereo, tgt.sampleRate,
                                240.0 + static_cast<double>(ti) * 15.0);
              DxcaCmdBufferDataPayload bp{bid, fmt, tgt.sampleRate, offset, byteLen, 0u};
              prod.submit(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp));

              const uint32_t tail = (tgt.fifoHead + tgt.fifoCount) % 16u;
              tgt.fifo[tail] = bid;
              ++tgt.fifoCount;
              DxcaCmdVoiceBufferPayload q{bid, ++tgt.nextQueueSeq};
              prod.submit(DXCA_CMD_VOICE_QUEUE_BUFFER, tgt.voiceId, &q, sizeof(q));
            }
            prod.submit(DXCA_CMD_VOICE_PLAY, tgt.voiceId, nullptr, 0u, &tgt.lastLifecycleSeq);
            tgt.rendering = true;
            tgt.expectInitialCheck = false;
            hits.hit("target_start_3buf");
            hits.hit("stereo_and_mono_pcm");
            trace.record(step, "target_start", tgt.voiceId);
          }
          break;
        }
        case 2u:
        case 3u:
        case 4u: {
          // CSoundRender_TargetA::update — unqueue processed 1-by-1 + refill + queue, or restart on underrun
          const uint32_t ti = rng.range(0u, kNumTargets);
          auto& tgt = targets[ti];
          if (tgt.rendering) {
            const DxcaSharedCursorSlot& slot = cursorTable[tgt.voiceId];
            const uint32_t doneSeq = __atomic_load_n(&slot.notifyEpoch, __ATOMIC_ACQUIRE);
            if (doneSeq >= tgt.lastLifecycleSeq) {
              const uint32_t rtProcessed =
                  __atomic_load_n(&slot.buffersProcessed, __ATOMIC_RELAXED);
              if (rtProcessed > tgt.nextQueueSeq) {
                trace.dumpFailure(kSeed, c, step, "buffersProcessed exceeded nextQueueSeq");
                return 1;
              }
              uint32_t avail =
                  (rtProcessed > tgt.unqueuedTotal) ? (rtProcessed - tgt.unqueuedTotal) : 0u;
              if (avail > tgt.fifoCount) {
                avail = tgt.fifoCount;
              }
              if (avail > 0u) {
                const uint32_t fmt = tgt.isStereo ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
                const uint32_t byteLen = tgt.isStereo ? 1024u : 512u;
                for (uint32_t p = 0u; p < avail; ++p) {
                  const uint32_t bid = tgt.fifo[tgt.fifoHead];
                  tgt.fifoHead = (tgt.fifoHead + 1u) % 16u;
                  --tgt.fifoCount;
                  ++tgt.unqueuedTotal;

                  const uint32_t offset = bid * 4096u;
                  writeTestPcmSlice(pcmPool.data(), offset, byteLen, tgt.isStereo, tgt.sampleRate,
                                    320.0 + static_cast<double>(step));
                  DxcaCmdBufferDataPayload bp{bid, fmt, tgt.sampleRate, offset, byteLen, 0u};
                  prod.submit(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp));

                  const uint32_t tail = (tgt.fifoHead + tgt.fifoCount) % 16u;
                  tgt.fifo[tail] = bid;
                  ++tgt.fifoCount;
                  DxcaCmdVoiceBufferPayload q{bid, ++tgt.nextQueueSeq};
                  prod.submit(DXCA_CMD_VOICE_QUEUE_BUFFER, tgt.voiceId, &q, sizeof(q));
                }
                hits.hit("target_update_refill");
              } else {
                const uint32_t st = __atomic_load_n(&slot.voiceState, __ATOMIC_RELAXED);
                if (st != DXCA_VOICE_PLAYING) {
                  prod.submit(DXCA_CMD_VOICE_PLAY, tgt.voiceId, nullptr, 0u,
                              &tgt.lastLifecycleSeq);
                  hits.hit("target_underrun_restart");
                }
              }
              trace.record(step, "target_update", tgt.voiceId, avail);
            }
          }
          break;
        }
        case 5u: {
          // CSoundRender_TargetA::rewind — alSourceStop + alSourcei(AL_BUFFER, 0) + refill + queue + play
          const uint32_t ti = rng.range(0u, kNumTargets);
          auto& tgt = targets[ti];
          if (tgt.rendering) {
            prod.submit(DXCA_CMD_VOICE_STOP, tgt.voiceId, nullptr, 0u);
            DxcaCmdVoiceBufferPayload detach{0u, 0u};
            prod.submit(DXCA_CMD_VOICE_SET_BUFFER, tgt.voiceId, &detach, sizeof(detach));
            tgt.unqueuedTotal = tgt.nextQueueSeq;
            tgt.fifoHead = 0u;
            tgt.fifoCount = 0u;
            session->stepControlOnce();

            const uint32_t fmt = tgt.isStereo ? DXCA_FMT_STEREO16 : DXCA_FMT_MONO16;
            const uint32_t byteLen = tgt.isStereo ? 1024u : 512u;
            for (uint32_t b = 0u; b < kBufsPerTarget; ++b) {
              const uint32_t bid = tgt.bufIds[b];
              const uint32_t offset = bid * 4096u;
              writeTestPcmSlice(pcmPool.data(), offset, byteLen, tgt.isStereo, tgt.sampleRate,
                                500.0);
              DxcaCmdBufferDataPayload bp{bid, fmt, tgt.sampleRate, offset, byteLen, 0u};
              prod.submit(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp));

              const uint32_t tail = (tgt.fifoHead + tgt.fifoCount) % 16u;
              tgt.fifo[tail] = bid;
              ++tgt.fifoCount;
              DxcaCmdVoiceBufferPayload q{bid, ++tgt.nextQueueSeq};
              prod.submit(DXCA_CMD_VOICE_QUEUE_BUFFER, tgt.voiceId, &q, sizeof(q));
            }
            prod.submit(DXCA_CMD_VOICE_PLAY, tgt.voiceId, nullptr, 0u, &tgt.lastLifecycleSeq);
            tgt.expectInitialCheck = false;
            hits.hit("target_rewind_detach_refill");
            trace.record(step, "target_rewind", tgt.voiceId);
          }
          break;
        }
        case 6u: {
          // CSoundRender_TargetA::stop — alSourceStop + alSourcei(AL_BUFFER, 0) + AL_SOURCE_RELATIVE=1
          const uint32_t ti = rng.range(0u, kNumTargets);
          auto& tgt = targets[ti];
          if (tgt.rendering) {
            prod.submit(DXCA_CMD_VOICE_STOP, tgt.voiceId, nullptr, 0u);
            DxcaCmdVoiceBufferPayload detach{0u, 0u};
            prod.submit(DXCA_CMD_VOICE_SET_BUFFER, tgt.voiceId, &detach, sizeof(detach),
                        &tgt.lastLifecycleSeq);
            DxcaCmdVoiceParamsPayload vp{};
            vp.sourceRelative = 1u;
            vp.paramMask = DXCA_VPARAM_SOURCE_REL;
            prod.submit(DXCA_CMD_VOICE_SET_PARAMS, tgt.voiceId, &vp, sizeof(vp));
            tgt.unqueuedTotal = tgt.nextQueueSeq;
            tgt.fifoHead = 0u;
            tgt.fifoCount = 0u;
            tgt.rendering = false;
            tgt.expectInitialCheck = true;
            session->stepControlOnce();
            trace.record(step, "target_stop", tgt.voiceId);
          }
          break;
        }
        case 7u: {
          // CSoundRender_TargetA::fill_parameters — Z-flipped position + 2D/3D + rolloff=0.75
          const uint32_t ti = rng.range(0u, kNumTargets);
          auto& tgt = targets[ti];
          tgt.is2d = rng.coin(1, 3);
          DxcaCmdVoiceParamsPayload vp{};
          vp.refDist = 1.5f;
          vp.maxDist = 80.0f;
          vp.rolloff = 0.75f;
          vp.sourceRelative = tgt.is2d ? 1u : 0u;
          vp.pos[0] = tgt.is2d ? 0.0f : static_cast<float>(static_cast<int32_t>(rng.range(0u, 21u)) - 10);
          vp.pos[1] = 0.5f;
          vp.pos[2] = tgt.is2d ? 0.0f : -static_cast<float>(static_cast<int32_t>(rng.range(1u, 15u)));
          vp.gain = 0.12f;
          vp.pitch = 0.9f + 0.05f * static_cast<float>(rng.range(0u, 5u));
          vp.paramMask = DXCA_VPARAM_REF_DIST | DXCA_VPARAM_MAX_DIST | DXCA_VPARAM_ROLLOFF |
                         DXCA_VPARAM_SOURCE_REL | DXCA_VPARAM_POSITION | DXCA_VPARAM_GAIN |
                         DXCA_VPARAM_PITCH;
          prod.submit(DXCA_CMD_VOICE_SET_PARAMS, tgt.voiceId, &vp, sizeof(vp));
          hits.hit("fill_params_2d_3d");
          break;
        }
        case 8u: {
          // CSoundRender_CoreA::i_eax_listener_set + update_listener
          pushEaxPreset(prod, rng.range(0u, 4u));
          hits.hit("eax_env_switch");

          DxcaCmdListenerPayload lp{};
          const float ang = static_cast<float>(step) * 0.12f;
          lp.pos[0] = 2.0f * std::sin(ang);
          lp.pos[2] = -2.0f * std::cos(ang);
          lp.at[0] = std::sin(ang);
          lp.at[2] = -std::cos(ang);
          lp.up[1] = 1.0f;
          lp.gain = 1.0f;
          prod.submit(DXCA_CMD_SET_LISTENER, 0u, &lp, sizeof(lp));
          hits.hit("listener_update");
          break;
        }
        default: {
          session->stepControlOnce();
          gRtViolations.store(0u, std::memory_order_relaxed);
          {
            dxca::rt::ScopedRtScope rtScope;
            session->stepRenderBlock(outStereo.data(), kRenderFrames, kSampleRate);
          }
          if (gRtViolations.load(std::memory_order_acquire) != 0u) {
            trace.dumpFailure(kSeed, c, step, "RT allocation during CoP renderBlock");
            return 1;
          }
          for (float s : outStereo) {
            if (!std::isfinite(s) || std::fabs(s) > 1.05f) {
              trace.dumpFailure(kSeed, c, step, "non-finite or clipped sample in CoP renderBlock");
              return 1;
            }
          }
          for (auto& tgt : targets) {
            if (tgt.expectInitialCheck) {
              const auto& slot = cursorTable[tgt.voiceId];
              if (__atomic_load_n(&slot.notifyEpoch, __ATOMIC_ACQUIRE) >= tgt.lastLifecycleSeq) {
                if (__atomic_load_n(&slot.voiceState, __ATOMIC_RELAXED) != DXCA_VOICE_INITIAL) {
                  trace.dumpFailure(kSeed, c, step, "stop + detach(AL_BUFFER=0) did not reset to INITIAL");
                  return 1;
                }
                tgt.expectInitialCheck = false;
                hits.hit("target_stop_detach_initial");
              }
            }
          }
          break;
        }
      }

      if (session->droppedPacketCount() != 0u) {
        trace.dumpFailure(kSeed, c, step, "unexpected dropped packet in CoP generator");
        return 1;
      }
      const uint64_t curReclaimed = session->reclaimedSlabCount();
      if (curReclaimed > prevReclaimed) {
        hits.hit("epoch_reclaimed");
        prevReclaimed = curReclaimed;
      }
    }

    // Teardown (CSoundRender_TargetA::_destroy): stop + detach + delete sources/buffers + epoch drain.
    for (const auto& tgt : targets) {
      prod.submit(DXCA_CMD_VOICE_STOP, tgt.voiceId, nullptr, 0u);
      prod.submit(DXCA_CMD_VOICE_DELETE, tgt.voiceId, nullptr, 0u);
      for (uint32_t b = 0u; b < kBufsPerTarget; ++b) {
        DxcaCmdBufferDeletePayload del{tgt.bufIds[b], 0u};
        prod.submit(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del));
      }
    }
    session->stepControlOnce();
    {
      dxca::rt::ScopedRtScope rtScope;
      session->stepRenderBlock(outStereo.data(), kRenderFrames, kSampleRate);
      session->stepRenderBlock(outStereo.data(), kRenderFrames, kSampleRate);
    }
    session->stepControlOnce();
    if (session->pendingRetiredSlabCount() != 0u || session->droppedPacketCount() != 0u) {
      trace.dumpFailure(kSeed, c, 999u, "unreclaimed slabs or dropped packets after CoP teardown");
      return 1;
    }
  }

  if (!hits.requireAll({"target_start_3buf", "target_update_refill", "target_underrun_restart",
                        "target_rewind_detach_refill", "target_stop_detach_initial",
                        "fill_params_2d_3d", "eax_env_switch", "listener_update",
                        "stereo_and_mono_pcm", "epoch_reclaimed"})) {
    return 1;
  }

  std::printf(
      "[cop-xrsound-prop] PASS starts=%llu refills=%llu underruns=%llu rewinds=%llu "
      "stopInitial=%llu eaxSwitches=%llu reclaimed=%llu\n",
      static_cast<unsigned long long>(hits.count("target_start_3buf")),
      static_cast<unsigned long long>(hits.count("target_update_refill")),
      static_cast<unsigned long long>(hits.count("target_underrun_restart")),
      static_cast<unsigned long long>(hits.count("target_rewind_detach_refill")),
      static_cast<unsigned long long>(hits.count("target_stop_detach_initial")),
      static_cast<unsigned long long>(hits.count("eax_env_switch")),
      static_cast<unsigned long long>(hits.count("epoch_reclaimed")));
  return 0;
}
