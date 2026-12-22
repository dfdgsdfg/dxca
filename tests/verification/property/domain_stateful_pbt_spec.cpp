// SPDX-License-Identifier: LGPL-2.1-or-later
// 5-Layer Production-Coupled Domain Stateful PBT Suite:
//   L1: AudioSession + ControlRing + Bridge SystemGuards
//   L2: Binary Parsers & Asset Codecs (DXHR v2, XWMA, Config 4-tier)
//   L3: Hard-RT DSP (MixerRt + EfxDspRt + HrirTable + RtGuard)
//   L4: Upper Frontends (WasapiGuards, Xa2Guards, PeripheralGuards, AVRT)
//   L5: Host Backends (HeadTracker SeqLock concurrency, CoreMIDI, MacosTts)
#include "avrt_policy.hpp"
#include "config/config_parser.hpp"
#include "coreaudio/coremidi_input.hpp"
#include "coreaudio/coremidi_output.hpp"
#include "coreaudio/head_tracker.hpp"
#include "coreaudio/macos_tts.hpp"
#include "dsp/hrtf_hrir.hpp"
#include "dsp/mixer_rt.hpp"
#include "generated/peripheral_guards.generated.hpp"
#include "generated/system_guards.generated.hpp"
#include "generated/wasapi_guards.generated.hpp"
#include "generated/xa2_guards.generated.hpp"
#include "protocol/wire_validate.hpp"
#include "dxca/rt_guard.hpp"
#include "runtime/audio_session.hpp"
#include "runtime/hrir_loader.hpp"
#include "pbt_harness.hpp"
#include "structured_seeds.hpp"
#include "xwma_decoder.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr uint64_t kSeed = 0x44584341354C5042ull;  // "DXCA5LPB"
std::atomic<uint32_t> gRtViolations{0u};

void onRtViolation(std::size_t) {
  gRtViolations.fetch_add(1u, std::memory_order_relaxed);
}

bool testShrinkerSelfCheck() {
  // Synthetic 40-step trace where failure occurs iff action 7 appears before action 19.
  std::vector<uint32_t> trace(40u, 1u);
  trace[11] = 7u;
  trace[29] = 19u;
  auto reproduces = [](const std::vector<uint32_t>& t) -> bool {
    bool saw7 = false;
    for (uint32_t a : t) {
      if (a == 7u) saw7 = true;
      if (a == 19u && saw7) return true;
    }
    return false;
  };
  const auto shrunk = dxca::test::shrinkTrace(trace, reproduces);
  if (shrunk.size() != 2u || shrunk[0] != 7u || shrunk[1] != 19u) {
    std::fprintf(stderr, "shrinkTrace self-check failed: size=%zu\n", shrunk.size());
    return false;
  }
  return true;
}

// ============================================================================
// L1: Live AudioSession + ControlRing + Bridge SystemGuards
// ============================================================================
bool huntLayer1TransportAndBridge(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  // 1a. Live AudioSession::createSteppable under RtGuard with wrap/EFX/delete stress.
  constexpr uint32_t kRingCap = 1024u;
  constexpr uint32_t kPoolBytes = 64u * 1024u;
  constexpr uint32_t kCursors = 16u;
  constexpr uint32_t kFrames = 128u;

  std::vector<uint8_t> ringMem(sizeof(DxcaSharedControlRingHeader) + kRingCap, 0u);
  std::vector<uint8_t> pool(kPoolBytes, 0u);
  auto* pcm16 = reinterpret_cast<int16_t*>(pool.data());
  for (uint32_t i = 0u; i < 4096u; ++i) {
    pcm16[i] = static_cast<int16_t>(std::sin(0.04 * static_cast<double>(i)) * 12000.0);
  }
  std::vector<DxcaSharedCursorSlot> cursors(kCursors);
  auto* hdr = reinterpret_cast<DxcaSharedControlRingHeader*>(ringMem.data());
  hdr->magic = DXCA_CONTROL_RING_MAGIC;
  hdr->abiVersion = DXCA_ABI_VERSION;
  hdr->capacityBytes = kRingCap;
  hdr->doorbellState = DXCA_DOORBELL_AWAKE;
  uint8_t* ringData = reinterpret_cast<uint8_t*>(hdr + 1);

  DxcaSessionCreateDesc desc{};
  desc.config.abiVersion = DXCA_ABI_VERSION;
  desc.config.periodFrames = kFrames;
  desc.config.sampleRate = 48000u;
  desc.config.maxVoices = 16u;
  desc.config.eaxEnabled = 1u;
  desc.config.asyncSubmitEnabled = 1u;
  desc.controlRingBytes = static_cast<uint32_t>(ringMem.size());
  desc.pcmPoolBytes = kPoolBytes;
  desc.cursorSlotCount = kCursors;

  auto session = dxca::runtime::AudioSession::createSteppable(desc, ringMem.data(), pool.data(),
                                                              cursors.data(), nullptr);
  if (!session) {
    std::fprintf(stderr, "L1: AudioSession::createSteppable failed\n");
    return false;
  }

  uint32_t seq = 1u;
  auto pushPkt = [&](uint16_t opcode, uint32_t vid, const void* payload, uint32_t bytes) -> bool {
    if (!dxca::generated::system_guards::validateBridgePacketPayload(bytes, 256u)) {
      return false;
    }
    for (int retry = 0; retry < 3; ++retry) {
      const uint64_t w = __atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED);
      const uint64_t r = __atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE);
      const auto plan = dxca::protocol::planPeControlWrite(kRingCap, r, w, bytes);
      if (plan.ok) {
        if (plan.mode == dxca::protocol::PeWriteMode::WrapNop) {
          DxcaControlPacketHeader nop{};
          nop.opcode = DXCA_CMD_NOP;
          nop.payloadBytes = plan.nopPayloadBytes;
          std::memcpy(&ringData[w % kRingCap], &nop, sizeof(nop));
          hits.hit("l1_ring_wrap_nop");
        }
        DxcaControlPacketHeader pkt{};
        pkt.opcode = opcode;
        pkt.payloadBytes = bytes;
        pkt.voiceId = vid;
        pkt.sequenceId = seq++;
        std::memcpy(&ringData[plan.pktRingPos], &pkt, sizeof(pkt));
        if (payload && bytes > 0u) {
          std::memcpy(&ringData[plan.pktRingPos + sizeof(pkt)], payload, bytes);
        }
        __atomic_store_n(&hdr->writeOffset, plan.nextWrite, __ATOMIC_SEQ_CST);
        return true;
      }
      session->stepControlOnce();
    }
    return false;
  };

  std::vector<float> stereo(kFrames * 2u, 0.0f);
  uint64_t prevEpoch = 0ull;
  gRtViolations.store(0u, std::memory_order_relaxed);
  dxca::rt::setViolationHandler(&onRtViolation);

  for (uint32_t step = 0u; step < 300u; ++step) {
    const uint32_t vid = 1u + rng.range(0u, 6u);
    const uint32_t bid = 1u + rng.range(0u, 4u);
    switch (rng.range(0u, 9u)) {
      case 0u:
        pushPkt(DXCA_CMD_VOICE_CREATE, vid, nullptr, 0u);
        hits.hit("l1_voice_create");
        break;
      case 1u: {
        DxcaCmdBufferDataPayload bd{};
        bd.bufferId = bid;
        bd.format = DXCA_FMT_MONO16;
        bd.sampleRate = 48000u;
        bd.poolOffset = 0u;
        bd.byteLength = 4096u;
        pushPkt(DXCA_CMD_BUFFER_DATA, 0u, &bd, sizeof(bd));
        hits.hit("l1_buf_upload");
        break;
      }
      case 2u: {
        DxcaCmdVoiceBufferPayload vb{bid, 0u, 0u, 0u, 0u, 0u};
        pushPkt(rng.coin(1u, 2u) ? DXCA_CMD_VOICE_SET_BUFFER : DXCA_CMD_VOICE_QUEUE_BUFFER, vid,
                &vb, sizeof(vb));
        break;
      }
      case 3u: {
        DxcaCmdVoiceParamsPayload vp{};
        vp.gain = rng.genAdversarialFloat(0.0f, 4.0f);
        vp.pitch = rng.genAdversarialFloat(0.25f, 4.0f);
        vp.pan = rng.genAdversarialFloat(-1.0f, 1.0f);
        vp.looping = rng.coin(1u, 2u) ? 1u : 0u;
        vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_PAN | DXCA_VPARAM_LOOPING;
        pushPkt(DXCA_CMD_VOICE_SET_PARAMS, vid, &vp, sizeof(vp));
        break;
      }
      case 4u:
        pushPkt(DXCA_CMD_VOICE_PLAY, vid, nullptr, 0u);
        break;
      case 5u:
        pushPkt(rng.coin(1u, 2u) ? DXCA_CMD_VOICE_PAUSE : DXCA_CMD_VOICE_STOP, vid, nullptr, 0u);
        break;
      case 6u:
        pushPkt(DXCA_CMD_VOICE_DELETE, vid, nullptr, 0u);
        break;
      case 7u: {
        DxcaCmdBufferDeletePayload del{bid, 0u};
        pushPkt(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del));
        break;
      }
      default: {
        session->stepControlOnce();
        {
          dxca::rt::ScopedRtScope rtScope;
          session->stepRenderBlock(stereo.data(), kFrames, 48000u);
        }
        for (float s : stereo) {
          if (!std::isfinite(s)) {
            std::fprintf(stderr, "L1: non-finite stereo sample at step %u\n", step);
            dxca::rt::setViolationHandler(nullptr);
            return false;
          }
        }
        const uint64_t ep = session->completedRenderEpoch();
        if (ep < prevEpoch) {
          std::fprintf(stderr, "L1: render epoch regressed %llu < %llu\n",
                       static_cast<unsigned long long>(ep),
                       static_cast<unsigned long long>(prevEpoch));
          dxca::rt::setViolationHandler(nullptr);
          return false;
        }
        prevEpoch = ep;
        hits.hit("l1_rt_render");
        break;
      }
    }
  }
  dxca::rt::setViolationHandler(nullptr);
  if (gRtViolations.load(std::memory_order_relaxed) != 0u) {
    std::fprintf(stderr, "L1: RtGuard violations=%u\n", gRtViolations.load());
    return false;
  }

  // 1b. SystemGuards bridge properties across 2048 adversarial tuples.
  for (uint32_t i = 0u; i < 2048u; ++i) {
    const uint32_t rc = rng.genAdversarialU32(8u);
    const bool isOpen = rng.coin(1u, 2u);
    const bool acq = rng.coin(1u, 2u);
    const auto sr = dxca::generated::system_guards::stepBridgeSessionRef(rc, isOpen, acq);
    if (sr.shouldCreate && sr.shouldDestroy) {
      std::fprintf(stderr, "L1: session ref created and destroyed simultaneously\n");
      return false;
    }
    const auto att = dxca::generated::system_guards::computeFocusAttenMilli(
        rng.coin(1u, 2u), rng.genAdversarialU32(2000u), rng.coin(1u, 2u), rng.coin(1u, 2u));
    if (att > 1000u) {
      std::fprintf(stderr, "L1: focus attenuation > 1000\n");
      return false;
    }
    const auto mach = dxca::generated::system_guards::planMachRtPolicy(
        rng.coin(1u, 2u), rng.genAdversarialI32(-30, 30), rng.genAdversarialU32(100000u),
        rng.genAdversarialU32(1000u), rng.genAdversarialU32(1000u));
    if (mach.clampedRelPrio < -15 || mach.clampedRelPrio > 0) {
      std::fprintf(stderr, "L1: Mach relPrio out of [-15,0]\n");
      return false;
    }
    if (mach.useRt && !(1ull <= mach.compTicks && mach.compTicks <= mach.constraintTicks &&
                        mach.constraintTicks <= mach.periodTicks)) {
      std::fprintf(stderr, "L1: Mach RT invariant violated\n");
      return false;
    }
    const uint64_t needB = rng.genAdversarialU64(128ull * 1024ull * 1024ull);
    const uint64_t capB = rng.genAdversarialU64(128ull * 1024ull * 1024ull);
    const bool hasOut = rng.coin(1u, 2u);
    const uint32_t cls = dxca::generated::system_guards::classifyBridgeTtsSynthOut(
        needB, 64ull * 1024ull * 1024ull, hasOut, capB);
    if (cls == 0u && needB > 0ull &&
        (!hasOut || capB < needB || needB > 64ull * 1024ull * 1024ull)) {
      std::fprintf(stderr, "L1: TTS synth out ok on unsafe buffer\n");
      return false;
    }
  }
  hits.hit("l1_bridge_guards");
  return true;
}

// ============================================================================
// L2: Binary Parsers & Config 4-Tier Precedence
// ============================================================================
struct MapEnvLookup final : dxca::config::EnvLookup {
  std::map<std::string, std::string> vars{};
  const char* get(const char* name) const override {
    auto it = vars.find(name);
    return (it == vars.end()) ? nullptr : it->second.c_str();
  }
};

bool huntLayer2ParsersAndConfig(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  // 2a. DXHR v2 HRIR loader + adversarial angle sampling.
  const auto seed = dxca::fuzz::seedDxhrV2();
  const auto tableSpan = std::span<const uint8_t>(seed.data() + 9u, seed.size() - 9u);
  auto tbl = dxca::runtime::loadHrirTableFromSpan(tableSpan, 48000u);
  if (!tbl) {
    std::fprintf(stderr, "L2: valid DXHR v2 seed rejected\n");
    return false;
  }
  for (uint32_t i = 0u; i < 512u; ++i) {
    dxca::dsp::HrirEntry interp{};
    dxca::dsp::sampleHrirPair(*tbl, rng.genAdversarialFloat(-720.0f, 720.0f),
                              rng.genAdversarialFloat(-180.0f, 180.0f), interp);
    if (interp.delayL >= tbl->taps || interp.delayR >= tbl->taps) {
      std::fprintf(stderr, "L2: HRIR delay tap OOB\n");
      return false;
    }
    for (uint32_t k = 0u; k < tbl->taps; ++k) {
      if (!std::isfinite(interp.left[k]) || !std::isfinite(interp.right[k])) {
        std::fprintf(stderr, "L2: HRIR non-finite tap\n");
        return false;
      }
    }
  }
  hits.hit("l2_hrir_adversarial");

  // 2b. XWMA cumulative-byte monotonicity & overflow-free bounds.
  for (uint32_t i = 0u; i < 512u; ++i) {
    const uint32_t pktCount = rng.range(1u, 16u);
    std::vector<uint32_t> cum(pktCount);
    uint32_t acc = 0u;
    const bool forceCorrupt = rng.coin(1u, 3u);
    for (uint32_t p = 0u; p < pktCount; ++p) {
      acc += rng.range(0u, 4096u);
      cum[p] = acc;
    }
    if (forceCorrupt && pktCount >= 2u) {
      cum[pktCount - 1u] = cum[0] > 0u ? (cum[0] - 1u) : (dxca::xaudio2::kMaxXwmaDecodedBytes + 1u);
    }
    dxca::xaudio2::XwmaBufferMeta meta{cum.data(), pktCount};
    const uint16_t blk = static_cast<uint16_t>(rng.range(0u, 2048u));
    const uint32_t audioBytes = rng.range(0u, 16384u);
    uint32_t outExp = 0u;
    const bool ok = dxca::xaudio2::validateXwmaBuffer(&meta, audioBytes, blk, &outExp);
    if (ok) {
      if (blk == 0u || static_cast<uint64_t>(pktCount) * blk < audioBytes ||
          outExp > dxca::xaudio2::kMaxXwmaDecodedBytes) {
        std::fprintf(stderr, "L2: XWMA accepted invalid buffer\n");
        return false;
      }
      hits.hit("l2_xwma_accept");
    } else {
      hits.hit("l2_xwma_reject");
    }
  }

  // 2c. Config 4-tier precedence (ENV > APP > GLOBAL > DEFAULT) across random combos.
  namespace fs = std::filesystem;
  const fs::path tmpConf = fs::temp_directory_path() / "dxca_pbt_4tier.conf";
  for (uint32_t i = 0u; i < 128u; ++i) {
    const bool hasGlob = rng.coin(1u, 2u);
    const bool hasApp = rng.coin(1u, 2u);
    const bool hasEnv = rng.coin(1u, 2u);
    const uint32_t globVal = 64u * rng.range(1u, 16u);
    const uint32_t appVal = 64u * rng.range(1u, 16u);
    const uint32_t envVal = 64u * rng.range(1u, 16u);
    {
      std::ofstream out(tmpConf);
      out << "[default]\n";
      if (hasGlob) out << "period_frames = " << globVal << "\n";
      out << "[app:testgame.exe]\n";
      if (hasApp) out << "period_frames = " << appVal << "\n";
    }
    MapEnvLookup env{};
    env.vars["DXCA_CONFIG"] = tmpConf.string();
    if (hasEnv) {
      env.vars["DXCA_PERIOD_FRAMES"] = std::to_string(envVal);
    }
    const auto resolved = dxca::config::resolveRuntimeConfig("/tmp/testgame.exe", "", env);
    const uint32_t expected = hasEnv ? envVal : (hasApp ? appVal : (hasGlob ? globVal : 256u));
    if (resolved.pod.periodFrames != expected) {
      std::fprintf(stderr, "L2: config 4-tier mismatch got=%u expected=%u\n",
                   resolved.pod.periodFrames, expected);
      fs::remove(tmpConf);
      return false;
    }
  }
  fs::remove(tmpConf);
  hits.hit("l2_config_4tier");
  return true;
}

// ============================================================================
// L3: Hard-RT DSP (MixerRt + EfxDspRt + HrirTable + RtGuard)
// ============================================================================
bool huntLayer3HardRtDsp(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  auto mixer = std::make_unique<dxca::dsp::MixerRt>();
  mixer->reset();
  dxca::dsp::HrirTable kemar{};
  dxca::dsp::buildDefaultKemarTable(48000u, kemar);
  mixer->setDefaultKemarTable(&kemar);
  mixer->setHrtfMode(1u);
  mixer->setHrtfProfile(DXCA_HRTF_PROFILE_KEMAR);

  std::array<float, 256u * 2u> pcm{};
  for (size_t i = 0u; i < 256u; ++i) {
    const float v = std::sin(0.08f * static_cast<float>(i)) * 0.4f;
    pcm[i * 2u] = v;
    pcm[i * 2u + 1u] = -v;
  }
  dxca::dsp::RtBufferView bv{};
  bv.interleavedSamples = pcm.data();
  bv.frameCount = 256u;
  bv.channels = 2u;
  bv.sampleRate = 48000u;
  bv.byteSize = static_cast<uint32_t>(pcm.size() * sizeof(float));
  bv.bytesPerFrame = 8u;
  bv.valid = 1u;
  {
    dxca::dsp::RtCommand bind{};
    bind.op = dxca::dsp::RtOp::BindBuffer;
    bind.argU32 = 1u;
    bind.bufferView = bv;
    (void)mixer->tryPushCommand(bind);
  }

  std::array<DxcaSharedCursorSlot, 16u> cursors{};
  std::array<float, 128u * 2u> outStereo{};
  gRtViolations.store(0u, std::memory_order_relaxed);
  dxca::rt::setViolationHandler(&onRtViolation);

  for (uint32_t step = 0u; step < 256u; ++step) {
    const uint32_t vid = 1u + rng.range(0u, 4u);
    dxca::dsp::RtCommand cmd{};
    cmd.voiceId = vid;
    const uint32_t op = rng.range(0u, 8u);
    if (op == 0u) {
      cmd.op = dxca::dsp::RtOp::VoiceCreate;
      (void)mixer->tryPushCommand(cmd);
    } else if (op == 1u) {
      cmd.op = dxca::dsp::RtOp::VoiceSetStaticBuffer;
      cmd.argU32 = 1u;
      (void)mixer->tryPushCommand(cmd);
    } else if (op == 2u) {
      cmd.op = dxca::dsp::RtOp::VoiceSetParams;
      cmd.voiceParams.gain = rng.genAdversarialFloat(0.0f, 2.0f);
      cmd.voiceParams.pitch = rng.genAdversarialFloat(0.25f, 4.0f);
      cmd.voiceParams.pos[0] = rng.genAdversarialFloat(-50.0f, 50.0f);
      cmd.voiceParams.pos[1] = rng.genAdversarialFloat(-50.0f, 50.0f);
      cmd.voiceParams.pos[2] = rng.genAdversarialFloat(-50.0f, 50.0f);
      cmd.voiceParams.looping = 1u;
      cmd.voiceParams.paramMask =
          DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_POSITION | DXCA_VPARAM_LOOPING;
      (void)mixer->tryPushCommand(cmd);
    } else if (op == 3u) {
      cmd.op = dxca::dsp::RtOp::SetEfxEffect;
      cmd.efxEffect.effectId = 1u;
      cmd.efxEffect.effectType = rng.range(0u, 13u);
      cmd.efxEffect.density = rng.genAdversarialFloat(0.0f, 1.0f);
      cmd.efxEffect.diffusion = rng.genAdversarialFloat(0.0f, 1.0f);
      cmd.efxEffect.gain = rng.genAdversarialFloat(0.0f, 1.0f);
      cmd.efxEffect.gainHf = rng.genAdversarialFloat(0.0f, 1.0f);
      cmd.efxEffect.gainLf = rng.genAdversarialFloat(0.0f, 1.0f);
      cmd.efxEffect.decayTime = rng.genAdversarialFloat(0.1f, 20.0f);
      cmd.efxEffect.decayHfRatio = rng.genAdversarialFloat(0.1f, 2.0f);
      cmd.efxEffect.reflectionsGain = rng.genAdversarialFloat(0.0f, 3.0f);
      cmd.efxEffect.reflectionsDelay = rng.genAdversarialFloat(0.0f, 0.3f);
      cmd.efxEffect.lateReverbGain = rng.genAdversarialFloat(0.0f, 10.0f);
      cmd.efxEffect.lateReverbDelay = rng.genAdversarialFloat(0.0f, 0.1f);
      cmd.efxEffect.airAbsorptionGainHf = rng.genAdversarialFloat(0.89f, 1.0f);
      (void)mixer->tryPushCommand(cmd);
      hits.hit("l3_efx_mutate");
    } else if (op == 4u) {
      cmd.op = dxca::dsp::RtOp::SetEfxSlot;
      cmd.efxSlot.slotId = 1u;
      cmd.efxSlot.effectId = 1u;
      cmd.efxSlot.gain = rng.genAdversarialFloat(0.0f, 1.0f);
      (void)mixer->tryPushCommand(cmd);
      cmd.op = dxca::dsp::RtOp::VoiceSetEfx;
      cmd.voiceEfx.auxSlotId[0] = 1u;
      cmd.voiceEfx.updateMask = 0x2u;
      (void)mixer->tryPushCommand(cmd);
    } else if (op == 5u) {
      cmd.op = dxca::dsp::RtOp::VoicePlay;
      (void)mixer->tryPushCommand(cmd);
    } else if (op == 6u) {
      mixer->setHeadTrackQuaternion(
          rng.genAdversarialFloat(-1.0f, 1.0f), rng.genAdversarialFloat(-1.0f, 1.0f),
          rng.genAdversarialFloat(-1.0f, 1.0f), rng.genAdversarialFloat(-1.0f, 1.0f));
    } else {
      {
        dxca::rt::ScopedRtScope rtScope;
        mixer->renderBlock(outStereo.data(), 128u, 48000u, cursors.data(),
                           static_cast<uint32_t>(cursors.size()));
      }
      for (float s : outStereo) {
        if (!std::isfinite(s)) {
          std::fprintf(stderr, "L3: MixerRt non-finite output at step %u\n", step);
          dxca::rt::setViolationHandler(nullptr);
          return false;
        }
      }
      hits.hit("l3_rt_dsp_render");
    }
  }
  dxca::rt::setViolationHandler(nullptr);
  if (gRtViolations.load(std::memory_order_relaxed) != 0u) {
    std::fprintf(stderr, "L3: MixerRt RtGuard violations=%u\n", gRtViolations.load());
    return false;
  }
  return true;
}

// ============================================================================
// L4: Upper Frontend Guard Modules (WasapiGuards, Xa2Guards, PeripheralGuards, AVRT)
// ============================================================================
bool huntLayer4FrontendGuards(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  for (uint32_t i = 0u; i < 2048u; ++i) {
    // WasapiGuards
    const uint32_t bufF = rng.genAdversarialU32(4096u);
    const uint32_t padF = rng.genAdversarialU32(4096u);
    const uint32_t reqF = rng.genAdversarialU32(4096u);
    const uint32_t wrCur = rng.genAdversarialU32(4096u);
    const auto wg = dxca::generated::wasapi_guards::planWasapiRenderGetBuffer(
        true, false, true, bufF, padF, reqF, wrCur);
    if (wg.code == 0u && bufF > 0u && wg.useDirectRing &&
        static_cast<uint64_t>(wrCur % bufF) + wg.lockFrames > bufF) {
      std::fprintf(stderr, "L4: WASAPI direct slice OOB\n");
      return false;
    }
    const auto wr = dxca::generated::wasapi_guards::planWasapiRenderRelease(
        true, true, reqF, reqF, bufF > 0u ? (wrCur % bufF) : 0u, 0u, bufF, 0ull, 0ull);
    if (wr.code == 0u && wr.tailFrames + wr.headFrames != reqF) {
      std::fprintf(stderr, "L4: WASAPI release split sum mismatch\n");
      return false;
    }
    const uint32_t stepCount = std::max<uint32_t>(1u, rng.range(1u, 128u));
    const uint32_t curStep = rng.range(0u, stepCount);
    const uint32_t nxtStep =
        dxca::generated::wasapi_guards::stepWasapiVolumeStep(curStep, stepCount, rng.coin(1u, 2u));
    if (nxtStep >= stepCount) {
      std::fprintf(stderr, "L4: WASAPI volume step OOB\n");
      return false;
    }

    // Xa2Guards
    const uint32_t playBegin = rng.genAdversarialU32(4096u);
    const uint32_t playLen = rng.genAdversarialU32(4096u);
    const uint32_t loopBegin = rng.genAdversarialU32(4096u);
    const uint32_t loopLen = rng.genAdversarialU32(4096u);
    const uint32_t loopCount = rng.genAdversarialU32(300u);
    const uint32_t totalF = rng.genAdversarialU32(4096u);
    const auto xbr = dxca::generated::xa2_guards::validateXa2BufferRange(
        totalF, playBegin, playLen, loopBegin, loopLen, loopCount);
    if (xbr.valid && static_cast<uint64_t>(playBegin) + xbr.effPlayFrames > totalF) {
      std::fprintf(stderr, "L4: XA2 buffer range OOB\n");
      return false;
    }
    const uint32_t opEv = dxca::generated::xa2_guards::selectXa2OpSetCommitEvent(
        rng.coin(1u, 2u), rng.coin(1u, 2u), rng.coin(1u, 2u));
    if (opEv > 3u) {
      std::fprintf(stderr, "L4: XA2 opset event out of range\n");
      return false;
    }

    // PeripheralGuards (Win32 XACT_STATE_PLAYING=0x08, XACT_STATE_PAUSED=0x40)
    const auto pause1 = dxca::generated::peripheral_guards::stepXactPlaybackPause(8u, true);
    const auto pause2 = dxca::generated::peripheral_guards::stepXactPlaybackPause(
        static_cast<uint32_t>(pause1.nextState), false);
    if (!pause1.shouldEmit || pause1.nextState != 64u || !pause2.shouldEmit ||
        pause2.nextState != 8u) {
      std::fprintf(stderr, "L4: XACT pause/resume roundtrip failed\n");
      return false;
    }
    const uint32_t maxV = std::max<uint32_t>(1u, rng.range(1u, 32u));
    const auto ds = dxca::generated::peripheral_guards::selectDmusSegmentSlot(
        rng.coin(1u, 2u), rng.genAdversarialU32(64u), maxV);
    if (ds.slot >= maxV) {
      std::fprintf(stderr, "L4: DMusic segment slot OOB\n");
      return false;
    }
    const uint32_t spN = rng.range(0u, 16u);
    const auto spUp = dxca::generated::peripheral_guards::stepSapiPauseCount(spN, true);
    const auto spDn = dxca::generated::peripheral_guards::stepSapiPauseCount(
        static_cast<uint32_t>(spUp.nextCount), false);
    if (spDn.nextCount != spN) {
      std::fprintf(stderr, "L4: SAPI pause/resume refcount mismatch\n");
      return false;
    }
    const auto cClamp = dxca::generated::peripheral_guards::clampConfigU32(
        rng.genAdversarialI64(-1000, 500000), 64u, 2048u);
    if (cClamp.clamped < 64u || cClamp.clamped > 2048u) {
      std::fprintf(stderr, "L4: config clamp OOB\n");
      return false;
    }
  }
  hits.hit("l4_all_guard_modules");
  return true;
}

// ============================================================================
// L5: Host Backends (HeadTracker SeqLock concurrency, CoreMIDI, MacosTts)
// ============================================================================
bool huntLayer5HostBackends(dxca::test::SplitMix64& rng, dxca::test::ScenarioHits& hits) {
  // 5a. Multi-thread SeqLock stress on real HeadTracker with adversarial NaN/0-norm quaternions.
  dxca::coreaudio::HeadTracker tracker;
  std::atomic<bool> stop{false};
  std::atomic<bool> badRead{false};

  auto readerFn = [&]() {
    while (!stop.load(std::memory_order_acquire)) {
      float w = 0.0f, x = 0.0f, y = 0.0f, z = 0.0f;
      tracker.getQuaternion(w, x, y, z);
      const float normSq = w * w + x * x + y * y + z * z;
      if (!std::isfinite(w) || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
          std::fabs(normSq - 1.0f) > 1.0e-2f) {
        badRead.store(true, std::memory_order_release);
        return;
      }
    }
  };

  std::thread r1(readerFn);
  std::thread r2(readerFn);
  for (uint32_t i = 0u; i < 4000u; ++i) {
    tracker.setSyntheticQuaternionForTest(
        rng.genAdversarialFloat(-2.0f, 2.0f), rng.genAdversarialFloat(-2.0f, 2.0f),
        rng.genAdversarialFloat(-2.0f, 2.0f), rng.genAdversarialFloat(-2.0f, 2.0f));
    if ((i & 255u) == 0u) {
      tracker.recenter();
    }
  }
  stop.store(true, std::memory_order_release);
  r1.join();
  r2.join();
  if (badRead.load(std::memory_order_acquire)) {
    std::fprintf(stderr,
                 "L5: HeadTracker SeqLock produced non-finite or unnormalized quaternion\n");
    return false;
  }
  hits.hit("l5_headtracker_seqlock");

  // 5b. CoreMIDI Out short-message encoding across all 256 status bytes + random payloads.
  for (uint32_t st = 0u; st < 256u; ++st) {
    const uint32_t msg = st | (rng.nextU64() & 0xFFFF00u);
    uint8_t out[3] = {0u, 0u, 0u};
    const uint32_t len = dxca::coreaudio::CoreMidiOutput::encodeShortMsgBytes(msg, out);
    if (len > 3u) {
      std::fprintf(stderr, "L5: CoreMidiOutput short msg len > 3\n");
      return false;
    }
    if ((len >= 2u && (out[1] & 0x80u) != 0u) || (len >= 3u && (out[2] & 0x80u) != 0u)) {
      std::fprintf(stderr, "L5: CoreMidiOutput data byte high bit set\n");
      return false;
    }
  }
  hits.hit("l5_coremidi_encode");

  // 5c. MacosTtsEngine offline tone backend with adversarial parameters & arbitrary bytes.
  dxca::coreaudio::MacosTtsEngine tts;
  for (uint32_t i = 0u; i < 32u; ++i) {
    dxca::coreaudio::TtsSynthRequest req{};
    const auto raw = rng.genBytes(0u, 48u);
    req.textUtf8.assign(reinterpret_cast<const char*>(raw.data()), raw.size());
    req.rate = rng.genAdversarialI32(-50, 50);
    req.pitch = rng.genAdversarialI32(-50, 50);
    req.volume = rng.genAdversarialU32(500u);
    req.backend = DXCA_TTS_BACKEND_TONE;
    req.allowFallback = false;
    const auto res = tts.synthesize(req);
    if (!res.ok || res.sampleRate < 8000u || res.sampleRate > 192000u) {
      std::fprintf(stderr, "L5: MacosTtsEngine tone synthesis failed or bad sampleRate\n");
      return false;
    }
  }
  hits.hit("l5_tts_tone");
  return true;
}

}  // namespace

int main() {
  if (!testShrinkerSelfCheck()) {
    return 1;
  }

  dxca::test::SplitMix64 rng(kSeed);
  dxca::test::ScenarioHits hits;

  if (!huntLayer1TransportAndBridge(rng, hits)) return 1;
  if (!huntLayer2ParsersAndConfig(rng, hits)) return 1;
  if (!huntLayer3HardRtDsp(rng, hits)) return 1;
  if (!huntLayer4FrontendGuards(rng, hits)) return 1;
  if (!huntLayer5HostBackends(rng, hits)) return 1;

  if (!hits.requireAll({
          "l1_voice_create",
          "l1_buf_upload",
          "l1_rt_render",
          "l1_bridge_guards",
          "l2_hrir_adversarial",
          "l2_xwma_accept",
          "l2_xwma_reject",
          "l2_config_4tier",
          "l3_efx_mutate",
          "l3_rt_dsp_render",
          "l4_all_guard_modules",
          "l5_headtracker_seqlock",
          "l5_coremidi_encode",
          "l5_tts_tone",
      })) {
    return 1;
  }

  std::printf("domain_stateful_pbt_spec ok: 5 layers (L1..L5) + shrinkTrace self-check passed\n");
  return 0;
}
