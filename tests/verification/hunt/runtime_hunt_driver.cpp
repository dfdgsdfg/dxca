#include "asio/asio_core.hpp"
#include "dxca/runtime/audio_session.hpp"
#include "dxca/rt_guard.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr uint32_t kRingCap = 512u;
constexpr uint32_t kPoolBytes = 64u * 1024u;
constexpr uint32_t kCursors = 8u;
constexpr uint32_t kRenderFrames = 256u;
constexpr uint32_t kSampleRate = 48000u;

std::atomic<uint32_t> gRtViolations{0u};

void onRtViolation(std::size_t) {
  gRtViolations.fetch_add(1u, std::memory_order_relaxed);
}

struct HuntProducer {
  DxcaSharedControlRingHeader* hdr = nullptr;
  uint8_t* data = nullptr;
  dxca::runtime::AudioSession* session = nullptr;
  uint32_t cap = kRingCap;
  uint32_t seq = 1u;
  uint64_t wakesActual = 0u;
  uint64_t wakesEager = 0u;
  uint64_t ringWraps = 0u;
  uint64_t wrapPad8bHits = 0u;
  uint64_t ringStalls = 0u;
  uint64_t packetsSent = 0u;

  bool submit(uint16_t opcode, uint32_t voiceId, const void* payload, uint32_t payloadBytes) {
    const uint32_t mask = cap - 1u;
    const uint32_t totalBytes =
        static_cast<uint32_t>(sizeof(DxcaControlPacketHeader)) + payloadBytes;

    for (int attempt = 0; attempt < 2; ++attempt) {
      uint64_t w = __atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED);
      const uint64_t r = __atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE);
      const uint32_t used = static_cast<uint32_t>(w - r);
      const uint32_t contig = cap - static_cast<uint32_t>(w & mask);
      const uint32_t need = (contig < totalBytes) ? (contig + totalBytes) : totalBytes;
      if ((cap - used) >= need) {
        if (contig < totalBytes) {
          ++ringWraps;
          if (contig >= sizeof(DxcaControlPacketHeader)) {
            DxcaControlPacketHeader nop{};
            nop.opcode = DXCA_CMD_NOP;
            nop.payloadBytes = contig - static_cast<uint32_t>(sizeof(DxcaControlPacketHeader));
            std::memcpy(&data[w & mask], &nop, sizeof(nop));
          } else {
            ++wrapPad8bHits;
          }
          w += contig;
        } else if ((w & mask) + totalBytes == cap) {
          ++ringWraps;
        }

        DxcaControlPacketHeader pkt{};
        pkt.opcode = opcode;
        pkt.payloadBytes = payloadBytes;
        pkt.voiceId = voiceId;
        pkt.sequenceId = seq++;
        std::memcpy(&data[w & mask], &pkt, sizeof(pkt));
        if (payload && payloadBytes > 0u) {
          std::memcpy(&data[(w + sizeof(pkt)) & mask], payload, payloadBytes);
        }
        __atomic_store_n(&hdr->writeOffset, w + totalBytes, __ATOMIC_RELEASE);
        ++packetsSent;
        ++wakesEager;
        if (__atomic_load_n(&hdr->doorbellState, __ATOMIC_SEQ_CST) != DXCA_DOORBELL_AWAKE) {
          ++wakesActual;
          session->wakeControlFromSleep();
        }
        return true;
      }
      ++ringStalls;
      session->stepControlOnce();
    }
    return false;
  }
};

std::vector<std::string> splitTokens(const std::string& line) {
  std::vector<std::string> out;
  std::string cur;
  for (char ch : line) {
    if (ch == ',' || ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
      if (!cur.empty()) {
        out.push_back(cur);
        cur.clear();
      }
    } else {
      cur.push_back(ch);
    }
  }
  if (!cur.empty()) {
    out.push_back(cur);
  }
  return out;
}

std::vector<uint8_t> makePcmPool() {
  std::vector<uint8_t> pool(kPoolBytes, 0u);
  auto* dst = reinterpret_cast<int16_t*>(pool.data());
  for (uint32_t i = 0u; i < 4096u; ++i) {
    dst[i] = static_cast<int16_t>(
        std::sin(2.0 * 3.14159265358979323846 * 330.0 * static_cast<double>(i) / 48000.0) *
        14000.0);
  }
  return pool;
}

std::string evalRingWrap(const std::vector<std::string>& sched, const std::vector<uint8_t>& pool) {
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
  desc.config.maxVoices = 16u;
  desc.config.eaxEnabled = 1u;
  desc.config.asyncSubmitEnabled = 1u;
  desc.controlRingBytes = static_cast<uint32_t>(ringMem.size());
  desc.pcmPoolBytes = static_cast<uint32_t>(pool.size());
  desc.cursorSlotCount = kCursors;

  auto session = dxca::runtime::AudioSession::createSteppable(
      desc, ringMem.data(), const_cast<uint8_t*>(pool.data()), cursorTable.data(), nullptr);
  if (!session) {
    return "{\"valid\":false,\"excess\":0}\n";
  }

  HuntProducer prod{hdr, ringData, session.get()};
  prod.submit(DXCA_CMD_VOICE_CREATE, 1u, nullptr, 0u);
  session->stepControlOnce();

  std::vector<float> stereo(kRenderFrames * 2u, 0.0f);
  bool allFinite = true;
  bool submitOk = true;
  uint32_t rtViol = 0u;

  for (const auto& act : sched) {
    if (act == "write_small") {
      DxcaCmdBufferDeletePayload del{7u, 0u};
      submitOk = submitOk && prod.submit(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del));
    } else if (act == "write_efx") {
      DxcaCmdEfxEffectPayload eff{};
      eff.effectId = 1u;
      eff.effectType = DXCA_EFX_EFFECT_EAXREVERB;
      eff.density = 1.0f;
      eff.diffusion = 0.9f;
      eff.gain = 0.4f;
      eff.gainHf = 0.8f;
      eff.gainLf = 1.0f;
      eff.decayTime = 1.5f;
      eff.decayHfRatio = 0.8f;
      eff.lateReverbGain = 1.0f;
      eff.lateReverbDelay = 0.01f;
      submitOk = submitOk && prod.submit(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff));
    } else if (act == "write_params") {
      DxcaCmdVoiceParamsPayload vp{};
      vp.gain = 0.5f;
      vp.pitch = 1.0f;
      vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH;
      submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_SET_PARAMS, 1u, &vp, sizeof(vp));
    } else if (act == "drain") {
      session->stepControlOnce();
    } else if (act == "sleep") {
      (void)session->tryEnterControlSleep(nullptr, nullptr);
    } else if (act == "render") {
      gRtViolations.store(0u, std::memory_order_relaxed);
      {
        dxca::rt::ScopedRtScope rtScope;
        session->stepRenderBlock(stereo.data(), kRenderFrames, kSampleRate);
      }
      rtViol += gRtViolations.load(std::memory_order_acquire);
      for (float s : stereo) {
        if (!std::isfinite(s) || std::fabs(s) > 1.05f) {
          allFinite = false;
        }
      }
    }
  }

  session->stepControlOnce();
  const uint64_t r = __atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE);
  const uint64_t w = __atomic_load_n(&hdr->writeOffset, __ATOMIC_ACQUIRE);
  const uint64_t dropped = session->droppedPacketCount();
  const bool valid = submitOk && allFinite && (rtViol == 0u) && (dropped == 0u) && (r == w);
  const uint64_t savedWakes =
      (prod.wakesEager >= prod.wakesActual) ? (prod.wakesEager - prod.wakesActual) : 0u;
  const uint64_t excess = savedWakes + prod.wrapPad8bHits * 4u + prod.ringStalls * 2u;

  std::ostringstream oss;
  oss << "{\"valid\":" << (valid ? "true" : "false") << ",\"excess\":" << excess
      << ",\"wakes_actual\":" << prod.wakesActual << ",\"wakes_eager\":" << prod.wakesEager
      << ",\"ring_wraps\":" << prod.ringWraps << ",\"wrap_pad_8b\":" << prod.wrapPad8bHits
      << ",\"ring_stalls\":" << prod.ringStalls << ",\"packets\":" << prod.packetsSent
      << ",\"dropped\":" << dropped << "}\n";
  return oss.str();
}

std::string evalEpochEfx(const std::vector<std::string>& sched, const std::vector<uint8_t>& pool) {
  std::vector<uint8_t> ringMem(sizeof(DxcaSharedControlRingHeader) + 2048u, 0u);
  std::vector<DxcaSharedCursorSlot> cursorTable(kCursors);
  auto* hdr = reinterpret_cast<DxcaSharedControlRingHeader*>(ringMem.data());
  hdr->magic = DXCA_CONTROL_RING_MAGIC;
  hdr->abiVersion = DXCA_ABI_VERSION;
  hdr->capacityBytes = 2048u;
  uint8_t* ringData = reinterpret_cast<uint8_t*>(hdr + 1);

  DxcaSessionCreateDesc desc{};
  desc.config.abiVersion = DXCA_ABI_VERSION;
  desc.config.periodFrames = kRenderFrames;
  desc.config.sampleRate = kSampleRate;
  desc.config.maxVoices = 16u;
  desc.config.eaxEnabled = 1u;
  desc.config.asyncSubmitEnabled = 1u;
  desc.controlRingBytes = static_cast<uint32_t>(ringMem.size());
  desc.pcmPoolBytes = static_cast<uint32_t>(pool.size());
  desc.cursorSlotCount = kCursors;

  auto session = dxca::runtime::AudioSession::createSteppable(
      desc, ringMem.data(), const_cast<uint8_t*>(pool.data()), cursorTable.data(), nullptr);
  if (!session) {
    return "{\"valid\":false,\"excess\":0}\n";
  }

  // Inline local producer setup using 2048-byte ring helper.
  auto push2k = [&](uint16_t op, uint32_t vid, const void* payload, uint32_t bytes) -> bool {
    const uint32_t mask = 2047u;
    const uint32_t total = static_cast<uint32_t>(sizeof(DxcaControlPacketHeader)) + bytes;
    uint64_t w = __atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED);
    uint64_t r = __atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE);
    if ((2048u - static_cast<uint32_t>(w - r)) < total + 64u) {
      session->stepControlOnce();
      w = __atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED);
      r = __atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE);
    }
    const uint32_t contig = 2048u - static_cast<uint32_t>(w & mask);
    if (contig < total) {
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
    pkt.sequenceId = static_cast<uint32_t>(w + 1u);
    std::memcpy(&ringData[w & mask], &pkt, sizeof(pkt));
    if (payload && bytes > 0u) {
      std::memcpy(&ringData[(w + sizeof(pkt)) & mask], payload, bytes);
    }
    __atomic_store_n(&hdr->writeOffset, w + total, __ATOMIC_RELEASE);
    return true;
  };

  push2k(DXCA_CMD_VOICE_CREATE, 1u, nullptr, 0u);
  DxcaCmdEfxSlotPayload slot{1u, 1u, 1.0f, 1u};
  push2k(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot));
  DxcaCmdVoiceEfxPayload vefx{};
  vefx.auxSlotId[0] = 1u;
  vefx.updateMask = DXCA_VEFX_AUX_SEND;
  push2k(DXCA_CMD_VOICE_SET_EFX, 1u, &vefx, sizeof(vefx));
  session->stepControlOnce();

  std::vector<float> stereo(kRenderFrames * 2u, 0.0f);
  size_t peakRetired = 0u;
  uint32_t rtViol = 0u;
  bool allFinite = true;
  double peakAbs = 0.0;

  for (const auto& act : sched) {
    if (act == "upload_buf" || act == "replace_buf") {
      DxcaCmdBufferDataPayload bp{};
      bp.bufferId = 1u;
      bp.format = DXCA_FMT_MONO16;
      bp.sampleRate = kSampleRate;
      bp.poolOffset = 0u;
      bp.byteLength = 4096u;
      push2k(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp));
      if (act == "upload_buf") {
        DxcaCmdVoiceBufferPayload vb{1u, 1u};
        push2k(DXCA_CMD_VOICE_SET_BUFFER, 1u, &vb, sizeof(vb));
        DxcaCmdVoiceParamsPayload vp{};
        vp.gain = 0.5f;
        vp.pitch = 1.0f;
        vp.looping = 1u;
        vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING;
        push2k(DXCA_CMD_VOICE_SET_PARAMS, 1u, &vp, sizeof(vp));
        push2k(DXCA_CMD_VOICE_PLAY, 1u, nullptr, 0u);
      }
    } else if (act == "delete_buf") {
      DxcaCmdBufferDeletePayload del{1u, 0u};
      push2k(DXCA_CMD_BUFFER_DELETE, 0u, &del, sizeof(del));
    } else if (act == "efx_update") {
      DxcaCmdEfxEffectPayload eff{};
      eff.effectId = 1u;
      eff.effectType = DXCA_EFX_EFFECT_EAXREVERB;
      eff.density = 1.0f;
      eff.diffusion = 0.9f;
      eff.gain = 0.45f;
      eff.gainHf = 0.8f;
      eff.gainLf = 1.0f;
      eff.decayTime = 1.5f;
      eff.decayHfRatio = 0.8f;
      eff.reflectionsGain = 0.12f;
      eff.reflectionsDelay = 0.008f;
      eff.lateReverbGain = 1.1f;
      eff.lateReverbDelay = 0.014f;
      eff.airAbsorptionGainHf = 0.994f;
      push2k(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff));
    } else if (act == "drain") {
      session->stepControlOnce();
    } else if (act == "render") {
      gRtViolations.store(0u, std::memory_order_relaxed);
      {
        dxca::rt::ScopedRtScope rtScope;
        session->stepRenderBlock(stereo.data(), kRenderFrames, kSampleRate);
      }
      rtViol += gRtViolations.load(std::memory_order_acquire);
      for (float s : stereo) {
        if (!std::isfinite(s) || std::fabs(s) > 1.05f) {
          allFinite = false;
        }
        peakAbs = std::max(peakAbs, static_cast<double>(std::fabs(s)));
      }
    }
    peakRetired = std::max(peakRetired, session->pendingRetiredSlabCount());
  }

  session->stepControlOnce();
  {
    dxca::rt::ScopedRtScope rtScope;
    session->stepRenderBlock(stereo.data(), kRenderFrames, kSampleRate);
    session->stepRenderBlock(stereo.data(), kRenderFrames, kSampleRate);
  }
  rtViol += gRtViolations.load(std::memory_order_acquire);
  session->stepControlOnce();

  const uint64_t dropped = session->droppedPacketCount();
  const size_t leaked = session->pendingRetiredSlabCount();
  const bool valid = allFinite && (rtViol == 0u) && (dropped == 0u) && (leaked == 0u);

  std::ostringstream oss;
  oss << "{\"valid\":" << (valid ? "true" : "false") << ",\"excess\":" << peakRetired
      << ",\"peak_retired\":" << peakRetired
      << ",\"reclaimed\":" << session->reclaimedSlabCount()
      << ",\"epoch\":" << session->completedRenderEpoch() << ",\"leaked\":" << leaked
      << ",\"dropped\":" << dropped << ",\"peak_abs\":" << peakAbs << "}\n";
  return oss.str();
}

std::string evalAsioPump(const std::vector<std::string>& sched, const std::vector<uint8_t>& pool) {
  constexpr uint32_t kAsioRingCap = 1024u;
  std::vector<uint8_t> ringMem(sizeof(DxcaSharedControlRingHeader) + kAsioRingCap, 0u);
  std::vector<uint8_t> mutablePool = pool;
  std::vector<DxcaSharedCursorSlot> cursorTable(kCursors);
  auto* hdr = reinterpret_cast<DxcaSharedControlRingHeader*>(ringMem.data());
  hdr->magic = DXCA_CONTROL_RING_MAGIC;
  hdr->abiVersion = DXCA_ABI_VERSION;
  hdr->capacityBytes = kAsioRingCap;
  uint8_t* ringData = reinterpret_cast<uint8_t*>(hdr + 1);

  DxcaSessionCreateDesc desc{};
  desc.config.abiVersion = DXCA_ABI_VERSION;
  desc.config.periodFrames = kRenderFrames;
  desc.config.sampleRate = kSampleRate;
  desc.config.maxVoices = 16u;
  desc.config.eaxEnabled = 0u;
  desc.config.asyncSubmitEnabled = 1u;
  desc.controlRingBytes = static_cast<uint32_t>(ringMem.size());
  desc.pcmPoolBytes = static_cast<uint32_t>(mutablePool.size());
  desc.cursorSlotCount = kCursors;

  auto session = dxca::runtime::AudioSession::createSteppable(
      desc, ringMem.data(), mutablePool.data(), cursorTable.data(), nullptr);
  if (!session) {
    return "{\"valid\":false,\"excess\":0}\n";
  }

  HuntProducer prod{hdr, ringData, session.get(), kAsioRingCap};
  prod.submit(DXCA_CMD_VOICE_CREATE, 1u, nullptr, 0u);
  session->stepControlOnce();

  std::array<int32_t, kRenderFrames> planarL{};
  std::array<int32_t, kRenderFrames> planarR{};
  for (uint32_t i = 0u; i < kRenderFrames; ++i) {
    const float v = std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
    planarL[i] = static_cast<int32_t>(v * 536870912.0f);
    planarR[i] = planarL[i];
  }

  std::vector<float> stereo(kRenderFrames * 2u, 0.0f);
  uint32_t slotIdx = 0u;
  uint32_t rtViol = 0u;
  bool allFinite = true;
  bool submitOk = true;
  size_t peakRetired = 0u;

  for (const auto& act : sched) {
    if (act == "asio_switch_submit") {
      const uint32_t slot = slotIdx % 4u;
      const uint32_t bufId = 1u + slot;
      const uint32_t byteLen = kRenderFrames * 2u * sizeof(float);
      const uint32_t poolOffset = slot * byteLen;
      dxca::asio::interleaveOutputPlanarInt32ToFloat32(
          planarL.data(), planarR.data(),
          reinterpret_cast<float*>(mutablePool.data() + poolOffset), kRenderFrames);
      DxcaCmdBufferDataPayload bp{};
      bp.bufferId = bufId;
      bp.format = DXCA_FMT_STEREO_F32;
      bp.sampleRate = kSampleRate;
      bp.poolOffset = poolOffset;
      bp.byteLength = byteLen;
      submitOk = submitOk && prod.submit(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp));
      DxcaCmdVoiceBufferPayload qb{bufId, 0u};
      submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_QUEUE_BUFFER, 1u, &qb, sizeof(qb));
      submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_PLAY, 1u, nullptr, 0u);
      ++slotIdx;
    } else if (act == "asio_stop_start") {
      submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_STOP, 1u, nullptr, 0u);
      submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_PLAY, 1u, nullptr, 0u);
    } else if (act == "drain") {
      session->stepControlOnce();
    } else if (act == "sleep") {
      (void)session->tryEnterControlSleep(nullptr, nullptr);
    } else if (act == "render") {
      gRtViolations.store(0u, std::memory_order_relaxed);
      {
        dxca::rt::ScopedRtScope rtScope;
        session->stepRenderBlock(stereo.data(), kRenderFrames, kSampleRate);
      }
      rtViol += gRtViolations.load(std::memory_order_acquire);
      for (float s : stereo) {
        if (!std::isfinite(s) || std::fabs(s) > 1.05f) {
          allFinite = false;
        }
      }
    }
    peakRetired = std::max(peakRetired, session->pendingRetiredSlabCount());
  }

  session->stepControlOnce();
  {
    dxca::rt::ScopedRtScope rtScope;
    session->stepRenderBlock(stereo.data(), kRenderFrames, kSampleRate);
    session->stepRenderBlock(stereo.data(), kRenderFrames, kSampleRate);
  }
  rtViol += gRtViolations.load(std::memory_order_acquire);
  session->stepControlOnce();

  const uint64_t dropped = session->droppedPacketCount();
  const size_t leaked = session->pendingRetiredSlabCount();
  const bool valid = submitOk && allFinite && (rtViol == 0u) && (dropped == 0u) && (leaked == 0u);
  const uint64_t excess =
      (prod.wakesEager >= prod.wakesActual) ? (prod.wakesEager - prod.wakesActual) : 0u;

  std::ostringstream oss;
  oss << "{\"valid\":" << (valid ? "true" : "false") << ",\"excess\":" << excess
      << ",\"wakes_actual\":" << prod.wakesActual << ",\"wakes_eager\":" << prod.wakesEager
      << ",\"switches\":" << slotIdx << ",\"peak_retired\":" << peakRetired
      << ",\"leaked\":" << leaked << ",\"dropped\":" << dropped << "}\n";
  return oss.str();
}

std::string evalWasapiXAudio2(const std::vector<std::string>& sched,
                              const std::vector<uint8_t>& pool) {
  constexpr uint32_t kMixRingCap = 1024u;
  std::vector<uint8_t> ringMem(sizeof(DxcaSharedControlRingHeader) + kMixRingCap, 0u);
  std::vector<DxcaSharedCursorSlot> cursorTable(kCursors);
  auto* hdr = reinterpret_cast<DxcaSharedControlRingHeader*>(ringMem.data());
  hdr->magic = DXCA_CONTROL_RING_MAGIC;
  hdr->abiVersion = DXCA_ABI_VERSION;
  hdr->capacityBytes = kMixRingCap;
  uint8_t* ringData = reinterpret_cast<uint8_t*>(hdr + 1);

  DxcaSessionCreateDesc desc{};
  desc.config.abiVersion = DXCA_ABI_VERSION;
  desc.config.periodFrames = kRenderFrames;
  desc.config.sampleRate = kSampleRate;
  desc.config.maxVoices = 16u;
  desc.config.eaxEnabled = 1u;
  desc.config.asyncSubmitEnabled = 1u;
  desc.controlRingBytes = static_cast<uint32_t>(ringMem.size());
  desc.pcmPoolBytes = static_cast<uint32_t>(pool.size());
  desc.cursorSlotCount = kCursors;

  auto session = dxca::runtime::AudioSession::createSteppable(
      desc, ringMem.data(), const_cast<uint8_t*>(pool.data()), cursorTable.data(), nullptr);
  if (!session) {
    return "{\"valid\":false,\"excess\":0}\n";
  }

  HuntProducer prod{hdr, ringData, session.get(), kMixRingCap};
  for (uint32_t vid = 1u; vid <= 4u; ++vid) {
    prod.submit(DXCA_CMD_VOICE_CREATE, vid, nullptr, 0u);
  }
  DxcaCmdEfxSlotPayload slot{1u, 1u, 1.0f, 1u};
  prod.submit(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot));
  DxcaCmdVoiceEfxPayload vefx{};
  vefx.auxSlotId[0] = 1u;
  vefx.updateMask = DXCA_VEFX_AUX_SEND;
  prod.submit(DXCA_CMD_VOICE_SET_EFX, 2u, &vefx, sizeof(vefx));
  session->stepControlOnce();

  std::vector<float> stereo(kRenderFrames * 2u, 0.0f);
  uint32_t xa2Idx = 0u;
  uint32_t rtViol = 0u;
  bool allFinite = true;
  bool submitOk = true;
  size_t peakRetired = 0u;

  for (const auto& act : sched) {
    if (act == "wasapi_write") {
      DxcaCmdBufferDataPayload bp{};
      bp.bufferId = 1u;
      bp.format = DXCA_FMT_MONO16;
      bp.sampleRate = kSampleRate;
      bp.poolOffset = 0u;
      bp.byteLength = 4096u;
      submitOk = submitOk && prod.submit(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp));
      DxcaCmdVoiceBufferPayload vb{1u, 1u};
      submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_SET_BUFFER, 1u, &vb, sizeof(vb));
      submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_PLAY, 1u, nullptr, 0u);
    } else if (act == "xa2_submit_buf") {
      const uint32_t vid = 2u + (xa2Idx % 3u);
      DxcaCmdBufferDataPayload bp{};
      bp.bufferId = vid;
      bp.format = DXCA_FMT_STEREO16;
      bp.sampleRate = kSampleRate;
      bp.poolOffset = 4096u;
      bp.byteLength = 4096u;
      submitOk = submitOk && prod.submit(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp));
      DxcaCmdVoiceBufferPayload qb{vid, 0u};
      submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_QUEUE_BUFFER, vid, &qb, sizeof(qb));
      submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_PLAY, vid, nullptr, 0u);
      ++xa2Idx;
    } else if (act == "xa2_flush") {
      for (uint32_t vid = 2u; vid <= 4u; ++vid) {
        submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_STOP, vid, nullptr, 0u);
        submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_REWIND, vid, nullptr, 0u);
      }
    } else if (act == "xa2_fx_update") {
      DxcaCmdEfxEffectPayload eff{};
      eff.effectId = 1u;
      eff.effectType = DXCA_EFX_EFFECT_REVERB;
      eff.density = 1.0f;
      eff.diffusion = 0.85f;
      eff.gain = 0.35f;
      eff.gainHf = 0.8f;
      eff.gainLf = 1.0f;
      eff.decayTime = 1.2f;
      eff.decayHfRatio = 0.8f;
      eff.lateReverbGain = 1.0f;
      eff.lateReverbDelay = 0.01f;
      submitOk = submitOk && prod.submit(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff));
      DxcaCmdVoiceParamsPayload vp{};
      vp.gain = 0.6f;
      vp.paramMask = DXCA_VPARAM_GAIN;
      submitOk = submitOk && prod.submit(DXCA_CMD_VOICE_SET_PARAMS, 2u, &vp, sizeof(vp));
    } else if (act == "drain") {
      session->stepControlOnce();
    } else if (act == "sleep") {
      (void)session->tryEnterControlSleep(nullptr, nullptr);
    } else if (act == "render") {
      gRtViolations.store(0u, std::memory_order_relaxed);
      {
        dxca::rt::ScopedRtScope rtScope;
        session->stepRenderBlock(stereo.data(), kRenderFrames, kSampleRate);
      }
      rtViol += gRtViolations.load(std::memory_order_acquire);
      for (float s : stereo) {
        if (!std::isfinite(s) || std::fabs(s) > 1.05f) {
          allFinite = false;
        }
      }
    }
    peakRetired = std::max(peakRetired, session->pendingRetiredSlabCount());
  }

  session->stepControlOnce();
  {
    dxca::rt::ScopedRtScope rtScope;
    session->stepRenderBlock(stereo.data(), kRenderFrames, kSampleRate);
    session->stepRenderBlock(stereo.data(), kRenderFrames, kSampleRate);
  }
  rtViol += gRtViolations.load(std::memory_order_acquire);
  session->stepControlOnce();

  const uint64_t dropped = session->droppedPacketCount();
  const size_t leaked = session->pendingRetiredSlabCount();
  const bool valid = submitOk && allFinite && (rtViol == 0u) && (dropped == 0u) && (leaked == 0u);
  const uint64_t savedWakes =
      (prod.wakesEager >= prod.wakesActual) ? (prod.wakesEager - prod.wakesActual) : 0u;
  const uint64_t excess = savedWakes + peakRetired;

  std::ostringstream oss;
  oss << "{\"valid\":" << (valid ? "true" : "false") << ",\"excess\":" << excess
      << ",\"wakes_actual\":" << prod.wakesActual << ",\"wakes_eager\":" << prod.wakesEager
      << ",\"peak_retired\":" << peakRetired << ",\"leaked\":" << leaked
      << ",\"dropped\":" << dropped << "}\n";
  return oss.str();
}

}  // namespace

int main(int argc, char** argv) {
  dxca::rt::setViolationHandler(&onRtViolation);
  std::string target;
  std::string scheduleStr;
  bool batchLines = false;

  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--target") == 0 && i + 1 < argc) {
      target = argv[++i];
    } else if (std::strcmp(argv[i], "--schedule") == 0 && i + 1 < argc) {
      scheduleStr = argv[++i];
    } else if (std::strcmp(argv[i], "--batch-lines") == 0) {
      batchLines = true;
    }
  }

  if (target != "runtime-ring-wrap" && target != "runtime-epoch-efx" &&
      target != "runtime-asio-pump" && target != "runtime-wasapi-xaudio2") {
    std::fprintf(stderr, "unknown or missing --target '%s'\n", target.c_str());
    return 2;
  }

  const auto pool = makePcmPool();
  auto runOne = [&](const std::vector<std::string>& toks) {
    if (target == "runtime-ring-wrap") {
      return evalRingWrap(toks, pool);
    }
    if (target == "runtime-epoch-efx") {
      return evalEpochEfx(toks, pool);
    }
    if (target == "runtime-asio-pump") {
      return evalAsioPump(toks, pool);
    }
    return evalWasapiXAudio2(toks, pool);
  };

  if (batchLines) {
    std::string line;
    while (std::getline(std::cin, line)) {
      const auto toks = splitTokens(line);
      std::cout << runOne(toks) << std::flush;
    }
    return 0;
  }

  if (scheduleStr.empty()) {
    std::ostringstream ss;
    ss << std::cin.rdbuf();
    scheduleStr = ss.str();
  }
  std::cout << runOne(splitTokens(scheduleStr));
  return 0;
}
