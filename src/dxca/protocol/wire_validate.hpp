// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <cstdint>

namespace dxca::protocol {

inline constexpr uint32_t kControlPacketHeaderBytes = 16u;
inline constexpr uint32_t kControlMaxPayloadBytes = 256u;

enum class ControlRingDrainAction : uint8_t {
  Idle = 0u,
  SkipWrapPad = 1u,
  DispatchPacket = 2u,
  DropAndSkip = 3u,
};

struct ControlRingDrainStep {
  ControlRingDrainAction action = ControlRingDrainAction::Idle;
  uint64_t nextRead = 0u;
  uint32_t ringPos = 0u;
  uint32_t payloadBytes = 0u;
  uint32_t dropped = 0u;
};

// Exact C++ mirror of DxcaCore.ControlRing.drainStep and AudioSession::drainControlRing().
inline ControlRingDrainStep stepControlRingDrain(uint32_t capacity,
                                                 uint64_t readOffset,
                                                 uint64_t writeOffset,
                                                 uint32_t pktPayloadBytes) noexcept {
  ControlRingDrainStep res{};
  if (readOffset >= writeOffset) {
    res.action = ControlRingDrainAction::Idle;
    res.nextRead = readOffset;
    return res;
  }
  if (capacity == 0u) {
    res.action = ControlRingDrainAction::DropAndSkip;
    res.nextRead = writeOffset;
    res.dropped = 1u;
    return res;
  }
  const uint64_t avail = writeOffset - readOffset;
  const uint32_t ringPos = static_cast<uint32_t>(readOffset % capacity);
  const uint32_t contigToEnd = capacity - ringPos;

  if (contigToEnd < kControlPacketHeaderBytes) {
    if (avail < contigToEnd) {
      res.action = ControlRingDrainAction::DropAndSkip;
      res.nextRead = writeOffset;
      res.dropped = 1u;
      return res;
    }
    res.action = ControlRingDrainAction::SkipWrapPad;
    res.nextRead = readOffset + contigToEnd;
    return res;
  }
  if (avail < kControlPacketHeaderBytes) {
    res.action = ControlRingDrainAction::DropAndSkip;
    res.nextRead = writeOffset;
    res.dropped = 1u;
    return res;
  }

  const uint64_t totalBytes =
      static_cast<uint64_t>(kControlPacketHeaderBytes) + static_cast<uint64_t>(pktPayloadBytes);
  if (pktPayloadBytes > kControlMaxPayloadBytes || (pktPayloadBytes % 8u) != 0u ||
      totalBytes > avail || totalBytes > contigToEnd) {
    const uint64_t cand =
        (pktPayloadBytes == 0u && totalBytes <= contigToEnd && totalBytes <= avail)
            ? (readOffset + kControlPacketHeaderBytes)
            : (readOffset + contigToEnd);
    res.action = ControlRingDrainAction::DropAndSkip;
    res.nextRead = (cand > writeOffset) ? writeOffset : cand;
    res.dropped = 1u;
    return res;
  }

  res.action = ControlRingDrainAction::DispatchPacket;
  res.nextRead = readOffset + totalBytes;
  res.ringPos = ringPos;
  res.payloadBytes = pktPayloadBytes;
  return res;
}

// Area 2a: DXHR v1 & v2 custom HRIR dataset header validation (DxcaCore.WireValidate).
inline constexpr uint32_t kDxhrMagic = 0x52485844u;  // "DXHR" little-endian
inline constexpr uint64_t kDxhrV1HeaderBytes = 20u;
inline constexpr uint64_t kDxhrV1MaxFileBytes = 4u * 1024u * 1024u;
inline constexpr uint32_t kDxhrV1AzBins = 24u;
inline constexpr uint32_t kDxhrV1ElBins = 5u;
inline constexpr uint32_t kDxhrV1Taps = 32u;

inline bool validateDxhrV1Header(uint32_t magic,
                                 uint64_t fileBytes,
                                 uint32_t azBins,
                                 uint32_t elBins,
                                 uint32_t taps) noexcept {
  if (magic != kDxhrMagic || fileBytes < kDxhrV1HeaderBytes || fileBytes > kDxhrV1MaxFileBytes) {
    return false;
  }
  if (azBins != kDxhrV1AzBins || elBins != kDxhrV1ElBins || taps != kDxhrV1Taps) {
    return false;
  }
  const uint64_t entryCount = static_cast<uint64_t>(azBins) * static_cast<uint64_t>(elBins);
  const uint64_t needBytes =
      kDxhrV1HeaderBytes + entryCount * (2u + 2u * static_cast<uint64_t>(taps) * 4u);
  return fileBytes >= needBytes;
}

inline constexpr uint64_t kDxhrV2HeaderBytes = 48u;
inline constexpr uint64_t kDxhrV2MaxFileBytes = 16u * 1024u * 1024u;

inline bool validateDxhrV2Header(uint32_t magic,
                                 uint32_t version,
                                 uint64_t fileBytes,
                                 uint32_t sampleRate,
                                 uint32_t azBins,
                                 uint32_t elBins,
                                 uint32_t taps) noexcept {
  if (magic != kDxhrMagic || version != 2u || fileBytes < kDxhrV2HeaderBytes ||
      fileBytes > kDxhrV2MaxFileBytes) {
    return false;
  }
  if (sampleRate < 8000u || sampleRate > 192000u) {
    return false;
  }
  if (azBins < 1u || azBins > 360u || elBins < 1u || elBins > 181u) {
    return false;
  }
  if (taps != 32u && taps != 64u && taps != 128u) {
    return false;
  }
  const uint64_t entryCount = static_cast<uint64_t>(azBins) * static_cast<uint64_t>(elBins);
  const uint64_t needBytes =
      kDxhrV2HeaderBytes + entryCount * (4u + 2u * static_cast<uint64_t>(taps) * 4u);
  return fileBytes >= needBytes;
}

// Area 2b: DTTS v1 TTS IPC response header validation.
inline constexpr uint32_t kDttsMagic = 0x53545444u;  // "DTTS" little-endian
inline constexpr uint16_t kDttsVersion = 1u;
inline constexpr uint32_t kDttsMaxPayloadBytes = 32u * 1024u * 1024u;

inline bool validateDttsResponseHeader(uint32_t magic,
                                       uint16_t version,
                                       uint32_t status,
                                       uint32_t payloadBytes) noexcept {
  return magic == kDttsMagic && version == kDttsVersion && status == 0u &&
         payloadBytes <= kDttsMaxPayloadBytes;
}

// Area 2c: DHTR v1 Head-Tracking IPC datagram header validation.
inline constexpr uint32_t kDhtrMagic = 0x52544844u;  // "DHTR" little-endian
inline constexpr uint16_t kDhtrVersion = 1u;
inline constexpr uint64_t kDhtrMinBytes = 24u;

enum class DhtrAction : uint8_t {
  Reject = 0u,
  Orientation = 1u,
  Recenter = 2u,
};

inline DhtrAction validateDhtrDatagramHeader(uint64_t datagramLen,
                                             uint32_t magic,
                                             uint16_t version,
                                             uint16_t flags) noexcept {
  if (datagramLen < kDhtrMinBytes || magic != kDhtrMagic || version != kDhtrVersion) {
    return DhtrAction::Reject;
  }
  if (flags == 1u) {
    return DhtrAction::Recenter;
  }
  if (flags == 0u) {
    return DhtrAction::Orientation;
  }
  return DhtrAction::Reject;
}

// Area 2d: XACT WaveBank (WBND) header, wave slice, and name slice validation.
inline constexpr uint32_t kWbndMagic = 0x444E4257u;  // "WBND" little-endian
inline constexpr uint64_t kWbndMinBytes = 52u;
inline constexpr uint32_t kWbndMaxEntries = 65536u;

inline bool validateWaveBankHeader(uint32_t magic,
                                   uint32_t version,
                                   uint64_t fileBytes,
                                   uint32_t bankDataOff,
                                   uint32_t bankDataLen,
                                   uint32_t entryMetaOff,
                                   uint32_t entryMetaLen,
                                   uint32_t waveDataOff,
                                   uint32_t waveDataLen,
                                   uint32_t entryCount,
                                   uint32_t elemMetaSize,
                                   bool compactFormat) noexcept {
  if (magic != kWbndMagic || fileBytes < kWbndMinBytes || version < 40u || version > 64u) {
    return false;
  }
  const uint64_t segBase = (version >= 42u) ? 12u : 8u;
  if (segBase + 40u > fileBytes) {
    return false;
  }
  if (bankDataLen < 80u ||
      static_cast<uint64_t>(bankDataOff) + static_cast<uint64_t>(bankDataLen) > fileBytes ||
      static_cast<uint64_t>(waveDataOff) + static_cast<uint64_t>(waveDataLen) > fileBytes) {
    return false;
  }
  if (entryCount > kWbndMaxEntries) {
    return false;
  }
  const uint64_t stride = compactFormat ? 4u : ((elemMetaSize >= 24u) ? elemMetaSize : 24u);
  const uint64_t metaNeeded = static_cast<uint64_t>(entryCount) * stride;
  if (static_cast<uint64_t>(entryMetaOff) + metaNeeded > fileBytes || metaNeeded > entryMetaLen) {
    return false;
  }
  return true;
}

inline bool validateWaveEntrySlice(uint64_t fileBytes,
                                   uint32_t waveDataBaseOff,
                                   uint32_t playOffset,
                                   uint32_t playLength) noexcept {
  if (playLength == 0u) {
    return false;
  }
  const uint64_t absOff = static_cast<uint64_t>(waveDataBaseOff) + static_cast<uint64_t>(playOffset);
  return absOff + static_cast<uint64_t>(playLength) <= fileBytes;
}

inline bool validateWaveEntryNameSlice(uint64_t fileBytes,
                                       uint32_t entryNamesOff,
                                       uint32_t entryNamesLen,
                                       uint32_t elemNameSize,
                                       uint32_t idx) noexcept {
  if (elemNameSize == 0u) {
    return false;
  }
  const uint64_t endRel =
      (static_cast<uint64_t>(idx) + 1u) * static_cast<uint64_t>(elemNameSize);
  return static_cast<uint64_t>(entryNamesOff) + endRel <= fileBytes &&
         endRel <= static_cast<uint64_t>(entryNamesLen);
}

// Area 3: XAudio2 send-graph strict processing-stage monotonicity guard.
inline bool sendEdgeAllowed(uint32_t srcStage,
                            uint32_t dstStage,
                            bool srcActive,
                            bool dstActive) noexcept {
  return srcActive && dstActive && srcStage < dstStage;
}

}  // namespace dxca::protocol
