#include "dxca/runtime/audio_session.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <thread>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "audio_session_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

bool emitPacket(DxcaSharedControlRingHeader* hdr,
                uint8_t* ringData,
                uint16_t opcode,
                uint32_t voiceId,
                uint32_t seq,
                const void* payload,
                uint32_t payloadBytes) {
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
  constexpr uint32_t kPoolBytes = 1024u * 1024u;
  constexpr uint32_t kCursors = 16u;

  std::vector<uint8_t> controlRingMem(sizeof(DxcaSharedControlRingHeader) + kRingCap, 0u);
  std::vector<uint8_t> pcmPool(kPoolBytes, 0u);
  std::vector<DxcaSharedCursorSlot> cursorTable(kCursors);

  auto* hdr = reinterpret_cast<DxcaSharedControlRingHeader*>(controlRingMem.data());
  hdr->magic = DXCA_CONTROL_RING_MAGIC;
  hdr->abiVersion = DXCA_ABI_VERSION;
  hdr->capacityBytes = kRingCap;
  uint8_t* ringData = reinterpret_cast<uint8_t*>(hdr + 1);

  const std::filesystem::path tapPath =
      std::filesystem::temp_directory_path() / "dxca_audio_session_spec.wav";
  std::filesystem::remove(tapPath);

  DxcaSessionCreateDesc desc{};
  desc.config.abiVersion = DXCA_ABI_VERSION;
  desc.config.periodFrames = 256u;
  desc.config.sampleRate = 48000u;
  desc.config.maxVoices = 64u;
  desc.config.asyncSubmitEnabled = 1u;
  desc.controlRingBytes = static_cast<uint32_t>(controlRingMem.size());
  desc.pcmPoolBytes = kPoolBytes;
  desc.cursorSlotCount = kCursors;
  std::snprintf(desc.tapWavPathUtf8, sizeof(desc.tapWavPathUtf8), "%s", tapPath.c_str());

  // Use deterministic software fallback clock so unit test runs cleanly in headless CI as well.
  auto session = dxca::runtime::AudioSession::create(desc, controlRingMem.data(), pcmPool.data(),
                                                     cursorTable.data(), true);
  if (!check(session != nullptr, "AudioSession::create failed")) {
    return 1;
  }

  // Generate 4 x 256-frame 1500 Hz mono PCM16 buffers in SharedPcmPool and queue on voice 1.
  constexpr uint32_t kChunkFrames = 256u;
  constexpr uint32_t kChunkBytes = kChunkFrames * sizeof(int16_t);
  uint32_t seq = 1u;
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

  // Test epoch retirement & reclamation by replacing buffer 1 and waiting for epoch >= retireEpoch.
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
  while (std::chrono::steady_clock::now() < reclaimDeadline && session->reclaimedSlabCount() == 0u) {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  if (!check(session->reclaimedSlabCount() >= 1u, "expected epoch-reclaimed slab after replacement")) {
    return 1;
  }

  // Verify 8-byte contigToEnd boundary wrap does not stall readOffset or drop packets.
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
          kRingCap - static_cast<uint32_t>(__atomic_load_n(&hdr->writeOffset, __ATOMIC_RELAXED) & mask);
      const uint32_t maxPad = rem - 24u;
      const uint32_t padPayload = maxPad >= 256u ? 256u : maxPad;
      emitPacket(hdr, ringData, DXCA_CMD_NOP, 0u, seq++, nullptr, padPayload);
      session->ringDoorbell(1u);
    }
    DxcaCmdFlushSyncPayload preWrap{syncSeq++};
    // Keep ring at exact (kRingCap - 8) before emitting wrapped packet.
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

  // Also test synchronous upload fallback path.
  int16_t syncSamples[128] = {};
  if (!check(session->uploadBufferSync(10u, DXCA_FMT_MONO16, 48000u, syncSamples, sizeof(syncSamples)),
             "sync upload failed")) {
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

  return 0;
}
