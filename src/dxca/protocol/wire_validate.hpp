// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BRG-1.2, F-BRG-1.3, F-BRG-1.4, F-BACK-1.3, F-BACK-1.4, F-BACK-1.5, F-XA2-1.1, F-XA2-1.3, F-WINMM-1.1, F-DMUS-1.1, F-XACT-1.1, F-SAPI-1.1 | lean: DxcaCore.WireValidate, DxcaCore.AssetCodecs, DxcaCore.PoolAndQueue, DxcaCore.BridgeRoundTrip, DxcaCore.IdSpace, DxcaCore.RtPeripherals, DxcaCore.GraphAndHrir, DxcaCore.OpenAlAndDspBounds
#pragma once

#include "dxca/generated/id_space.generated.hpp"
#include "dxca/generated/midi_tables.generated.hpp"
#include "dxca/id_space.h"

#include <cstdint>

static_assert(DXCA_ID_MAX_VOICES == dxca::generated::id_space::kMaxVoices);
static_assert(DXCA_ID_MAX_BUFFERS == dxca::generated::id_space::kMaxBuffers);
static_assert(DXCA_ID_MAX_VOICE_QUEUE == dxca::generated::id_space::kMaxVoiceQueue);
static_assert(DXCA_ID_MAX_EFX_EFFECTS == dxca::generated::id_space::kMaxEfxEffects);
static_assert(DXCA_ID_MAX_EFX_FILTERS == dxca::generated::id_space::kMaxEfxFilters);
static_assert(DXCA_ID_MAX_AUX_SLOTS == dxca::generated::id_space::kMaxAuxSlots);
static_assert(DXCA_OPENAL_VOICE_BASE == dxca::generated::id_space::kOpenAlVoiceBase &&
              DXCA_OPENAL_VOICE_COUNT == dxca::generated::id_space::kOpenAlVoiceCount);
static_assert(DXCA_DSOUND_VOICE_BASE == dxca::generated::id_space::kDsoundVoiceBase &&
              DXCA_DSOUND_VOICE_COUNT == dxca::generated::id_space::kDsoundVoiceCount);
static_assert(DXCA_XAUDIO2_VOICE_BASE == dxca::generated::id_space::kXAudio2VoiceBase &&
              DXCA_XAUDIO2_VOICE_COUNT == dxca::generated::id_space::kXAudio2VoiceCount);
static_assert(DXCA_XACT_VOICE_BASE == dxca::generated::id_space::kXactVoiceBase &&
              DXCA_XACT_VOICE_COUNT == dxca::generated::id_space::kXactVoiceCount);
static_assert(DXCA_WASAPI_VOICE_BASE == dxca::generated::id_space::kWasapiVoiceBase &&
              DXCA_WASAPI_VOICE_COUNT == dxca::generated::id_space::kWasapiVoiceCount);
static_assert(DXCA_SAPI_VOICE_BASE == dxca::generated::id_space::kSapiVoiceBase &&
              DXCA_SAPI_VOICE_COUNT == dxca::generated::id_space::kSapiVoiceCount);
static_assert(DXCA_ASIO_VOICE_BASE == dxca::generated::id_space::kAsioVoiceBase &&
              DXCA_ASIO_VOICE_COUNT == dxca::generated::id_space::kAsioVoiceCount);
static_assert(DXCA_DMUS_VOICE_BASE == dxca::generated::id_space::kDmusVoiceBase &&
              DXCA_DMUS_VOICE_COUNT == dxca::generated::id_space::kDmusVoiceCount);
static_assert(DXCA_OPENAL_BUFFER_BASE == dxca::generated::id_space::kOpenAlBufferBase &&
              DXCA_OPENAL_BUFFER_COUNT == dxca::generated::id_space::kOpenAlBufferCount);
static_assert(DXCA_DSOUND_BUFFER_BASE == dxca::generated::id_space::kDsoundBufferBase &&
              DXCA_DSOUND_BUFFER_COUNT == dxca::generated::id_space::kDsoundBufferCount);
static_assert(DXCA_XAUDIO2_BUFFER_BASE == dxca::generated::id_space::kXAudio2BufferBase &&
              DXCA_XAUDIO2_BUFFER_COUNT == dxca::generated::id_space::kXAudio2BufferCount);
static_assert(DXCA_XACT_BUFFER_BASE == dxca::generated::id_space::kXactBufferBase &&
              DXCA_XACT_BUFFER_COUNT == dxca::generated::id_space::kXactBufferCount);
static_assert(DXCA_DMUS_BUFFER_BASE == dxca::generated::id_space::kDmusBufferBase &&
              DXCA_DMUS_BUFFER_COUNT == dxca::generated::id_space::kDmusBufferCount);
static_assert(DXCA_ASIO_BUFFER_BASE == dxca::generated::id_space::kAsioBufferBase &&
              DXCA_ASIO_BUFFER_COUNT == dxca::generated::id_space::kAsioBufferCount);
static_assert(DXCA_WASAPI_BUFFER_BASE == dxca::generated::id_space::kWasapiBufferBase &&
              DXCA_WASAPI_BUFFER_COUNT == dxca::generated::id_space::kWasapiBufferCount);
static_assert(DXCA_SAPI_BUFFER_BASE == dxca::generated::id_space::kSapiBufferBase &&
              DXCA_SAPI_BUFFER_COUNT == dxca::generated::id_space::kSapiBufferCount);
static_assert(DXCA_OPENAL_EFFECT_BASE == dxca::generated::id_space::kOpenAlEffectBase &&
              DXCA_OPENAL_EFFECT_COUNT == dxca::generated::id_space::kOpenAlEffectCount);
static_assert(DXCA_DSOUND_FX_EFFECT_BASE == dxca::generated::id_space::kDsoundFxEffectBase &&
              DXCA_DSOUND_FX_EFFECT_COUNT == dxca::generated::id_space::kDsoundFxEffectCount);
static_assert(DXCA_DSOUND_EAX_EFFECT_BASE == dxca::generated::id_space::kDsoundEaxEffectBase &&
              DXCA_DSOUND_EAX_EFFECT_COUNT == dxca::generated::id_space::kDsoundEaxEffectCount);
static_assert(DXCA_OPENAL_EAX20_EFFECT_ID == dxca::generated::id_space::kOpenAlEax20EffectId);
static_assert(DXCA_XAUDIO2_FX_EFFECT_ID == dxca::generated::id_space::kXAudio2FxEffectId);
static_assert(DXCA_XAUDIO2_REVERB_EFFECT_ID == dxca::generated::id_space::kXAudio2ReverbEffectId);
static_assert(DXCA_OPENAL_FILTER_BASE == dxca::generated::id_space::kOpenAlFilterBase &&
              DXCA_OPENAL_FILTER_COUNT == dxca::generated::id_space::kOpenAlFilterCount);
static_assert(DXCA_XAUDIO2_FILTER_BASE == dxca::generated::id_space::kXAudio2FilterBase &&
              DXCA_XAUDIO2_FILTER_COUNT == dxca::generated::id_space::kXAudio2FilterCount);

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

// Area 5 (Candidate 2): Generic 64-bit table entry slices, XACT SDBK/XGSF, DMusic SMF/RIFF, ADPCM/xWMA.
inline constexpr uint32_t kSdbkMagic = 0x4B424453u;  // "SDBK" little-endian
inline constexpr uint32_t kXgsfMagic = 0x46534758u;  // "XGSF" little-endian
inline constexpr uint32_t kMthdMagic = 0x6468544Du;  // "MThd" little-endian
inline constexpr uint32_t kMaxSmfTracks = 64u;
inline constexpr uint16_t kWaveFormatWmaAudio2 = 0x0161u;
inline constexpr uint16_t kWaveFormatWmaAudio3 = 0x0162u;

inline bool validateTableEntrySlice(uint64_t fileBytes,
                                    uint32_t tableOff,
                                    uint32_t idx,
                                    uint32_t stride) noexcept {
  if (stride == 0u) {
    return false;
  }
  const uint64_t endRel = (static_cast<uint64_t>(idx) + 1u) * static_cast<uint64_t>(stride);
  return static_cast<uint64_t>(tableOff) + endRel <= fileBytes;
}

inline bool validateSoundBankHeader(uint32_t magic,
                                    uint32_t version,
                                    uint64_t fileBytes,
                                    uint32_t simpleCount,
                                    uint32_t complexCount) noexcept {
  return magic == kSdbkMagic && fileBytes >= 48u && version >= 35u && version <= 64u &&
         (static_cast<uint64_t>(simpleCount) + static_cast<uint64_t>(complexCount)) <= 65536u;
}

inline bool validateGlobalSettingsHeader(uint32_t magic,
                                         uint32_t version,
                                         uint64_t fileBytes,
                                         uint32_t catCount,
                                         uint32_t varCount,
                                         uint32_t rpcCount) noexcept {
  return magic == kXgsfMagic && fileBytes >= 32u && version >= 35u && version <= 64u &&
         catCount <= 64u && varCount <= 256u && rpcCount <= 1024u;
}

inline bool validateSmfHeader(uint32_t magic,
                              uint64_t fileBytes,
                              uint32_t hdrLen,
                              uint16_t format,
                              uint16_t numTracks,
                              uint16_t division) noexcept {
  return magic == kMthdMagic && fileBytes >= 14u && hdrLen >= 6u &&
         (8u + static_cast<uint64_t>(hdrLen)) <= fileBytes && format <= 2u && numTracks >= 1u &&
         numTracks <= kMaxSmfTracks && division >= 1u && (division & 0x8000u) == 0u;
}

struct RiffChunkStep {
  bool valid = false;
  uint64_t bodyStart = 0u;
  uint64_t bodyLen = 0u;
  uint64_t nextPos = 0u;
};

inline RiffChunkStep stepRiffChunk(uint64_t total, uint64_t pos, uint32_t chunkSize) noexcept {
  RiffChunkStep st{};
  if (pos > total || total - pos < 8u) {
    return st;
  }
  const uint64_t rem = total - (pos + 8u);
  if (static_cast<uint64_t>(chunkSize) > rem) {
    return st;
  }
  const uint64_t padded = ((static_cast<uint64_t>(chunkSize) + 1u) / 2u) * 2u;
  const uint64_t adv = 8u + padded;
  st.valid = true;
  st.bodyStart = pos + 8u;
  st.bodyLen = chunkSize;
  st.nextPos = (adv > total - pos) ? total : (pos + adv);
  return st;
}

inline bool validateMsAdpcmConfig(uint16_t channels, uint16_t blockAlign) noexcept {
  return channels >= 1u && channels <= 2u && blockAlign >= static_cast<uint32_t>(channels) * 7u;
}

inline uint32_t msAdpcmDefaultSamplesPerBlock(uint16_t channels, uint16_t blockAlign) noexcept {
  if (!validateMsAdpcmConfig(channels, blockAlign)) {
    return 0u;
  }
  const uint32_t headerBytes = static_cast<uint32_t>(channels) * 7u;
  return ((static_cast<uint32_t>(blockAlign) - headerBytes) * 2u) / channels + 2u;
}

inline bool validateImaAdpcmConfig(uint16_t channels, uint16_t blockAlign) noexcept {
  return channels >= 1u && channels <= 2u && blockAlign >= static_cast<uint32_t>(channels) * 4u;
}

inline uint32_t imaAdpcmDefaultSamplesPerBlock(uint16_t channels, uint16_t blockAlign) noexcept {
  if (!validateImaAdpcmConfig(channels, blockAlign)) {
    return 0u;
  }
  const uint32_t headerBytes = static_cast<uint32_t>(channels) * 4u;
  return ((static_cast<uint32_t>(blockAlign) - headerBytes) * 2u) / channels + 1u;
}

inline bool validateXwmaFormat(uint16_t resolvedTag,
                               uint16_t channels,
                               uint32_t sampleRate,
                               uint16_t blockAlign) noexcept {
  return (resolvedTag == kWaveFormatWmaAudio2 || resolvedTag == kWaveFormatWmaAudio3) &&
         channels >= 1u && channels <= 8u && sampleRate >= 1000u && sampleRate <= 200000u &&
         blockAlign >= 1u;
}

// Area 6 (Candidate 3): SharedPcmPool upload & patch slice bounds.
inline bool validatePcmPoolSlice(uint64_t poolBytes,
                                 uint32_t poolOffset,
                                 uint32_t byteLength,
                                 bool allowEmpty) noexcept {
  if (!allowEmpty && byteLength == 0u) {
    return false;
  }
  return static_cast<uint64_t>(poolOffset) + static_cast<uint64_t>(byteLength) <= poolBytes;
}

inline bool validatePcmBufferPatch(uint64_t poolBytes,
                                   uint32_t poolOffset,
                                   uint32_t byteLength,
                                   uint64_t dstBytes,
                                   uint32_t dstOffset) noexcept {
  return byteLength > 0u &&
         static_cast<uint64_t>(poolOffset) + static_cast<uint64_t>(byteLength) <= poolBytes &&
         static_cast<uint64_t>(dstOffset) + static_cast<uint64_t>(byteLength) <= dstBytes;
}

// Area 8: PE Control-Ring Writer Plan & SharedPcmPool Allocator (DxcaCore.BridgeRoundTrip).
enum class PeWriteMode : uint8_t {
  None = 0u,
  Direct = 1u,
  WrapPad = 2u,
  WrapNop = 3u,
};

struct PeWritePlan {
  bool ok = false;
  PeWriteMode mode = PeWriteMode::None;
  uint32_t nopPayloadBytes = 0u;
  uint32_t pktRingPos = 0u;
  uint64_t nextWrite = 0u;
};

inline PeWritePlan planPeControlWrite(uint32_t capacity,
                                      uint64_t readOffset,
                                      uint64_t writeOffset,
                                      uint32_t payloadBytes) noexcept {
  PeWritePlan out{};
  if (capacity < kControlPacketHeaderBytes + kControlMaxPayloadBytes || (capacity % 8u) != 0u ||
      payloadBytes > kControlMaxPayloadBytes || (payloadBytes % 8u) != 0u ||
      readOffset > writeOffset || (writeOffset - readOffset) > capacity) {
    return out;
  }
  const uint32_t totalBytes = kControlPacketHeaderBytes + payloadBytes;
  const uint32_t ringPos = static_cast<uint32_t>(writeOffset % capacity);
  const uint32_t contig = capacity - ringPos;
  const uint64_t freeBytes = static_cast<uint64_t>(capacity) - (writeOffset - readOffset);

  if (contig < totalBytes) {
    if (freeBytes < static_cast<uint64_t>(contig) + totalBytes) {
      return out;
    }
    out.ok = true;
    out.pktRingPos = 0u;
    out.nextWrite = writeOffset + contig + totalBytes;
    if (contig < kControlPacketHeaderBytes) {
      out.mode = PeWriteMode::WrapPad;
    } else {
      out.mode = PeWriteMode::WrapNop;
      out.nopPayloadBytes = contig - kControlPacketHeaderBytes;
    }
    return out;
  }

  if (freeBytes < totalBytes) {
    return out;
  }
  out.ok = true;
  out.mode = PeWriteMode::Direct;
  out.pktRingPos = ringPos;
  out.nextWrite = writeOffset + totalBytes;
  return out;
}

struct PcmAllocPlan {
  bool ok = false;
  uint32_t offset = 0u;
  uint32_t nextCursor = 0u;
  bool needsFlush = false;
};

inline PcmAllocPlan planPcmPoolAlloc(uint32_t poolBytes,
                                     uint32_t cursor,
                                     uint32_t byteSize,
                                     uint32_t alignment) noexcept {
  PcmAllocPlan out{};
  if (byteSize == 0u || poolBytes < 2u || byteSize > (poolBytes / 2u)) {
    return out;
  }
  const uint64_t effAlign = (alignment < 16u) ? 16ULL : static_cast<uint64_t>(alignment);
  const uint64_t alignedOff =
      ((static_cast<uint64_t>(cursor) + (effAlign - 1ULL)) / effAlign) * effAlign;
  out.ok = true;
  if (alignedOff + static_cast<uint64_t>(byteSize) > static_cast<uint64_t>(poolBytes)) {
    out.offset = 0u;
    out.nextCursor = byteSize;
    out.needsFlush = true;
  } else {
    out.offset = static_cast<uint32_t>(alignedOff);
    out.nextCursor = static_cast<uint32_t>(alignedOff + byteSize);
    out.needsFlush = false;
  }
  return out;
}

// Area 9: Capture ring split-copy planner (DxcaCore.RtPeripherals).
struct CapturePushPlan {
  bool valid = false;
  uint32_t srcSkip = 0u;
  uint32_t writeLen = 0u;
  uint32_t pos = 0u;
  uint32_t firstLen = 0u;
  uint32_t secondLen = 0u;
  uint32_t overrunDelta = 0u;
  uint64_t nextWriteOff = 0u;
};

inline CapturePushPlan planCaptureRingPush(uint64_t writeOff,
                                           uint64_t readOff,
                                           uint32_t capBytes,
                                           uint32_t byteSize) noexcept {
  CapturePushPlan out{};
  if (capBytes == 0u || byteSize == 0u) {
    return out;
  }
  out.valid = true;
  uint32_t overruns = 0u;
  uint32_t effLen = byteSize;
  uint32_t skip = 0u;
  if (effLen > capBytes) {
    skip = effLen - capBytes;
    effLen = capBytes;
    ++overruns;
  }
  const uint64_t used = (writeOff >= readOff) ? (writeOff - readOff) : 0u;
  if (used + static_cast<uint64_t>(effLen) > static_cast<uint64_t>(capBytes)) {
    ++overruns;
  }
  const uint32_t pos = static_cast<uint32_t>(writeOff % static_cast<uint64_t>(capBytes));
  const uint32_t availTail = capBytes - pos;
  const uint32_t first = (effLen < availTail) ? effLen : availTail;
  out.srcSkip = skip;
  out.writeLen = effLen;
  out.pos = pos;
  out.firstLen = first;
  out.secondLen = effLen - first;
  out.overrunDelta = overruns;
  out.nextWriteOff = writeOff + static_cast<uint64_t>(effLen);
  return out;
}

// Area 10: MIDI 1.0 short-message length and SysEx framing transitions (DxcaCore.RtPeripherals).
inline constexpr uint32_t kMidiInMaxSysExBytes = 256u;

inline uint32_t encodeMidiShortMsgLen(uint8_t status) noexcept {
  return dxca::generated::kMidiShortMsgLenTable[status];
}

struct MidiSysExStep {
  bool nextInSysEx = false;
  bool appendByte = false;
  bool emitEvent = false;
  uint32_t nextAccumLen = 0u;
};

inline MidiSysExStep stepMidiInSysEx(uint32_t accumLen, uint8_t byte) noexcept {
  MidiSysExStep out{};
  if (byte >= 0xF8u) {
    out.nextInSysEx = true;
    out.appendByte = false;
    out.emitEvent = false;
    out.nextAccumLen = accumLen;
    return out;
  }
  const bool canAppend = accumLen < kMidiInMaxSysExBytes;
  const uint32_t afterAppend = canAppend ? (accumLen + 1u) : accumLen;
  if (byte == 0xF7u || byte >= 0x80u) {
    out.nextInSysEx = false;
    out.appendByte = canAppend;
    out.emitEvent = true;
    out.nextAccumLen = 0u;
    return out;
  }
  out.nextInSysEx = true;
  out.appendByte = canAppend;
  out.emitEvent = false;
  out.nextAccumLen = afterAppend;
  return out;
}

// Area 11: XAudio2 voice send-graph DAG edge guard & DXHR v2 binary/LUT bounds (DxcaCore.GraphAndHrir).
inline constexpr uint32_t kXaVoiceKindSource = 0u;
inline constexpr uint32_t kXaVoiceKindSubmix = 1u;
inline constexpr uint32_t kXaVoiceKindMastering = 2u;

inline bool xaudio2SendEdgeAllowed(uint32_t srcKind,
                                   uint32_t srcStage,
                                   uint32_t dstKind,
                                   uint32_t dstStage) noexcept {
  if (dstKind == kXaVoiceKindSource || srcKind == kXaVoiceKindMastering) {
    return false;
  }
  if (srcKind == kXaVoiceKindSource) {
    return dstKind == kXaVoiceKindSubmix || dstKind == kXaVoiceKindMastering;
  }
  if (srcKind == kXaVoiceKindSubmix) {
    if (dstKind == kXaVoiceKindMastering) {
      return true;
    }
    if (dstKind == kXaVoiceKindSubmix) {
      return srcStage < dstStage;
    }
  }
  return false;
}

inline constexpr uint32_t kDxhrV2Magic = 0x32485844u;  // "DXH2" little-endian (disjoint from "DXHR")
inline constexpr uint16_t kDxhrV2Version = 2u;
inline constexpr uint16_t kDxhrV2ValidFlagsMask = 0x0003u;
inline constexpr uint32_t kDxhrV2MaxAzBins = 72u;
inline constexpr uint32_t kDxhrV2MaxElBins = 13u;

inline bool validateDxhrV2Header(uint32_t magic,
                                 uint16_t version,
                                 uint16_t flags,
                                 uint64_t fileBytes,
                                 uint32_t sampleRate,
                                 uint32_t azBins,
                                 uint32_t elBins,
                                 uint32_t taps) noexcept {
  if (magic != kDxhrV2Magic || version != kDxhrV2Version ||
      (flags & ~kDxhrV2ValidFlagsMask) != 0u) {
    return false;
  }
  if (sampleRate < 8000u || sampleRate > 192000u) {
    return false;
  }
  if (azBins == 0u || azBins > kDxhrV2MaxAzBins || elBins == 0u || elBins > kDxhrV2MaxElBins) {
    return false;
  }
  if (taps != 32u && taps != 64u) {
    return false;
  }
  if (fileBytes > kDxhrV1MaxFileBytes) {
    return false;
  }
  const uint64_t headerBytes = 24ULL + 4ULL * static_cast<uint64_t>(elBins);
  const uint64_t entryStride = 8ULL + 8ULL * static_cast<uint64_t>(taps);
  const uint64_t entryCount = static_cast<uint64_t>(azBins) * static_cast<uint64_t>(elBins);
  const uint64_t needed = headerBytes + entryCount * entryStride;
  return fileBytes >= needed;
}

struct HrirBilinearIdx {
  bool valid = false;
  uint32_t i00 = 0u;
  uint32_t i10 = 0u;
  uint32_t i01 = 0u;
  uint32_t i11 = 0u;
};

inline HrirBilinearIdx planHrirBilinearLookup(uint32_t azBins,
                                              uint32_t elBins,
                                              uint32_t azIdx,
                                              uint32_t elIdx) noexcept {
  HrirBilinearIdx out{};
  if (azBins == 0u || elBins == 0u || azIdx >= azBins || elIdx >= elBins) {
    return out;
  }
  const uint32_t azNext = (azIdx + 1u) % azBins;
  const uint32_t elNext = (elIdx + 1u < elBins) ? (elIdx + 1u) : elIdx;
  out.valid = true;
  out.i00 = elIdx * azBins + azIdx;
  out.i10 = elIdx * azBins + azNext;
  out.i01 = elNext * azBins + azIdx;
  out.i11 = elNext * azBins + azNext;
  return out;
}

// Area 12: Resampler & HRIR history index bounds (DxcaCore.OpenAlAndDspBounds).
inline uint32_t wrapResampleIndex(int64_t idx, uint32_t frameCount, bool wrapLoop) noexcept {
  if (frameCount == 0u) {
    return 0u;
  }
  const int64_t fc = static_cast<int64_t>(frameCount);
  if (idx < 0) {
    if (!wrapLoop) {
      return 0u;
    }
    const int64_t rem = idx % fc;
    return static_cast<uint32_t>(rem < 0 ? (rem + fc) : rem);
  }
  if (idx >= fc) {
    return wrapLoop ? static_cast<uint32_t>(idx % fc) : (frameCount - 1u);
  }
  return static_cast<uint32_t>(idx);
}

inline uint32_t hrirHistoryReadIdx(uint32_t writeIdx,
                                   uint32_t delay,
                                   uint32_t tap,
                                   uint32_t taps) noexcept {
  if (taps == 0u) {
    return 0u;
  }
  const uint32_t histSize = taps * 2u;
  const uint32_t effDelay = (delay < taps) ? delay : (taps - 1u);
  const uint32_t effTap = (tap < taps) ? tap : (taps - 1u);
  return ((writeIdx % histSize) + histSize - (effDelay + effTap)) % histSize;
}

}  // namespace dxca::protocol
