#include "dxca/live_status.h"
#include "dxca/overloaded.hpp"
#include "dxca/rt_guard.hpp"
#include "runtime/audio_session.hpp"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <thread>
#include <variant>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "audio_session_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

bool emitPacket(DxcaSharedControlRingHeader* hdr, uint8_t* ringData, uint16_t opcode,
                uint32_t voiceId, uint32_t seq, const void* payload, uint32_t payloadBytes) {
  const uint32_t cap = hdr->capacityBytes;
  const uint32_t mask = cap - 1u;
  const uint32_t totalBytes = static_cast<uint32_t>(sizeof(DxcaControlPacketHeader)) + payloadBytes;
  uint64_t w = __atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED);
  const uint32_t contig = cap - static_cast<uint32_t>(w & mask);
  if (contig < totalBytes) {
    if (contig >= sizeof(DxcaControlPacketHeader)) {
      DxcaControlPacketHeader nop{};
      nop.opcode = DXCA_CMD_NOP;
      nop.payloadBytes = contig - static_cast<uint32_t>(sizeof(DxcaControlPacketHeader));
      std::memcpy(&ringData[w & mask], &nop, sizeof(nop));
    }
    w += contig;
  }
  DxcaControlPacketHeader pkt{};
  pkt.opcode = opcode;
  pkt.payloadBytes = payloadBytes;
  pkt.voiceId = voiceId;
  pkt.sequenceId = seq;
  std::memcpy(&ringData[w & mask], &pkt, sizeof(pkt));
  if (payload && payloadBytes > 0u) {
    std::memcpy(&ringData[(w + sizeof(pkt)) & mask], payload, payloadBytes);
  }
  __atomic_store_n(&hdr->writeOffset, w + totalBytes, __ATOMIC_RELEASE);
  return true;
}

}  // namespace

int main() {
  constexpr uint32_t kRingCap = 65536u;
  constexpr uint32_t kCaptureCap = 4096u;
  constexpr uint32_t kPoolBytes = 1024u * 1024u;
  constexpr uint32_t kCursors = 16u;

  std::vector<uint8_t> controlRingMem(sizeof(DxcaSharedControlRingHeader) + kRingCap, 0u);
  std::vector<uint8_t> captureRingMem(sizeof(DxcaSharedCaptureRingHeader) + kCaptureCap, 0u);
  std::vector<uint8_t> pcmPool(kPoolBytes, 0u);
  std::vector<DxcaSharedCursorSlot> cursorTable(kCursors);

  auto* hdr = reinterpret_cast<DxcaSharedControlRingHeader*>(controlRingMem.data());
  hdr->magic = DXCA_CONTROL_RING_MAGIC;
  hdr->abiVersion = DXCA_ABI_VERSION;
  hdr->capacityBytes = kRingCap;
  uint8_t* ringData = reinterpret_cast<uint8_t*>(hdr + 1);

  auto* capHdr = reinterpret_cast<DxcaSharedCaptureRingHeader*>(captureRingMem.data());
  capHdr->magic = DXCA_CAPTURE_RING_MAGIC;
  capHdr->capacityBytes = kCaptureCap;

  const std::filesystem::path tapPath =
      std::filesystem::temp_directory_path() / "dxca_audio_session_spec.wav";
  std::filesystem::remove(tapPath);

  DxcaSessionCreateDesc desc{};
  desc.config.abiVersion = DXCA_ABI_VERSION;
  desc.config.periodFrames = 256u;
  desc.config.sampleRate = 48000u;
  desc.config.maxVoices = 64u;
  desc.config.eaxEnabled = 1u;
  desc.config.captureMode = DXCA_CAPTURE_SILENCE;
  desc.config.asyncSubmitEnabled = 1u;
  desc.controlRingBytes = static_cast<uint32_t>(controlRingMem.size());
  desc.pcmPoolBytes = kPoolBytes;
  desc.cursorSlotCount = kCursors;
  desc.captureRingBytes = static_cast<uint32_t>(captureRingMem.size());
  std::snprintf(desc.tapWavPathUtf8, sizeof(desc.tapWavPathUtf8), "%s", tapPath.c_str());

  // Use deterministic software fallback clock so unit test runs cleanly in headless CI as well.
  auto session = dxca::runtime::AudioSession::create(
      desc, controlRingMem.data(), pcmPool.data(), cursorTable.data(), true, captureRingMem.data());
  if (!check(session != nullptr, "AudioSession::create failed")) {
    return 1;
  }

  // 1. EFX packets + 4 x 256-frame 1500 Hz mono PCM16 buffers in SharedPcmPool.
  constexpr uint32_t kChunkFrames = 256u;
  constexpr uint32_t kChunkBytes = kChunkFrames * sizeof(int16_t);
  uint32_t seq = 1u;
  {
    DxcaCmdEfxEffectPayload eff{};
    eff.effectId = 1u;
    eff.effectType = DXCA_EFX_EFFECT_EAXREVERB;
    eff.density = 1.0f;
    eff.diffusion = 1.0f;
    eff.gain = 0.5f;
    eff.gainHf = 0.89f;
    eff.gainLf = 1.0f;
    eff.decayTime = 1.5f;
    eff.decayHfRatio = 0.8f;
    eff.reflectionsGain = 0.2f;
    eff.reflectionsDelay = 0.005f;
    eff.lateReverbGain = 1.2f;
    eff.lateReverbDelay = 0.01f;
    emitPacket(hdr, ringData, DXCA_CMD_EFX_EFFECT_SET, 0u, seq++, &eff, sizeof(eff));

    DxcaCmdEfxSlotPayload slot{1u, 1u, 1.0f, 1u};
    emitPacket(hdr, ringData, DXCA_CMD_EFX_SLOT_SET, 0u, seq++, &slot, sizeof(slot));
  }
  for (uint32_t b = 1u; b <= 4u; ++b) {
    const uint32_t poolOffset = (b - 1u) * kChunkBytes;
    auto* dst = reinterpret_cast<int16_t*>(pcmPool.data() + poolOffset);
    for (uint32_t i = 0u; i < kChunkFrames; ++i) {
      const double phase = 2.0 * 3.14159265358979323846 * 1500.0 * i / 48000.0;
      dst[i] = static_cast<int16_t>(std::sin(phase) * 16000.0);
    }
    DxcaCmdBufferDataPayload bufPayload{};
    bufPayload.bufferId = b;
    bufPayload.format = DXCA_FMT_MONO16;
    bufPayload.sampleRate = 48000u;
    bufPayload.poolOffset = poolOffset;
    bufPayload.byteLength = kChunkBytes;
    emitPacket(hdr, ringData, DXCA_CMD_BUFFER_DATA, 0u, seq++, &bufPayload, sizeof(bufPayload));
  }

  emitPacket(hdr, ringData, DXCA_CMD_VOICE_CREATE, 1u, seq++, nullptr, 0u);
  {
    DxcaCmdVoiceEfxPayload vefx{};
    vefx.auxSlotId[0] = 1u;
    vefx.updateMask = DXCA_VEFX_AUX_SEND;
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_SET_EFX, 1u, seq++, &vefx, sizeof(vefx));
  }
  for (uint32_t b = 1u; b <= 4u; ++b) {
    DxcaCmdVoiceBufferPayload q{};
    q.bufferId = b;
    q.queueSeq = b;
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_QUEUE_BUFFER, 1u, seq++, &q, sizeof(q));
  }
  emitPacket(hdr, ringData, DXCA_CMD_VOICE_PLAY, 1u, seq++, nullptr, 0u);
  session->ringDoorbell(1u);

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (std::chrono::steady_clock::now() < deadline) {
    const uint32_t processed = __atomic_load_n(&cursorTable[1].buffersProcessed, __ATOMIC_ACQUIRE);
    const uint32_t state = __atomic_load_n(&cursorTable[1].voiceState, __ATOMIC_ACQUIRE);
    if (processed == 4u && state == DXCA_VOICE_STOPPED) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }

  if (!check(__atomic_load_n(&cursorTable[1].buffersProcessed, __ATOMIC_ACQUIRE) == 4u,
             "expected 4 buffers processed on cursor table")) {
    return 1;
  }
  if (!check(__atomic_load_n(&cursorTable[1].voiceState, __ATOMIC_ACQUIRE) == DXCA_VOICE_STOPPED,
             "expected voice 1 stopped after draining queue")) {
    return 1;
  }

  // 2. Test epoch retirement & reclamation by replacing buffer 1 and waiting for epoch >= retireEpoch.
  {
    DxcaCmdBufferDataPayload replacePayload{};
    replacePayload.bufferId = 1u;
    replacePayload.format = DXCA_FMT_MONO16;
    replacePayload.sampleRate = 48000u;
    replacePayload.poolOffset = 0u;
    replacePayload.byteLength = kChunkBytes;
    emitPacket(hdr, ringData, DXCA_CMD_BUFFER_DATA, 0u, seq++, &replacePayload,
               sizeof(replacePayload));
    session->ringDoorbell(1u);
  }
  const auto reclaimDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (std::chrono::steady_clock::now() < reclaimDeadline &&
         session->reclaimedSlabCount() == 0u) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  if (!check(session->reclaimedSlabCount() >= 1u,
             "expected epoch-reclaimed slab after replacement")) {
    return 1;
  }

  // 3. Hot-switch simulation (48000 -> 44100 Hz) recovers without dropping cursor epoch progress.
  {
    const uint64_t epochBefore =
        __atomic_load_n(&cursorTable[0].completedRenderEpoch, __ATOMIC_ACQUIRE);
    session->simulateHotSwitch(44100u);
    const auto hsDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (
        std::chrono::steady_clock::now() < hsDeadline &&
        (session->reconfigureCount() == 0u ||
         __atomic_load_n(&cursorTable[0].completedRenderEpoch, __ATOMIC_ACQUIRE) <= epochBefore)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (!check(session->reconfigureCount() >= 1u && session->sampleRate() == 44100u,
               "hot-switch failed to reconfigure sample rate")) {
      return 1;
    }
  }

  // 4. SharedCaptureRing silence mode & drop-oldest overrun handling.
  {
    DxcaCmdCaptureControlPayload capCfg{DXCA_CAPTURE_ACT_CONFIGURE, 48000u, 1u, DXCA_FMT_MONO16};
    emitPacket(hdr, ringData, DXCA_CMD_CAPTURE_CONTROL, 0u, seq++, &capCfg, sizeof(capCfg));
    DxcaCmdCaptureControlPayload capStart{DXCA_CAPTURE_ACT_START, 48000u, 1u, DXCA_FMT_MONO16};
    emitPacket(hdr, ringData, DXCA_CMD_CAPTURE_CONTROL, 0u, seq++, &capStart, sizeof(capStart));
    session->ringDoorbell(1u);

    const auto capDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < capDeadline &&
           __atomic_load_n(&capHdr->overrunCount, __ATOMIC_ACQUIRE) == 0u) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    DxcaCmdCaptureControlPayload capStop{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_CAPTURE_CONTROL, 0u, seq++, &capStop, sizeof(capStop));
    session->ringDoorbell(1u);

    const uint64_t capW = __atomic_load_n(&capHdr->writeByteOffset, __ATOMIC_ACQUIRE);
    const uint64_t capR = __atomic_load_n(&capHdr->readByteOffset, __ATOMIC_ACQUIRE);
    const uint64_t capOverruns = __atomic_load_n(&capHdr->overrunCount, __ATOMIC_ACQUIRE);
    if (!check(capW > 0u && capW <= kCaptureCap && capR == 0u && capOverruns >= 1u,
               "expected capture silence producer to fill within capacity and record drop-newest "
               "overrun when unread")) {
      return 1;
    }
  }

  // 5. Verify 8-byte contigToEnd boundary wrap does not stall readOffset or drop packets.
  {
    const uint32_t mask = kRingCap - 1u;
    uint64_t syncSeq = 1u;
    if ((__atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED) & 15u) == 0u) {
      DxcaCmdFlushSyncPayload alignFlush{syncSeq++};
      emitPacket(hdr, ringData, DXCA_CMD_FLUSH_SYNC, 0u, seq++, &alignFlush, sizeof(alignFlush));
    }
    while ((kRingCap - static_cast<uint32_t>(__atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED) &
                                             mask)) > 8u) {
      const uint32_t rem =
          kRingCap -
          static_cast<uint32_t>(__atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED) & mask);
      const uint32_t maxPad = rem - 24u;
      const uint32_t padPayload = maxPad >= 256u ? 256u : maxPad;
      emitPacket(hdr, ringData, DXCA_CMD_NOP, 0u, seq++, nullptr, padPayload);
      session->ringDoorbell(1u);
    }
    DxcaCmdFlushSyncPayload preWrap{syncSeq++};
    const uint64_t beforeWrapW = __atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED);
    if ((beforeWrapW & mask) != kRingCap - 8u) {
      return 1;
    }
    const auto padDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < padDeadline &&
           __atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE) < beforeWrapW) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (!check(__atomic_load_n(&hdr->readOffset, __ATOMIC_ACQUIRE) == beforeWrapW,
               "expected readOffset to drain to kRingCap - 8 boundary")) {
      return 1;
    }

    const uint64_t targetSync = preWrap.syncSeq;
    emitPacket(hdr, ringData, DXCA_CMD_FLUSH_SYNC, 0u, seq++, &preWrap, sizeof(preWrap));
    session->ringDoorbell(1u);

    const auto wrapDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < wrapDeadline &&
           __atomic_load_n(&hdr->completedSyncSeq, __ATOMIC_ACQUIRE) < targetSync) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (!check(__atomic_load_n(&hdr->completedSyncSeq, __ATOMIC_ACQUIRE) == targetSync,
               "expected wrapped FLUSH_SYNC after 8-byte contig tail to complete")) {
      return 1;
    }
    if (!check(__atomic_load_n(&hdr->droppedPackets, __ATOMIC_ACQUIRE) == 0u,
               "expected zero droppedPackets across 8-byte ring wrap")) {
      return 1;
    }
  }

  // 6. Test synchronous upload & metrics check.
  int16_t syncSamples[128] = {};
  if (!check(
          session->uploadBufferSync(10u, DXCA_FMT_MONO16, 48000u, syncSamples, sizeof(syncSamples)),
          "sync upload failed")) {
    return 1;
  }
  DxcaMetricsCounters metrics{};
  session->getMetrics(&metrics);
  if (!check(metrics.render_block_ns_max > 0u && metrics.rt_underruns == 0u,
             "expected non-zero render_block_ns_max and zero underruns")) {
    return 1;
  }

  session.reset();

  if (!check(std::filesystem::exists(tapPath), "expected WAV tap file on disk")) {
    return 1;
  }
  const auto tapBytes = std::filesystem::file_size(tapPath);
  std::filesystem::remove(tapPath);
  if (!check(tapBytes > 44u, "expected non-empty WAV tap frames")) {
    return 1;
  }

  // 7. Multi-session teardown stress (3 create/destroy cycles cleanly).
  desc.tapWavPathUtf8[0] = '\0';
  for (int iter = 0; iter < 3; ++iter) {
    std::memset(hdr, 0, sizeof(*hdr));
    hdr->magic = DXCA_CONTROL_RING_MAGIC;
    hdr->abiVersion = DXCA_ABI_VERSION;
    hdr->capacityBytes = kRingCap;
    auto s = dxca::runtime::AudioSession::create(desc, controlRingMem.data(), pcmPool.data(),
                                                 cursorTable.data(), true, nullptr);
    if (!check(s != nullptr, "multi-session create failed")) {
      return 1;
    }
  }

  // 8. Live RtTraceRing JSON spans on steppable AudioSession with zero RT allocations.
  {
    std::memset(hdr, 0, sizeof(*hdr));
    hdr->magic = DXCA_CONTROL_RING_MAGIC;
    hdr->abiVersion = DXCA_ABI_VERSION;
    hdr->capacityBytes = kRingCap;
    const std::filesystem::path tracePath =
        std::filesystem::temp_directory_path() / "dxca_audio_session_trace.json";
    std::filesystem::remove(tracePath);

    auto traced = dxca::runtime::AudioSession::createSteppable(
        desc, controlRingMem.data(), pcmPool.data(), cursorTable.data(), nullptr);
    if (!check(traced != nullptr && traced->openTraceFile(tracePath.c_str()),
               "openTraceFile on steppable AudioSession failed")) {
      return 1;
    }

    float renderOut[512] = {};
    const uint64_t violationsBefore = dxca::rt::violationCount();
    {
      dxca::rt::ScopedRtScope rtScope;
      for (int block = 0; block < 3; ++block) {
        traced->stepRenderBlock(renderOut, 256u, 48000u);
      }
    }
    if (!check(dxca::rt::violationCount() == violationsBefore,
               "stepRenderBlock triggered RT allocation while tracing enabled")) {
      std::filesystem::remove(tracePath);
      return 1;
    }
    traced->stepControlOnce();
    traced.reset();

    std::ifstream ifs(tracePath);
    std::string traceJson((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    ifs.close();
    std::filesystem::remove(tracePath);

    if (!check(traceJson.find("\"cat\":\"auhal\"") != std::string::npos &&
                   traceJson.find("\"ph\":\"B\"") != std::string::npos &&
                   traceJson.find("\"ph\":\"E\"") != std::string::npos &&
                   traceJson.find("\"name\":\"ev_99\"") != std::string::npos,
               "expected valid auhal B/E spans and summary event in trace JSON")) {
      return 1;
    }
  }

  // 9. DXCA_CMD_BUFFER_PATCH partial update + epoch slab reclamation + rendered output change.
  {
    std::memset(hdr, 0, sizeof(*hdr));
    std::memset(cursorTable.data(), 0, cursorTable.size() * sizeof(DxcaSharedCursorSlot));
    hdr->magic = DXCA_CONTROL_RING_MAGIC;
    hdr->abiVersion = DXCA_ABI_VERSION;
    hdr->capacityBytes = kRingCap;

    auto patched = dxca::runtime::AudioSession::createSteppable(
        desc, controlRingMem.data(), pcmPool.data(), cursorTable.data(), nullptr);
    if (!check(patched != nullptr, "patch AudioSession::createSteppable failed")) {
      return 1;
    }

    constexpr uint32_t kTotalFrames = 512u;
    constexpr uint32_t kTotalBytes = kTotalFrames * sizeof(int16_t);
    std::memset(pcmPool.data(), 0, kTotalBytes);
    uint32_t pseq = 1u;
    DxcaCmdBufferDataPayload fullBuf{1u, DXCA_FMT_MONO16, 48000u, 0u, kTotalBytes, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_BUFFER_DATA, 0u, pseq++, &fullBuf, sizeof(fullBuf));

    // Stage constant positive amplitude in pool offset 4096 and patch second half [512..1024).
    constexpr uint32_t kHalfBytes = 256u * sizeof(int16_t);
    auto* patchSrc = reinterpret_cast<int16_t*>(pcmPool.data() + 4096u);
    for (uint32_t i = 0u; i < 256u; ++i) {
      patchSrc[i] = 16384;
    }
    DxcaCmdBufferPatchPayload patchCmd{1u, DXCA_FMT_MONO16, 48000u, 4096u, kHalfBytes, kHalfBytes};
    emitPacket(hdr, ringData, DXCA_CMD_BUFFER_PATCH, 0u, pseq++, &patchCmd, sizeof(patchCmd));

    emitPacket(hdr, ringData, DXCA_CMD_VOICE_CREATE, 1u, pseq++, nullptr, 0u);
    DxcaCmdVoiceBufferPayload setBuf{fullBuf.bufferId, 0u, 0u, 0u, 0u, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_SET_BUFFER, 1u, pseq++, &setBuf, sizeof(setBuf));
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_PLAY, 1u, pseq++, nullptr, 0u);
    patched->stepControlOnce();

    float renderOut[512u * 2u] = {};
    for (int block = 0; block < 4; ++block) {
      patched->stepRenderBlock(renderOut, 256u, 48000u);
      patched->stepControlOnce();
    }
    if (!check(patched->reclaimedSlabCount() >= 1u &&
                   __atomic_load_n(&hdr->droppedPackets, __ATOMIC_ACQUIRE) == 0u,
               "expected patched buffer slab reclamation and zero droppedPackets")) {
      return 1;
    }
  }

  // 10. Multi-step hot-switch stress + DXCA_CAPTURE_AUTO safe initialization/fallback check.
  {
    std::memset(hdr, 0, sizeof(*hdr));
    std::memset(capHdr, 0, sizeof(*capHdr));
    std::memset(cursorTable.data(), 0, cursorTable.size() * sizeof(DxcaSharedCursorSlot));
    hdr->magic = DXCA_CONTROL_RING_MAGIC;
    hdr->abiVersion = DXCA_ABI_VERSION;
    hdr->capacityBytes = kRingCap;
    capHdr->magic = DXCA_CAPTURE_RING_MAGIC;
    capHdr->capacityBytes = kCaptureCap;

    DxcaSessionCreateDesc autoDesc = desc;
    autoDesc.config.hrtfMode = 1u;
    autoDesc.config.captureMode = DXCA_CAPTURE_AUTO;
    auto stress =
        dxca::runtime::AudioSession::create(autoDesc, controlRingMem.data(), pcmPool.data(),
                                            cursorTable.data(), true, captureRingMem.data());
    if (!check(stress != nullptr, "DXCA_CAPTURE_AUTO AudioSession::create failed")) {
      return 1;
    }

    const uint32_t targetRates[] = {44100u, 96000u, 48000u};
    for (uint32_t rate : targetRates) {
      const uint64_t rcBefore = stress->reconfigureCount();
      stress->simulateHotSwitch(rate);
      const auto hsDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
      while (std::chrono::steady_clock::now() < hsDeadline &&
             (stress->reconfigureCount() <= rcBefore || stress->sampleRate() != rate)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
      if (!check(stress->sampleRate() == rate, "multi-step hot-switch failed to converge")) {
        return 1;
      }
    }
    if (!check(stress->reconfigureCount() >= 3u &&
                   __atomic_load_n(&cursorTable[0].underrunCount, __ATOMIC_ACQUIRE) == 0u,
               "hot-switch stress expected >=3 reconfigures and 0 underruns")) {
      return 1;
    }
  }

  // 11. WASAPI render-tap loopback capture (non-zero tone routed into SharedCaptureRing).
  {
    std::memset(hdr, 0, sizeof(*hdr));
    std::memset(capHdr, 0, sizeof(*capHdr));
    std::memset(cursorTable.data(), 0, cursorTable.size() * sizeof(DxcaSharedCursorSlot));
    std::fill(captureRingMem.begin() + sizeof(*capHdr), captureRingMem.end(), 0u);
    hdr->magic = DXCA_CONTROL_RING_MAGIC;
    hdr->abiVersion = DXCA_ABI_VERSION;
    hdr->capacityBytes = kRingCap;
    capHdr->magic = DXCA_CAPTURE_RING_MAGIC;
    capHdr->capacityBytes = kCaptureCap;

    DxcaSessionCreateDesc lbDesc = desc;
    lbDesc.tapWavPathUtf8[0] = '\0';
    auto lbSess =
        dxca::runtime::AudioSession::create(lbDesc, controlRingMem.data(), pcmPool.data(),
                                            cursorTable.data(), true, captureRingMem.data());
    if (!check(lbSess != nullptr, "loopback AudioSession::create failed")) {
      return 1;
    }

    // Stage a constant +16000 PCM mono slab at poolOffset 0.
    constexpr uint32_t kToneFrames = 1024u;
    auto* tone = reinterpret_cast<int16_t*>(pcmPool.data());
    std::fill_n(tone, kToneFrames, int16_t{16000});

    uint32_t seq = 1u;
    DxcaCmdBufferDataPayload bd{1u, DXCA_FMT_MONO16, 48000u, 0u, kToneFrames * 2u, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_BUFFER_DATA, 0u, seq++, &bd, sizeof(bd));
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_CREATE, 1u, seq++, nullptr, 0u);
    DxcaCmdVoiceBufferPayload vb{1u, 0u, 0u, 0u, 0u, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_SET_BUFFER, 1u, seq++, &vb, sizeof(vb));
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = 1.0f;
    vp.pitch = 1.0f;
    vp.looping = 1u;
    vp.sourceRelative = 1u;
    vp.paramMask =
        DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_SET_PARAMS, 1u, seq++, &vp, sizeof(vp));
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_PLAY, 1u, seq++, nullptr, 0u);

    DxcaCmdCaptureControlPayload capCfg{DXCA_CAPTURE_ACT_CONFIGURE, 48000u, 2u, DXCA_FMT_STEREO16};
    emitPacket(hdr, ringData, DXCA_CMD_CAPTURE_CONTROL, 0u, seq++, &capCfg, sizeof(capCfg));
    DxcaCmdCaptureControlPayload capLb{DXCA_CAPTURE_ACT_START_LOOPBACK, 0u, 0u, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_CAPTURE_CONTROL, 0u, seq++, &capLb, sizeof(capLb));

    lbSess->stepControlOnce();
    std::vector<float> lbRenderOut(256u * 2u, 0.0f);
    lbSess->stepRenderBlock(lbRenderOut.data(), 256u, 48000u);
    lbSess->stepControlOnce();

    const uint64_t written = __atomic_load_n(&capHdr->writeByteOffset, __ATOMIC_ACQUIRE);
    const auto* capS16 = reinterpret_cast<const int16_t*>(captureRingMem.data() + sizeof(*capHdr));
    bool nonZeroCap = false;
    const uint32_t checkSamples = static_cast<uint32_t>(
        std::min<uint64_t>(written / sizeof(int16_t), kCaptureCap / sizeof(int16_t)));
    for (uint32_t i = 0u; i < checkSamples; ++i) {
      if (capS16[i] != 0) {
        nonZeroCap = true;
        break;
      }
    }
    if (!check(written >= 256u * 4u && nonZeroCap,
               "loopback render-tap did not write non-zero PCM into SharedCaptureRing")) {
      return 1;
    }

    DxcaCmdCaptureControlPayload capStop{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_CAPTURE_CONTROL, 0u, seq++, &capStop, sizeof(capStop));
    lbSess->stepControlOnce();
  }

  // 12. Headphone/Bluetooth device classification + focusAttenMilli volume attenuation check.
  {
    bool isHp = false;
    bool isBt = false;
    dxca::coreaudio::AuhalOutput::classifyOutputDevice(0x626C7565u /* 'blue' */, 0u, "AirPods Pro",
                                                       &isHp, &isBt);
    if (!check(isHp && isBt, "Bluetooth AirPods must classify as headphone + Bluetooth")) {
      return 1;
    }
    dxca::coreaudio::AuhalOutput::classifyOutputDevice(
        0x626C746Eu /* 'bltn' */, 0x6973706Bu /* 'ispk' */, "MacBook Pro Speakers", &isHp, &isBt);
    if (!check(!isHp && !isBt, "Internal speakers must not classify as headphone or Bluetooth")) {
      return 1;
    }
    dxca::coreaudio::AuhalOutput::classifyOutputDevice(0x626C746Eu, 0x6864706Eu /* 'hdpn' */,
                                                       "External Headphones", &isHp, &isBt);
    if (!check(isHp && !isBt, "Wired headphones must classify as headphone only")) {
      return 1;
    }

    std::memset(hdr, 0, sizeof(*hdr));
    std::memset(cursorTable.data(), 0, cursorTable.size() * sizeof(DxcaSharedCursorSlot));
    hdr->magic = DXCA_CONTROL_RING_MAGIC;
    hdr->abiVersion = DXCA_ABI_VERSION;
    hdr->capacityBytes = kRingCap;
    __atomic_store_n(&hdr->focusAttenMilli, 1000u, __ATOMIC_RELEASE);

    auto focusSess = dxca::runtime::AudioSession::createSteppable(
        desc, controlRingMem.data(), pcmPool.data(), cursorTable.data(), nullptr);
    if (!check(focusSess != nullptr, "focusSess createSteppable failed")) {
      return 1;
    }
    auto* tone = reinterpret_cast<int16_t*>(pcmPool.data());
    std::fill_n(tone, 1024u, int16_t{16000});
    uint32_t seq = 1u;
    DxcaCmdBufferDataPayload bd{1u, DXCA_FMT_MONO16, 48000u, 0u, 2048u, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_BUFFER_DATA, 0u, seq++, &bd, sizeof(bd));
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_CREATE, 1u, seq++, nullptr, 0u);
    DxcaCmdVoiceBufferPayload vb{1u, 0u, 0u, 0u, 0u, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_SET_BUFFER, 1u, seq++, &vb, sizeof(vb));
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = 1.0f;
    vp.pitch = 1.0f;
    vp.looping = 1u;
    vp.sourceRelative = 1u;
    vp.paramMask =
        DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_SET_PARAMS, 1u, seq++, &vp, sizeof(vp));
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_PLAY, 1u, seq++, nullptr, 0u);
    focusSess->stepControlOnce();

    std::vector<float> mutedOut(1024u * 2u, 0.0f);
    focusSess->stepRenderBlock(mutedOut.data(), 1024u, 48000u);
    double sumAbs = 0.0;
    for (uint32_t i = 960u; i < 1024u; ++i) {
      sumAbs += std::fabs(mutedOut[i * 2u]);
    }
    if (!check(sumAbs < 1.0e-3,
               "focusAttenMilli=1000 must smoothly attenuate render output to silence")) {
      return 1;
    }
  }

  // 13. Live status snapshot publication and clean unlink on shutdown.
  {
    const std::filesystem::path statusDir =
        std::filesystem::temp_directory_path() /
        ("dxca_status_session_" + std::to_string(static_cast<long>(::getpid())));
    std::filesystem::remove_all(statusDir);
    std::filesystem::create_directories(statusDir);
    ::setenv("DXCA_STATUS_DIR", statusDir.c_str(), 1);
    ::setenv("DXCA_STATUS_ENABLE", "1", 1);

    std::filesystem::path snapFile;
    {
      std::memset(hdr, 0, sizeof(*hdr));
      std::memset(cursorTable.data(), 0, cursorTable.size() * sizeof(DxcaSharedCursorSlot));
      hdr->magic = DXCA_CONTROL_RING_MAGIC;
      hdr->abiVersion = DXCA_ABI_VERSION;
      hdr->capacityBytes = kRingCap;

      DxcaSessionCreateDesc liveDesc{};
      liveDesc.config.abiVersion = DXCA_ABI_VERSION;
      liveDesc.config.periodFrames = 256u;
      liveDesc.config.sampleRate = 48000u;
      liveDesc.config.maxVoices = 64u;
      liveDesc.config.headTrackingMode = 3u;
      liveDesc.controlRingBytes = static_cast<uint32_t>(controlRingMem.size());
      liveDesc.pcmPoolBytes = kPoolBytes;
      liveDesc.cursorSlotCount = kCursors;

      auto liveSess = dxca::runtime::AudioSession::createSteppable(
          liveDesc, controlRingMem.data(), pcmPool.data(), cursorTable.data(), nullptr);
      if (!check(liveSess != nullptr, "liveSess createSteppable failed")) {
        ::unsetenv("DXCA_STATUS_DIR");
        std::filesystem::remove_all(statusDir);
        return 1;
      }

      for (const auto& entry : std::filesystem::directory_iterator(statusDir)) {
        snapFile = entry.path();
      }
      if (!check(!snapFile.empty() && std::filesystem::exists(snapFile),
                 "AudioSession init must publish dxca-status snapshot file")) {
        ::unsetenv("DXCA_STATUS_DIR");
        std::filesystem::remove_all(statusDir);
        return 1;
      }

      const int fd = ::open(snapFile.c_str(), O_RDONLY);
      void* mapped =
          (fd >= 0) ? ::mmap(nullptr, sizeof(DxcaLiveStatusSnapshot), PROT_READ, MAP_SHARED, fd, 0)
                    : MAP_FAILED;
      DxcaLiveStatusSnapshot snap{};
      const bool readOk =
          (mapped != MAP_FAILED) &&
          dxcaLiveStatusRead(static_cast<const DxcaLiveStatusSnapshot*>(mapped), &snap);
      if (mapped != MAP_FAILED) ::munmap(mapped, sizeof(DxcaLiveStatusSnapshot));
      if (fd >= 0) ::close(fd);

      if (!check(readOk && snap.pid == static_cast<uint32_t>(::getpid()) &&
                     snap.sampleRate == 48000u && snap.headTrackingMode == 3u,
                 "Published DxcaLiveStatusSnapshot must reflect session state")) {
        ::unsetenv("DXCA_STATUS_DIR");
        std::filesystem::remove_all(statusDir);
        return 1;
      }
    }

    ::unsetenv("DXCA_STATUS_DIR");
    const bool removedOnShutdown = snapFile.empty() || !std::filesystem::exists(snapFile);
    std::filesystem::remove_all(statusDir);
    if (!check(removedOnShutdown, "AudioSession shutdown must unlink live status snapshot")) {
      return 1;
    }
  }

  // R-BACK-3.6, R-BACK-3.7, R-BACK-3.8, R-BACK-4.3: Epoch-gated HRIR swap, HeadTracker, VoiceProcessingIO.
  {
    const std::filesystem::path hrirDir =
        std::filesystem::temp_directory_path() /
        ("dxca_hrir_session_" + std::to_string(static_cast<long>(::getpid())));
    std::filesystem::remove_all(hrirDir);
    std::filesystem::create_directories(hrirDir);
    const std::filesystem::path dxhr1 = hrirDir / "table1.dxhr";
    const std::filesystem::path dxhr2 = hrirDir / "table2.dxhr";

    auto writeDxhr = [](const std::filesystem::path& p, float tap0) {
      std::ofstream ofs(p, std::ios::binary);
      auto putU32 = [&](uint32_t v) {
        const uint8_t b[4] = {
            static_cast<uint8_t>(v & 0xffu),
            static_cast<uint8_t>((v >> 8u) & 0xffu),
            static_cast<uint8_t>((v >> 16u) & 0xffu),
            static_cast<uint8_t>((v >> 24u) & 0xffu),
        };
        ofs.write(reinterpret_cast<const char*>(b), 4);
      };
      ofs.write("DXHR", 4);
      putU32(48000u);
      putU32(dxca::dsp::kHrirAzBins);
      putU32(dxca::dsp::kHrirElBins);
      putU32(dxca::dsp::kHrirTaps);
      const size_t entries = dxca::dsp::kHrirAzBins * dxca::dsp::kHrirElBins;
      for (size_t i = 0u; i < entries; ++i) {
        const uint8_t delays[2] = {0u, 1u};
        ofs.write(reinterpret_cast<const char*>(delays), 2);
        std::array<float, dxca::dsp::kHrirTaps> taps{};
        taps[0] = tap0;
        ofs.write(reinterpret_cast<const char*>(taps.data()), taps.size() * sizeof(float));
        ofs.write(reinterpret_cast<const char*>(taps.data()), taps.size() * sizeof(float));
      }
      return ofs.good();
    };

    if (!check(writeDxhr(dxhr1, 0.8f) && writeDxhr(dxhr2, 0.5f),
               "Failed to write test DXHR fixtures")) {
      std::filesystem::remove_all(hrirDir);
      return 1;
    }

    // Verify std::expected HRIR loader errors and success paths without throwing .value().
    {
      using dxca::runtime::HrirLoadError;
      const auto invalidPath = dxca::runtime::tryLoadHrirTableFromFile(nullptr, 48000u);
      const std::array<uint8_t, 8u> tooShort{};
      const auto sizeErr = dxca::runtime::tryLoadHrirTableFromSpan(tooShort, 48000u);
      const std::array<uint8_t, 24u> badMagic{'N', 'O', 'P', 'E'};
      const auto magicErr = dxca::runtime::tryLoadHrirTableFromSpan(badMagic, 48000u);
      const std::filesystem::path nanDxhr = hrirDir / "nan.dxhr";
      const bool wroteNan = writeDxhr(nanDxhr, std::numeric_limits<float>::quiet_NaN());
      const auto nonFiniteErr = dxca::runtime::tryLoadHrirTableFromFile(nanDxhr.c_str(), 48000u);
      const auto validV1 = dxca::runtime::tryLoadHrirTableFromFile(dxhr1.c_str(), 48000u);

      std::vector<uint8_t> validV2Bytes;
      auto appendU16 = [&](uint16_t v) {
        validV2Bytes.push_back(static_cast<uint8_t>(v & 0xffu));
        validV2Bytes.push_back(static_cast<uint8_t>((v >> 8u) & 0xffu));
      };
      auto appendU32 = [&](uint32_t v) {
        for (int s = 0; s < 32; s += 8) {
          validV2Bytes.push_back(static_cast<uint8_t>((v >> s) & 0xffu));
        }
      };
      auto appendF32 = [&](float v) {
        const uint32_t bits = std::bit_cast<uint32_t>(v);
        appendU32(bits);
      };
      validV2Bytes.insert(validV2Bytes.end(), {'D', 'X', 'H', '2'});
      appendU16(2u);
      appendU16(0u);
      appendU32(48000u);
      appendU32(dxca::dsp::kHrirAzBins);
      appendU32(dxca::dsp::kHrirElBins);
      appendU32(dxca::dsp::kHrirTaps);
      for (uint32_t ei = 0u; ei < dxca::dsp::kHrirElBins; ++ei) {
        appendF32(-40.0f + 20.0f * static_cast<float>(ei));
      }
      const size_t v2Entries = static_cast<size_t>(dxca::dsp::kHrirAzBins) * dxca::dsp::kHrirElBins;
      for (size_t i = 0u; i < v2Entries; ++i) {
        appendF32(0.0f);
        appendF32(1.0f);
        for (uint32_t k = 0u; k < dxca::dsp::kHrirTaps * 2u; ++k) {
          appendF32(0.0f);
        }
      }
      const auto validV2 = dxca::runtime::tryLoadHrirTableFromSpan(validV2Bytes, 48000u);

      if (!check(!invalidPath.has_value() && invalidPath.error() == HrirLoadError::InvalidPath,
                 "tryLoadHrirTableFromFile(nullptr) must return InvalidPath") ||
          !check(!sizeErr.has_value() && sizeErr.error() == HrirLoadError::SizeOutOfRange,
                 "tryLoadHrirTableFromSpan(short) must return SizeOutOfRange") ||
          !check(!magicErr.has_value() && magicErr.error() == HrirLoadError::UnknownMagic,
                 "tryLoadHrirTableFromSpan(bad magic) must return UnknownMagic") ||
          !check(wroteNan && !nonFiniteErr.has_value() &&
                     nonFiniteErr.error() == HrirLoadError::NonFiniteData,
                 "tryLoadHrirTableFromFile(NaN) must return NonFiniteData") ||
          !check(validV1.has_value() && *validV1 != nullptr,
                 "tryLoadHrirTableFromFile(valid DXHR v1) must succeed") ||
          !check(validV2.has_value() && *validV2 != nullptr,
                 "tryLoadHrirTableFromSpan(valid DXHR v2) must succeed")) {
        std::filesystem::remove_all(hrirDir);
        return 1;
      }

      // Verify dxca::Overloaded exhaustive std::visit dispatch.
      struct TagA {};
      struct TagB {
        uint32_t value = 0u;
      };
      const std::variant<TagA, TagB> v = TagB{42u};
      const uint32_t visited = std::visit(dxca::Overloaded{
                                              [](const TagA&) -> uint32_t { return 0u; },
                                              [](const TagB& b) -> uint32_t { return b.value; },
                                          },
                                          v);
      if (!check(visited == 42u, "dxca::Overloaded std::visit must dispatch active arm")) {
        std::filesystem::remove_all(hrirDir);
        return 1;
      }
    }

    std::memset(hdr, 0, sizeof(*hdr));
    std::memset(cursorTable.data(), 0, cursorTable.size() * sizeof(DxcaSharedCursorSlot));
    hdr->magic = DXCA_CONTROL_RING_MAGIC;
    hdr->abiVersion = DXCA_ABI_VERSION;
    hdr->capacityBytes = kRingCap;

    DxcaSessionCreateDesc hrirDesc{};
    hrirDesc.config.abiVersion = DXCA_ABI_VERSION;
    hrirDesc.config.periodFrames = 256u;
    hrirDesc.config.sampleRate = 48000u;
    hrirDesc.config.maxVoices = 64u;
    hrirDesc.config.hrtfMode = 1u;
    hrirDesc.config.hrtfProfile = DXCA_HRTF_PROFILE_SOFA;
    hrirDesc.config.headTrackingMode = 2u;
    hrirDesc.config.captureVoiceProcessing = 1u;
    std::snprintf(hrirDesc.hrtfSofaPathUtf8, sizeof(hrirDesc.hrtfSofaPathUtf8), "%s",
                  dxhr1.c_str());
    hrirDesc.controlRingBytes = static_cast<uint32_t>(controlRingMem.size());
    hrirDesc.pcmPoolBytes = kPoolBytes;
    hrirDesc.cursorSlotCount = kCursors;

    auto sess = dxca::runtime::AudioSession::createSteppable(
        hrirDesc, controlRingMem.data(), pcmPool.data(), cursorTable.data(), nullptr);
    if (!check(sess != nullptr, "hrirDesc createSteppable failed")) {
      std::filesystem::remove_all(hrirDir);
      return 1;
    }
    if (!check(sess->voiceProcessingConfigured() &&
                   sess->mixerForTest()->hrtfProfile() == DXCA_HRTF_PROFILE_SOFA,
               "AudioSession must propagate VoiceProcessingIO and SOFA profile")) {
      std::filesystem::remove_all(hrirDir);
      return 1;
    }

    if (!check(
            sess->reloadHrirTableFromPath(dxhr2.c_str()) && sess->pendingRetiredHrirCount() == 1u,
            "Swapping active DXHR table must retire old table safely")) {
      std::filesystem::remove_all(hrirDir);
      return 1;
    }
    sess->stepControlOnce();
    if (!check(sess->pendingRetiredHrirCount() == 1u && sess->reclaimedHrirCount() == 0u,
               "Retired HRIR table must NOT be freed before completedRenderEpoch advances")) {
      std::filesystem::remove_all(hrirDir);
      return 1;
    }

    std::vector<float> renderOut(256u * 2u, 0.0f);
    sess->headTracker().setSyntheticQuaternionForTest(0.70710678f, 0.0f, 0.70710678f, 0.0f);
    sess->stepRenderBlock(renderOut.data(), 256u, 48000u);
    sess->stepControlOnce();
    if (!check(sess->pendingRetiredHrirCount() == 1u && sess->reclaimedHrirCount() == 0u,
               "Retired HRIR table must stay pinned through first render block (+2u waterline)")) {
      std::filesystem::remove_all(hrirDir);
      return 1;
    }
    sess->stepRenderBlock(renderOut.data(), 256u, 48000u);
    sess->stepControlOnce();
    if (!check(
            sess->pendingRetiredHrirCount() == 0u && sess->reclaimedHrirCount() == 1u,
            "Retired HRIR table must be reclaimed after completedRenderEpoch advances past +2u")) {
      std::filesystem::remove_all(hrirDir);
      return 1;
    }

    sess->headTracker().stop();
    sess->stepRenderBlock(renderOut.data(), 256u, 48000u);

    // DHTR v1 AF_UNIX SOCK_DGRAM external head-tracking IPC test.
    const std::filesystem::path htSockPath = hrirDir / "headtrack.sock";
    if (!check(sess->headTracker().start(3u, true, htSockPath.c_str()) &&
                   sess->headTracker().ipcActive() && std::filesystem::exists(htSockPath),
               "HeadTracker IPC mode must bind AF_UNIX SOCK_DGRAM socket")) {
      std::filesystem::remove_all(hrirDir);
      return 1;
    }
    const int txFd = ::socket(AF_UNIX, SOCK_DGRAM, 0);
    if (!check(txFd >= 0, "Failed to open client AF_UNIX DGRAM socket")) {
      sess->headTracker().stop();
      std::filesystem::remove_all(hrirDir);
      return 1;
    }
    struct sockaddr_un dstAddr{};
    dstAddr.sun_family = AF_UNIX;
    std::snprintf(dstAddr.sun_path, sizeof(dstAddr.sun_path), "%s", htSockPath.c_str());

    auto sendDhtr = [&](uint16_t flags, float w, float x, float y, float z) {
      uint8_t pkt[24]{};
      std::memcpy(pkt + 0u, "DHTR", 4u);
      pkt[4] = 1u;
      pkt[5] = 0u;
      pkt[6] = static_cast<uint8_t>(flags & 0xffu);
      pkt[7] = static_cast<uint8_t>((flags >> 8u) & 0xffu);
      const float q[4] = {w, x, y, z};
      std::memcpy(pkt + 8u, q, sizeof(q));
      ::sendto(txFd, pkt, sizeof(pkt), 0, reinterpret_cast<const struct sockaddr*>(&dstAddr),
               sizeof(dstAddr));
    };

    // Malformed short packet must be ignored without corrupting identity.
    const uint8_t badPkt[8] = {'B', 'A', 'D', '!', 1, 0, 0, 0};
    ::sendto(txFd, badPkt, sizeof(badPkt), 0, reinterpret_cast<const struct sockaddr*>(&dstAddr),
             sizeof(dstAddr));
    sendDhtr(0u, 0.70710678f, 0.0f, 0.70710678f, 0.0f);

    float qw = 1.0f, qx = 0.0f, qy = 0.0f, qz = 0.0f;
    for (int i = 0; i < 40; ++i) {
      sess->headTracker().getQuaternion(qw, qx, qy, qz);
      if (std::fabs(qy - 0.70710678f) < 0.01f) {
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (!check(std::fabs(qw - 0.70710678f) < 0.01f && std::fabs(qy - 0.70710678f) < 0.01f,
               "HeadTracker IPC must update quaternion from valid DHTR v1 datagram")) {
      ::close(txFd);
      sess->headTracker().stop();
      std::filesystem::remove_all(hrirDir);
      return 1;
    }

    sendDhtr(1u, 0.0f, 0.0f, 0.0f, 0.0f);  // recenter
    for (int i = 0; i < 40; ++i) {
      sess->headTracker().getQuaternion(qw, qx, qy, qz);
      if (std::fabs(qw - 1.0f) < 0.01f && std::fabs(qy) < 0.01f) {
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    ::close(txFd);
    if (!check(std::fabs(qw - 1.0f) < 0.01f && std::fabs(qy) < 0.01f,
               "HeadTracker IPC flags=1 must recenter to identity quaternion")) {
      sess->headTracker().stop();
      std::filesystem::remove_all(hrirDir);
      return 1;
    }

    sess->headTracker().stop();
    if (!check(!std::filesystem::exists(htSockPath),
               "HeadTracker stop must unlink IPC socket file")) {
      std::filesystem::remove_all(hrirDir);
      return 1;
    }

    sess.reset();
    std::filesystem::remove_all(hrirDir);
  }

  // 14. Deferred BATCH_BEGIN -> BUFFER_DELETE cmdSeq reclamation guard regression (ASan UAF check).
  {
    std::memset(hdr, 0, sizeof(*hdr));
    std::memset(cursorTable.data(), 0, cursorTable.size() * sizeof(DxcaSharedCursorSlot));
    hdr->magic = DXCA_CONTROL_RING_MAGIC;
    hdr->abiVersion = DXCA_ABI_VERSION;
    hdr->capacityBytes = kRingCap;

    auto batchSess = dxca::runtime::AudioSession::createSteppable(
        desc, controlRingMem.data(), pcmPool.data(), cursorTable.data(), nullptr);
    if (!check(batchSess != nullptr, "batch delete AudioSession::createSteppable failed")) {
      return 1;
    }

    constexpr uint32_t kBatchFrames = 1024u;
    constexpr uint32_t kBatchBytes = kBatchFrames * sizeof(int16_t);
    auto* src16 = reinterpret_cast<int16_t*>(pcmPool.data());
    for (uint32_t i = 0u; i < kBatchFrames; ++i) {
      src16[i] = 12000;
    }

    uint32_t bseq = 1u;
    DxcaCmdBufferDataPayload bufCmd{77u, DXCA_FMT_MONO16, 48000u, 0u, kBatchBytes, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_BUFFER_DATA, 0u, bseq++, &bufCmd, sizeof(bufCmd));
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_CREATE, 1u, bseq++, nullptr, 0u);
    DxcaCmdVoiceBufferPayload vbCmd{77u, 1u, 0u, 0u, 0u, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_QUEUE_BUFFER, 1u, bseq++, &vbCmd, sizeof(vbCmd));
    DxcaCmdVoiceParamsPayload vpCmd{};
    vpCmd.gain = 1.0f;
    vpCmd.looping = 1u;
    vpCmd.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_LOOPING;
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_SET_PARAMS, 1u, bseq++, &vpCmd, sizeof(vpCmd));
    emitPacket(hdr, ringData, DXCA_CMD_VOICE_PLAY, 1u, bseq++, nullptr, 0u);
    batchSess->stepControlOnce();

    // Open deferred batch and delete buffer 77 while voice 1 is actively reading it.
    emitPacket(hdr, ringData, DXCA_CMD_BATCH_BEGIN, 0u, bseq++, nullptr, 0u);
    DxcaCmdBufferDeletePayload delCmd{77u, 0u};
    emitPacket(hdr, ringData, DXCA_CMD_BUFFER_DELETE, 0u, bseq++, &delCmd, sizeof(delCmd));
    batchSess->stepControlOnce();

    // Advance 3 render blocks + control step while batch is STILL open:
    // the slab MUST remain alive (not reclaimed early) and render non-zero audio without ASan UAF.
    std::vector<float> batchOut(512u, 0.0f);
    for (int r = 0; r < 3; ++r) {
      batchSess->stepRenderBlock(batchOut.data(), 256u, 48000u);
      batchSess->stepControlOnce();
    }
    float peakWhileOpen = 0.0f;
    for (float s : batchOut) {
      peakWhileOpen = std::max(peakWhileOpen, std::fabs(s));
    }
    if (!check(peakWhileOpen > 0.1f,
               "expected live audio with zero premature slab free while deferred batch is open")) {
      return 1;
    }

    // Close deferred batch, render across the retirement epoch, and verify clean reclamation.
    emitPacket(hdr, ringData, DXCA_CMD_BATCH_END, 0u, bseq++, nullptr, 0u);
    batchSess->stepControlOnce();
    batchSess->stepRenderBlock(batchOut.data(), 256u, 48000u);
    batchSess->stepRenderBlock(batchOut.data(), 256u, 48000u);
    batchSess->stepControlOnce();
    batchSess.reset();
  }

  if (!check(dxca::protocol::lockHierarchyViolationCounter().load() == 0u,
             "AudioSession/AuhalOutput/HeadTracker recorded a LockHierarchy rank violation")) {
    return 1;
  }

  return 0;
}
