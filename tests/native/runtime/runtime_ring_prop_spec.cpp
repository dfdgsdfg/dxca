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

constexpr uint64_t kSeed = 0x4458434152494E47ull;
constexpr uint32_t kRingCap = 512u;
constexpr uint32_t kPoolBytes = 256u * 1024u;
constexpr uint32_t kCursors = 32u;
constexpr uint32_t kRenderFrames = 256u;
constexpr uint32_t kSampleRate = 48000u;

std::atomic<uint32_t> gRtViolations{0u};

void onRtViolation(std::size_t) {
  gRtViolations.fetch_add(1u, std::memory_order_relaxed);
}

struct RingProducerState {
  DxcaSharedControlRingHeader* hdr = nullptr;
  uint8_t* data = nullptr;
  uint32_t cap = kRingCap;
  dxca::runtime::AudioSession* session = nullptr;
  dxca::test::ScenarioHits* hits = nullptr;
  uint32_t nextSeq = 1u;
  uint64_t nextSyncSeq = 1u;
  uint64_t doorbellWakes = 0u;
  uint64_t packetsSent = 0u;
  uint64_t wrapPad8b = 0u;
  uint64_t wrapPadNop = 0u;
};

bool trySubmitRealPacket(RingProducerState& p,
                         uint16_t opcode,
                         uint32_t voiceId,
                         const void* payload,
                         uint32_t payloadBytes,
                         int32_t structural,
                         bool allowBackpressure) {
  const uint32_t mask = p.cap - 1u;
  const uint32_t totalBytes = static_cast<uint32_t>(sizeof(DxcaControlPacketHeader)) + payloadBytes;
  uint64_t w = __atomic_load_n(&p.hdr->writeOffset, __ATOMIC_RELAXED);
  const uint64_t r = __atomic_load_n(&p.hdr->readOffset, __ATOMIC_ACQUIRE);
  const uint32_t used = static_cast<uint32_t>(w - r);
  const uint32_t contig = p.cap - static_cast<uint32_t>(w & mask);
  const uint32_t need = (contig < totalBytes) ? (contig + totalBytes) : totalBytes;
  const uint32_t freeBytes = p.cap - used;

  if (freeBytes < need) {
    if (allowBackpressure && p.hits) {
      p.hits->hit("ring_full_backpressure");
    }
    return false;
  }

  if (contig < totalBytes) {
    if (contig >= sizeof(DxcaControlPacketHeader)) {
      DxcaControlPacketHeader nop{};
      nop.opcode = DXCA_CMD_NOP;
      nop.payloadBytes = contig - static_cast<uint32_t>(sizeof(DxcaControlPacketHeader));
      std::memcpy(&p.data[w & mask], &nop, sizeof(nop));
      ++p.wrapPadNop;
      if (p.hits) {
        p.hits->hit("wrap_pad_nop");
      }
    } else {
      ++p.wrapPad8b;
      if (p.hits) {
        p.hits->hit("wrap_pad_8b");
      }
    }
    w += contig;
  }

  DxcaControlPacketHeader pkt{};
  pkt.opcode = opcode;
  pkt.flags = structural ? 1u : 0u;
  pkt.payloadBytes = payloadBytes;
  pkt.voiceId = voiceId;
  pkt.sequenceId = p.nextSeq++;
  std::memcpy(&p.data[w & mask], &pkt, sizeof(pkt));
  if (payload && payloadBytes > 0u) {
    std::memcpy(&p.data[(w + sizeof(pkt)) & mask], payload, payloadBytes);
  }
  __atomic_store_n(&p.hdr->writeOffset, w + totalBytes, __ATOMIC_RELEASE);
  ++p.packetsSent;

  const uint32_t state = __atomic_load_n(&p.hdr->doorbellState, __ATOMIC_SEQ_CST);
  if (state != DXCA_DOORBELL_AWAKE) {
    ++p.doorbellWakes;
    if (p.hits) {
      p.hits->hit("sleep_entered_woken");
    }
    p.session->wakeControlFromSleep();
  }
  return true;
}

void abortSleepHook(void* ctx) {
  auto* p = static_cast<RingProducerState*>(ctx);
  DxcaCmdFlushSyncPayload sync{p->nextSyncSeq};
  if (trySubmitRealPacket(*p, DXCA_CMD_FLUSH_SYNC, 0u, &sync, sizeof(sync), 1, false)) {
    ++p->nextSyncSeq;
  }
}

void writeRawMalformedPacket(RingProducerState& p, uint16_t opcode, uint32_t voiceId,
                             uint32_t claimedPayloadBytes, uint32_t advanceBytes) {
  const uint32_t mask = p.cap - 1u;
  uint64_t w = __atomic_load_n(&p.hdr->writeOffset, __ATOMIC_RELAXED);
  const uint32_t contig = p.cap - static_cast<uint32_t>(w & mask);
  if (contig < advanceBytes) {
    if (contig >= sizeof(DxcaControlPacketHeader)) {
      DxcaControlPacketHeader nop{};
      nop.opcode = DXCA_CMD_NOP;
      nop.payloadBytes = contig - static_cast<uint32_t>(sizeof(DxcaControlPacketHeader));
      std::memcpy(&p.data[w & mask], &nop, sizeof(nop));
    }
    w += contig;
  }
  DxcaControlPacketHeader bad{};
  bad.opcode = opcode;
  bad.payloadBytes = claimedPayloadBytes;
  bad.voiceId = voiceId;
  bad.sequenceId = p.nextSeq++;
  std::memcpy(&p.data[w & mask], &bad, sizeof(bad));
  __atomic_store_n(&p.hdr->writeOffset, w + advanceBytes, __ATOMIC_RELEASE);
}

bool checkAudioFiniteAndBounded(const std::vector<float>& stereo) {
  for (float s : stereo) {
    if (!std::isfinite(s) || std::fabs(s) > 1.05f) {
      return false;
    }
  }
  return true;
}

}  // namespace

int main() {
  dxca::rt::setViolationHandler(&onRtViolation);
  dxca::test::SplitMix64 rng(kSeed);
  dxca::test::ScenarioHits hits;
  dxca::test::TraceRecorder trace;

  std::vector<uint8_t> pcmPool(kPoolBytes, 0u);
  for (uint32_t slot = 0u; slot < 8u; ++slot) {
    const uint32_t off = slot * 4096u;
    auto* dst = reinterpret_cast<int16_t*>(pcmPool.data() + off);
    const double freq = 220.0 + 70.0 * static_cast<double>(slot);
    for (uint32_t i = 0u; i < 1024u; ++i) {
      dst[i] = static_cast<int16_t>(
          std::sin(2.0 * 3.14159265358979323846 * freq * static_cast<double>(i) / 48000.0) *
          12000.0);
    }
  }

  // Campaign A: Real 512-byte SharedControlRing + AudioSession::createSteppable + MixerRt EFX/Epoch.
  for (uint32_t c = 0u; c < 64u; ++c) {
    trace.clear();
    std::vector<uint8_t> ringMem(sizeof(DxcaSharedControlRingHeader) + kRingCap, 0u);
    std::vector<DxcaSharedCursorSlot> cursorTable(kCursors);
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
    desc.config.captureMode = DXCA_CAPTURE_SILENCE;
    desc.config.asyncSubmitEnabled = 1u;
    desc.controlRingBytes = static_cast<uint32_t>(ringMem.size());
    desc.pcmPoolBytes = kPoolBytes;
    desc.cursorSlotCount = kCursors;

    auto session = dxca::runtime::AudioSession::createSteppable(
        desc, ringMem.data(), pcmPool.data(), cursorTable.data(), nullptr);
    if (!session) {
      std::fprintf(stderr, "runtime_ring_prop_spec failure: createSteppable failed\n");
      return 1;
    }

    RingProducerState prod{hdr, ringData, kRingCap, session.get(), &hits};
    std::array<bool, 9> voiceCreated{};
    std::array<uint32_t, 9> queueSeq{};
    std::vector<float> outStereo(kRenderFrames * 2u, 0.0f);
    uint64_t prevReclaimed = 0u;
    bool efxConfigured = false;
    bool efxRendered = false;

    for (uint32_t step = 0u; step < 120u; ++step) {
      const uint32_t op = rng.range(0u, 14u);
      switch (op) {
        case 0u:
        case 1u: {
          // Upload/replace PCM buffer 1..8 (retires existing slab for epoch reclamation).
          const uint32_t bid = rng.range(1u, 9u);
          const uint32_t poolSlot = rng.range(0u, 8u);
          DxcaCmdBufferDataPayload bp{};
          bp.bufferId = bid;
          bp.format = DXCA_FMT_MONO16;
          bp.sampleRate = kSampleRate;
          bp.poolOffset = poolSlot * 4096u;
          bp.byteLength = (rng.range(0u, 3u) == 0u) ? 512u : 2048u;
          if (trySubmitRealPacket(prod, DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp), 1, true)) {
            trace.record(step, "buffer_data", bid, bp.byteLength);
          }
          break;
        }
        case 2u: {
          const uint32_t bid = rng.range(1u, 9u);
          DxcaCmdBufferDeletePayload del{bid, 0u};
          if (trySubmitRealPacket(prod, DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del), 1, true)) {
            trace.record(step, "buffer_delete", bid);
          }
          break;
        }
        case 3u: {
          const uint32_t vid = rng.range(1u, 9u);
          if (!voiceCreated[vid]) {
            if (trySubmitRealPacket(prod, DXCA_CMD_VOICE_CREATE, vid, nullptr, 0u, 1, true)) {
              voiceCreated[vid] = true;
              trace.record(step, "voice_create", vid);
            }
          } else if (rng.coin(1, 5)) {
            if (trySubmitRealPacket(prod, DXCA_CMD_VOICE_DELETE, vid, nullptr, 0u, 1, true)) {
              voiceCreated[vid] = false;
              trace.record(step, "voice_delete", vid);
            }
          } else {
            DxcaCmdVoiceParamsPayload vp{};
            vp.gain = 0.25f;
            vp.pitch = 0.75f + 0.5f * static_cast<float>(rng.range(0u, 4u)) * 0.25f;
            vp.minGain = 0.0f;
            vp.maxGain = 1.0f;
            vp.refDist = 1.0f;
            vp.maxDist = 50.0f;
            vp.rolloff = 1.0f;
            vp.pos[0] = static_cast<float>(static_cast<int32_t>(rng.range(0u, 11u)) - 5);
            vp.pos[2] = 2.0f;
            vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_POSITION;
            if (trySubmitRealPacket(prod, DXCA_CMD_VOICE_SET_PARAMS, vid, &vp, sizeof(vp), 0,
                                    true)) {
              trace.record(step, "voice_params", vid);
            }
          }
          break;
        }
        case 4u:
        case 5u: {
          const uint32_t vid = rng.range(1u, 9u);
          const uint32_t bid = rng.range(1u, 9u);
          if (!voiceCreated[vid]) {
            if (trySubmitRealPacket(prod, DXCA_CMD_VOICE_CREATE, vid, nullptr, 0u, 1, true)) {
              voiceCreated[vid] = true;
            }
          }
          DxcaCmdVoiceBufferPayload vb{bid, ++queueSeq[vid]};
          const uint16_t cmdOp =
              rng.coin(1, 2) ? DXCA_CMD_VOICE_QUEUE_BUFFER : DXCA_CMD_VOICE_SET_BUFFER;
          if (trySubmitRealPacket(prod, cmdOp, vid, &vb, sizeof(vb), 0, true)) {
            trace.record(step, "voice_attach", vid, bid);
          }
          break;
        }
        case 6u: {
          const uint32_t vid = rng.range(1u, 9u);
          const uint16_t ops[] = {DXCA_CMD_VOICE_PLAY, DXCA_CMD_VOICE_PAUSE,
                                  DXCA_CMD_VOICE_STOP, DXCA_CMD_VOICE_REWIND};
          const uint16_t chosen = ops[rng.range(0u, 4u)];
          if (trySubmitRealPacket(prod, chosen, vid, nullptr, 0u, 0, true)) {
            trace.record(step, "voice_state_op", vid, chosen);
          }
          break;
        }
        case 7u: {
          // Configure EAXREVERB effect + slot + lowpass filter + route voice.
          DxcaCmdEfxEffectPayload eff{};
          eff.effectId = 1u;
          eff.effectType = DXCA_EFX_EFFECT_EAXREVERB;
          eff.density = 1.0f;
          eff.diffusion = 0.9f;
          eff.gain = 0.5f;
          eff.gainHf = 0.8f;
          eff.gainLf = 1.0f;
          eff.decayTime = 1.4f;
          eff.decayHfRatio = 0.8f;
          eff.reflectionsGain = 0.1f;
          eff.reflectionsDelay = 0.008f;
          eff.lateReverbGain = 1.1f;
          eff.lateReverbDelay = 0.012f;
          eff.airAbsorptionGainHf = 0.994f;
          eff.decayHfLimit = 1u;
          if (trySubmitRealPacket(prod, DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, true)) {
            DxcaCmdEfxSlotPayload slot{1u, 1u, 1.0f, 1u};
            if (trySubmitRealPacket(prod, DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1,
                                    true)) {
              efxConfigured = true;
            }
          }
          const uint32_t vid = rng.range(1u, 9u);
          DxcaCmdVoiceEfxPayload ve{};
          ve.auxSlotId[0] = 1u;
          ve.updateMask = DXCA_VEFX_AUX_SEND;
          if (trySubmitRealPacket(prod, DXCA_CMD_VOICE_SET_EFX, vid, &ve, sizeof(ve), 0, true)) {
            trace.record(step, "voice_efx", vid);
          }
          break;
        }
        case 8u: {
          DxcaCmdFlushSyncPayload sync{prod.nextSyncSeq};
          if (trySubmitRealPacket(prod, DXCA_CMD_FLUSH_SYNC, 0u, &sync, sizeof(sync), 1, true)) {
            ++prod.nextSyncSeq;
            trace.record(step, "flush_sync");
          }
          break;
        }
        case 9u:
        case 10u: {
          session->stepControlOnce();
          trace.record(step, "step_control");
          break;
        }
        case 11u: {
          const uint64_t r = __atomic_load_n(&hdr->readOffset, __ATOMIC_RELAXED);
          const uint64_t w = __atomic_load_n(&hdr->writeOffset, __ATOMIC_ACQUIRE);
          if (r == w && rng.coin(1, 2)) {
            const bool entered = session->tryEnterControlSleep(&abortSleepHook, &prod);
            if (!entered) {
              hits.hit("sleep_recheck_abort");
              if (__atomic_load_n(&hdr->doorbellState, __ATOMIC_ACQUIRE) != DXCA_DOORBELL_AWAKE) {
                trace.dumpFailure(kSeed, c, step, "doorbellState stayed sleeping after abort");
                return 1;
              }
            }
          } else {
            (void)session->tryEnterControlSleep(nullptr, nullptr);
          }
          trace.record(step, "try_sleep");
          break;
        }
        default: {
          gRtViolations.store(0u, std::memory_order_relaxed);
          {
            dxca::rt::ScopedRtScope rtScope;
            session->stepRenderBlock(outStereo.data(), kRenderFrames, kSampleRate);
          }
          if (gRtViolations.load(std::memory_order_acquire) != 0u) {
            trace.dumpFailure(kSeed, c, step, "RT allocation inside stepRenderBlock");
            return 1;
          }
          if (!checkAudioFiniteAndBounded(outStereo)) {
            trace.dumpFailure(kSeed, c, step, "non-finite or clipped output in stepRenderBlock");
            return 1;
          }
          if (efxConfigured) {
            hits.hit("efx_routed_render");
            efxRendered = true;
          }
          trace.record(step, "step_render");
          break;
        }
      }

      if (session->droppedPacketCount() != 0u) {
        trace.dumpFailure(kSeed, c, step, "unexpected droppedPackets on valid ring stream");
        return 1;
      }
      const uint64_t rNow = __atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE);
      const uint64_t wNow = __atomic_load_n(&hdr->writeOffset, __ATOMIC_ACQUIRE);
      if (rNow > wNow || (wNow - rNow) > kRingCap) {
        trace.dumpFailure(kSeed, c, step, "ring read/write invariant violated");
        return 1;
      }
      const uint64_t curReclaimed = session->reclaimedSlabCount();
      if (curReclaimed > prevReclaimed) {
        hits.hit("epoch_reclaimed");
        prevReclaimed = curReclaimed;
      }
    }

    // Drain, emit final FLUSH_SYNC, advance render epoch past any retired slab, and confirm full cleanup.
    session->stepControlOnce();
    const uint64_t finalSync = prod.nextSyncSeq++;
    DxcaCmdFlushSyncPayload flush{finalSync};
    if (!trySubmitRealPacket(prod, DXCA_CMD_FLUSH_SYNC, 0u, &flush, sizeof(flush), 1, false)) {
      trace.dumpFailure(kSeed, c, 120u, "unable to emit final FLUSH_SYNC after drain");
      return 1;
    }
    session->stepControlOnce();
    {
      dxca::rt::ScopedRtScope rtScope;
      session->stepRenderBlock(outStereo.data(), kRenderFrames, kSampleRate);
      session->stepRenderBlock(outStereo.data(), kRenderFrames, kSampleRate);
    }
    session->stepControlOnce();

    if (__atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE) !=
        __atomic_load_n(&hdr->writeOffset, __ATOMIC_ACQUIRE)) {
      trace.dumpFailure(kSeed, c, 121u, "control ring failed to drain completely at end of case");
      return 1;
    }
    if (__atomic_load_n(&hdr->completedSyncSeq, __ATOMIC_ACQUIRE) != finalSync) {
      trace.dumpFailure(kSeed, c, 122u, "completedSyncSeq did not match finalSync");
      return 1;
    }
    hits.hit("flush_sync_completed");
    if (session->pendingRetiredSlabCount() != 0u) {
      trace.dumpFailure(kSeed, c, 123u, "retired slabs remained unreclaimed after epoch advance");
      return 1;
    }
    (void)efxRendered;
  }

  // Campaign B: Adversarial / malformed packet resilience (never stalls drainControlRing).
  for (uint32_t c = 0u; c < 32u; ++c) {
    std::vector<uint8_t> ringMem(sizeof(DxcaSharedControlRingHeader) + kRingCap, 0u);
    std::vector<DxcaSharedCursorSlot> cursorTable(kCursors);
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
    desc.controlRingBytes = static_cast<uint32_t>(ringMem.size());
    desc.pcmPoolBytes = kPoolBytes;
    desc.cursorSlotCount = kCursors;

    auto session = dxca::runtime::AudioSession::createSteppable(
        desc, ringMem.data(), pcmPool.data(), cursorTable.data(), nullptr);
    if (!session) {
      return 1;
    }
    RingProducerState prod{hdr, ringData, kRingCap, session.get(), &hits};

    for (uint32_t step = 0u; step < 20u; ++step) {
      const uint32_t kind = rng.range(0u, 5u);
      switch (kind) {
        case 0u:
          // Unaligned payloadBytes != %8
          writeRawMalformedPacket(prod, DXCA_CMD_SET_LISTENER, 0u, 4u, 24u);
          break;
        case 1u:
          // Oversized payloadBytes > 256
          writeRawMalformedPacket(prod, DXCA_CMD_EFX_EFFECT_SET, 0u, 512u, 16u);
          break;
        case 2u:
          // Invalid voice ID
          writeRawMalformedPacket(prod, DXCA_CMD_VOICE_PLAY, 999u, 0u, 16u);
          break;
        case 3u: {
          // Out-of-bounds PCM pool offset
          DxcaCmdBufferDataPayload badBuf{};
          badBuf.bufferId = 1u;
          badBuf.format = DXCA_FMT_MONO16;
          badBuf.sampleRate = 48000u;
          badBuf.poolOffset = kPoolBytes - 16u;
          badBuf.byteLength = 4096u;
          trySubmitRealPacket(prod, DXCA_CMD_BUFFER_DATA, 0u, &badBuf, sizeof(badBuf), 1, false);
          break;
        }
        default: {
          // Wrong payload length for EFX packet
          uint64_t dummy = 0u;
          trySubmitRealPacket(prod, DXCA_CMD_EFX_EFFECT_SET, 0u, &dummy, sizeof(dummy), 1, false);
          break;
        }
      }
      session->stepControlOnce();

      // Now follow with a valid FLUSH_SYNC and confirm the ring did not wedge.
      const uint64_t syncSeq = prod.nextSyncSeq++;
      DxcaCmdFlushSyncPayload sync{syncSeq};
      if (!trySubmitRealPacket(prod, DXCA_CMD_FLUSH_SYNC, 0u, &sync, sizeof(sync), 1, false)) {
        std::fprintf(stderr, "runtime_ring_prop_spec failure: recovery submit failed\n");
        return 1;
      }
      session->stepControlOnce();
      if (__atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE) !=
              __atomic_load_n(&hdr->writeOffset, __ATOMIC_ACQUIRE) ||
          __atomic_load_n(&hdr->completedSyncSeq, __ATOMIC_ACQUIRE) != syncSeq) {
        std::fprintf(stderr, "runtime_ring_prop_spec failure: malformed packet wedged ring\n");
        return 1;
      }
    }
    if (session->droppedPacketCount() > 0u) {
      hits.hit("malformed_packet_recovered");
    }
  }

  if (!hits.requireAll({"wrap_pad_8b", "wrap_pad_nop", "ring_full_backpressure",
                        "sleep_recheck_abort", "sleep_entered_woken", "epoch_reclaimed",
                        "flush_sync_completed", "efx_routed_render", "malformed_packet_recovered"})) {
    return 1;
  }

  std::printf(
      "[runtime-ring-prop] PASS wrap8b=%llu wrapNop=%llu backpressure=%llu sleepAbort=%llu "
      "sleepWake=%llu epochReclaimed=%llu efxRenders=%llu malformedRecovered=%llu\n",
      static_cast<unsigned long long>(hits.count("wrap_pad_8b")),
      static_cast<unsigned long long>(hits.count("wrap_pad_nop")),
      static_cast<unsigned long long>(hits.count("ring_full_backpressure")),
      static_cast<unsigned long long>(hits.count("sleep_recheck_abort")),
      static_cast<unsigned long long>(hits.count("sleep_entered_woken")),
      static_cast<unsigned long long>(hits.count("epoch_reclaimed")),
      static_cast<unsigned long long>(hits.count("efx_routed_render")),
      static_cast<unsigned long long>(hits.count("malformed_packet_recovered")));
  return 0;
}
