// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-XA2-1.1 | lean: DxcaCore.WireValidate, DxcaCore.SystemGuards
#pragma once

#include "dxca/generated/system_guards.generated.hpp"
#include "dxca/protocol/com_lifecycle.hpp"
#include "dxca/protocol/wire_validate.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <mfobjects.h>
#include <mftransform.h>
#include <objbase.h>
#endif

namespace dxca::xaudio2 {

inline constexpr uint16_t kWaveFormatWmaAudio2 = 0x0161u;
inline constexpr uint16_t kWaveFormatWmaAudio3 = 0x0162u;

struct XwmaFormatConfig {
  uint16_t formatTag = 0u;
  uint16_t channels = 0u;
  uint32_t sampleRate = 0u;
  uint32_t avgBytesPerSec = 0u;
  uint16_t blockAlign = 0u;
  uint16_t bitsPerSample = 16u;
  std::vector<uint8_t> extraData{};
};

struct XwmaBufferMeta {
  const uint32_t* decodedPacketCumulativeBytes = nullptr;
  uint32_t packetCount = 0u;
};

using XwmaPacketDecodeFn = bool (*)(std::span<const uint8_t> packet,
                                    const XwmaFormatConfig& cfg,
                                    std::vector<int16_t>& outS16,
                                    void* user);

inline uint16_t matchWmaSubformatTag(std::span<const uint8_t> subformat16) noexcept {
  if (subformat16.size() < 16u) {
    return 0u;
  }
  static constexpr std::array<uint8_t, 12> kBaseTail = {
      0x00u, 0x00u, 0x10u, 0x00u, 0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u};
  if (!std::equal(kBaseTail.begin(), kBaseTail.end(), subformat16.begin() + 4)) {
    return 0u;
  }
  const uint32_t data1 = static_cast<uint32_t>(subformat16[0]) |
                         (static_cast<uint32_t>(subformat16[1]) << 8) |
                         (static_cast<uint32_t>(subformat16[2]) << 16) |
                         (static_cast<uint32_t>(subformat16[3]) << 24);
  if (data1 == kWaveFormatWmaAudio2) {
    return kWaveFormatWmaAudio2;
  }
  if (data1 == kWaveFormatWmaAudio3) {
    return kWaveFormatWmaAudio3;
  }
  return 0u;
}

inline bool parseXwmaWaveFormatRaw(uint16_t formatTag,
                                   uint16_t channels,
                                   uint32_t sampleRate,
                                   uint32_t avgBytesPerSec,
                                   uint16_t blockAlign,
                                   uint16_t bitsPerSample,
                                   std::span<const uint8_t> extraBytes,
                                   XwmaFormatConfig& out) {
  uint16_t resolvedTag = formatTag;
  std::span<const uint8_t> codecExtra = extraBytes;
  if (formatTag == 0xFFFEu) {
    if (extraBytes.size() < 22u) {
      return false;
    }
    resolvedTag = matchWmaSubformatTag(extraBytes.subspan(6u, 16u));
    codecExtra = extraBytes.subspan(22u);
  }
  if (!dxca::protocol::validateXwmaFormat(resolvedTag, channels, sampleRate, blockAlign)) {
    return false;
  }
  out.formatTag = resolvedTag;
  out.channels = channels;
  out.sampleRate = sampleRate;
  out.avgBytesPerSec = avgBytesPerSec;
  out.blockAlign = blockAlign;
  out.bitsPerSample = bitsPerSample > 0u ? bitsPerSample : 16u;
  out.extraData.assign(codecExtra.begin(), codecExtra.end());
  return true;
}

template <typename WaveFmtT>
inline bool parseXwmaWaveFormat(const WaveFmtT& wfx, XwmaFormatConfig& out) {
  const uint8_t* extra =
      (wfx.cbSize > 0u) ? (reinterpret_cast<const uint8_t*>(&wfx) + sizeof(WaveFmtT)) : nullptr;
  return parseXwmaWaveFormatRaw(wfx.wFormatTag, wfx.nChannels, wfx.nSamplesPerSec,
                                wfx.nAvgBytesPerSec, wfx.nBlockAlign, wfx.wBitsPerSample,
                                std::span<const uint8_t>(extra, wfx.cbSize), out);
}

inline constexpr uint32_t kMaxXwmaDecodedBytes = 64u * 1024u * 1024u;

inline bool validateXwmaBuffer(const XwmaBufferMeta* meta,
                               uint32_t audioBytes,
                               uint16_t blockAlign,
                               uint32_t* outExpectedDecodedBytes) noexcept {
  if (!dxca::generated::system_guards::validateXwmaBufferHeader(
          meta != nullptr,
          meta != nullptr && meta->decodedPacketCumulativeBytes != nullptr,
          meta ? meta->packetCount : 0u,
          blockAlign,
          audioBytes)) {
    return false;
  }
  uint32_t prev = 0u;
  for (uint32_t i = 0u; i < meta->packetCount; ++i) {
    const uint32_t cur = meta->decodedPacketCumulativeBytes[i];
    const auto step = dxca::generated::system_guards::stepXwmaCumulativeBytes(
        prev, cur, kMaxXwmaDecodedBytes);
    if (!step.valid) {
      return false;
    }
    prev = static_cast<uint32_t>(step.nextPrev);
  }
  if (audioBytes > 0u && prev == 0u) {
    return false;
  }
  if (outExpectedDecodedBytes) {
    *outExpectedDecodedBytes = prev;
  }
  return true;
}

#ifdef _WIN32
namespace detail {

// Optional runtime MediaFoundation CWMAudioDecoder probe with zero hard link dependency.
inline bool tryDecodeXwmaViaMf(std::span<const uint8_t> payload,
                                 const XwmaFormatConfig& cfg,
                                 const XwmaBufferMeta& meta,
                                 std::vector<int16_t>& outPcm) {
  if (payload.empty() || cfg.blockAlign == 0u || cfg.channels == 0u || cfg.sampleRate == 0u ||
      meta.packetCount == 0u) {
    return false;
  }

  static std::atomic<HMODULE> sMfplatMod{nullptr};
  HMODULE mfplat = dxca::protocol::loadCachedSystemModule(sMfplatMod, L"mfplat.dll");
  if (!mfplat) {
    return false;
  }

  using FnMFStartup = HRESULT(WINAPI*)(ULONG, DWORD);
  using FnMFShutdown = HRESULT(WINAPI*)();
  using FnMFCreateMediaType = HRESULT(WINAPI*)(IMFMediaType**);
  using FnMFCreateSample = HRESULT(WINAPI*)(IMFSample**);
  using FnMFCreateMemoryBuffer = HRESULT(WINAPI*)(DWORD, IMFMediaBuffer**);

  auto pMFStartup = reinterpret_cast<FnMFStartup>(GetProcAddress(mfplat, "MFStartup"));
  auto pMFShutdown = reinterpret_cast<FnMFShutdown>(GetProcAddress(mfplat, "MFShutdown"));
  auto pMFCreateMediaType = reinterpret_cast<FnMFCreateMediaType>(GetProcAddress(mfplat, "MFCreateMediaType"));
  auto pMFCreateSample = reinterpret_cast<FnMFCreateSample>(GetProcAddress(mfplat, "MFCreateSample"));
  auto pMFCreateMemoryBuffer =
      reinterpret_cast<FnMFCreateMemoryBuffer>(GetProcAddress(mfplat, "MFCreateMemoryBuffer"));
  if (!pMFStartup || !pMFShutdown || !pMFCreateMediaType || !pMFCreateSample || !pMFCreateMemoryBuffer) {
    return false;
  }

  static constexpr GUID kClsidWmaDecMediaObject = {
      0x2eeb4adfu, 0x4578u, 0x4d10u, {0xbcu, 0xa7u, 0xbbu, 0x95u, 0x5fu, 0x56u, 0x32u, 0x0au}};
  static constexpr GUID kIidIMFTransform = {
      0xbf94c121u, 0x5b05u, 0x4e6fu, {0x80u, 0x00u, 0xbau, 0x59u, 0x89u, 0x61u, 0x41u, 0x4du}};
  static constexpr GUID kMfMediaTypeAudio = {
      0x73647561u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
  static constexpr GUID kMfAudioFormatPcm = {
      0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
  static constexpr GUID kMfAudioFormatWma8 = {
      0x00000161u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
  static constexpr GUID kMfAudioFormatWma9 = {
      0x00000162u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xaau, 0x00u, 0x38u, 0x9bu, 0x71u}};
  static constexpr GUID kMfMtMajorType = {
      0x48eba18eu, 0xf8c9u, 0x4687u, {0xbfu, 0x11u, 0x0au, 0x74u, 0xc9u, 0xf9u, 0x6au, 0x8fu}};
  static constexpr GUID kMfMtSubtype = {
      0xf7e34c9au, 0x42e8u, 0x4714u, {0xb7u, 0x4bu, 0xcbu, 0x29u, 0xd7u, 0x2cu, 0x35u, 0xe5u}};
  static constexpr GUID kMfMtAudioNumChannels = {
      0x37e48bf5u, 0x645eu, 0x4c5bu, {0x89u, 0xdeu, 0xadu, 0xa9u, 0xe2u, 0x9bu, 0x69u, 0x6au}};
  static constexpr GUID kMfMtAudioSamplesPerSec = {
      0x5faeeae7u, 0x0290u, 0x4c31u, {0x9eu, 0x8au, 0xc5u, 0x34u, 0xf6u, 0x8du, 0x9du, 0xbau}};
  static constexpr GUID kMfMtAudioAvgBytesPerSec = {
      0x1aab75c8u, 0xcfefu, 0x451cu, {0xabu, 0x95u, 0xacu, 0x03u, 0x4bu, 0x8eu, 0x17u, 0x31u}};
  static constexpr GUID kMfMtAudioBlockAlignment = {
      0x322de230u, 0x9eebu, 0x43bdu, {0xabu, 0x7au, 0xffu, 0x41u, 0x22u, 0x51u, 0x54u, 0x1du}};
  static constexpr GUID kMfMtAudioBitsPerSample = {
      0xf2deb57fu, 0x40fau, 0x4764u, {0xaau, 0x33u, 0xedu, 0x4fu, 0x2du, 0x1fu, 0xf6u, 0x69u}};
  static constexpr GUID kMfMtUserData = {
      0xb6bc765fu, 0x4c3bu, 0x40a4u, {0xbdu, 0x51u, 0x25u, 0x35u, 0xb6u, 0x6fu, 0xe0u, 0x9du}};

  static constexpr ULONG kMfVersion = (0x0002u << 16) | 0x0070u;
  static constexpr DWORD kMfStartupNoSocket = 1u;
  static constexpr HRESULT kMfErrTransformNeedMoreInput = static_cast<HRESULT>(0xC00D6D72u);
  static constexpr HRESULT kMfErrNotAccepting = static_cast<HRESULT>(0xC00D36B5u);

  const HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const bool comInited = (comHr == S_OK || comHr == S_FALSE);

  if (FAILED(pMFStartup(kMfVersion, kMfStartupNoSocket))) {
    if (comInited) {
      CoUninitialize();
    }
    return false;
  }

  bool ok = false;
  outPcm.clear();
  IMFTransform* mft = nullptr;
  IMFMediaType* inType = nullptr;
  IMFMediaType* outType = nullptr;

  if (SUCCEEDED(CoCreateInstance(
          kClsidWmaDecMediaObject, nullptr, CLSCTX_INPROC_SERVER, kIidIMFTransform,
          reinterpret_cast<void**>(&mft))) &&
      mft) {
    if (SUCCEEDED(pMFCreateMediaType(&inType)) && inType) {
      inType->SetGUID(kMfMtMajorType, kMfMediaTypeAudio);
      inType->SetGUID(
          kMfMtSubtype,
          cfg.formatTag == kWaveFormatWmaAudio3 ? kMfAudioFormatWma9 : kMfAudioFormatWma8);
      inType->SetUINT32(kMfMtAudioNumChannels, cfg.channels);
      inType->SetUINT32(kMfMtAudioSamplesPerSec, cfg.sampleRate);
      if (cfg.avgBytesPerSec > 0u) {
        inType->SetUINT32(kMfMtAudioAvgBytesPerSec, cfg.avgBytesPerSec);
      }
      inType->SetUINT32(kMfMtAudioBlockAlignment, cfg.blockAlign);
      inType->SetUINT32(kMfMtAudioBitsPerSample, cfg.bitsPerSample > 0u ? cfg.bitsPerSample : 16u);
      if (!cfg.extraData.empty()) {
        inType->SetBlob(kMfMtUserData, cfg.extraData.data(), static_cast<UINT32>(cfg.extraData.size()));
      }

      if (SUCCEEDED(mft->SetInputType(0, inType, 0))) {
        UINT32 selectedOutBits = 16u;
        for (DWORD idx = 0;; ++idx) {
          IMFMediaType* cand = nullptr;
          if (FAILED(mft->GetOutputAvailableType(0, idx, &cand)) || !cand) {
            break;
          }
          GUID sub{};
          if (SUCCEEDED(cand->GetGUID(kMfMtSubtype, &sub)) && IsEqualGUID(sub, kMfAudioFormatPcm)) {
            UINT32 bits = 16u;
            cand->GetUINT32(kMfMtAudioBitsPerSample, &bits);
            if (!outType || bits == 16u) {
              if (outType) {
                outType->Release();
              }
              outType = cand;
              selectedOutBits = bits > 0u ? bits : 16u;
              if (bits == 16u) {
                break;
              }
              continue;
            }
          }
          cand->Release();
        }

        if (outType && SUCCEEDED(mft->SetOutputType(0, outType, 0))) {
          MFT_OUTPUT_STREAM_INFO outInfo{};
          mft->GetOutputStreamInfo(0, &outInfo);
          const bool providesSamples = (outInfo.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) != 0u;
          const DWORD outBufBytes = std::max<DWORD>(
              outInfo.cbSize,
              static_cast<DWORD>(cfg.channels) * 16384u * std::max<DWORD>(1u, selectedOutBits / 8u));

          mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
          mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);

          auto drainOutput = [&]() {
            for (int guard = 0; guard < 128; ++guard) {
              MFT_OUTPUT_DATA_BUFFER odb{};
              IMFSample* outSample = nullptr;
              IMFMediaBuffer* outBuf = nullptr;
              if (!providesSamples) {
                if (FAILED(pMFCreateSample(&outSample)) || !outSample) {
                  break;
                }
                if (FAILED(pMFCreateMemoryBuffer(outBufBytes, &outBuf)) || !outBuf) {
                  outSample->Release();
                  break;
                }
                outSample->AddBuffer(outBuf);
                outBuf->Release();
                odb.pSample = outSample;
              }

              DWORD status = 0;
              const HRESULT phr = mft->ProcessOutput(0, 1, &odb, &status);
              if (SUCCEEDED(phr) && odb.pSample) {
                IMFMediaBuffer* contig = nullptr;
                if (SUCCEEDED(odb.pSample->ConvertToContiguousBuffer(&contig)) && contig) {
                  BYTE* raw = nullptr;
                  DWORD curLen = 0;
                  if (SUCCEEDED(contig->Lock(&raw, nullptr, &curLen)) && raw && curLen > 0u) {
                    if (selectedOutBits == 16u) {
                      const size_t nSamp = curLen / sizeof(int16_t);
                      const size_t base = outPcm.size();
                      outPcm.resize(base + nSamp);
                      std::memcpy(outPcm.data() + base, raw, nSamp * sizeof(int16_t));
                    } else if (selectedOutBits == 32u) {
                      const size_t nSamp = curLen / sizeof(int32_t);
                      const auto* s32 = reinterpret_cast<const int32_t*>(raw);
                      outPcm.reserve(outPcm.size() + nSamp);
                      for (size_t k = 0; k < nSamp; ++k) {
                        outPcm.push_back(static_cast<int16_t>(s32[k] >> 16));
                      }
                    } else if (selectedOutBits == 8u) {
                      outPcm.reserve(outPcm.size() + curLen);
                      for (DWORD k = 0; k < curLen; ++k) {
                        outPcm.push_back(static_cast<int16_t>((static_cast<int32_t>(raw[k]) - 128) << 8));
                      }
                    }
                    contig->Unlock();
                  }
                  contig->Release();
                }
              }
              if (odb.pSample) {
                odb.pSample->Release();
              }
              if (odb.pEvents) {
                odb.pEvents->Release();
              }
              if (phr == kMfErrTransformNeedMoreInput || FAILED(phr)) {
                break;
              }
            }
          };

          bool feedOk = true;
          for (uint32_t p = 0u; p < meta.packetCount; ++p) {
            const size_t off = static_cast<size_t>(p) * cfg.blockAlign;
            if (off >= payload.size()) {
              break;
            }
            const DWORD pktLen = static_cast<DWORD>(std::min<size_t>(cfg.blockAlign, payload.size() - off));
            IMFSample* inSample = nullptr;
            IMFMediaBuffer* inBuf = nullptr;
            if (FAILED(pMFCreateSample(&inSample)) || !inSample ||
                FAILED(pMFCreateMemoryBuffer(pktLen, &inBuf)) || !inBuf) {
              if (inSample) inSample->Release();
              if (inBuf) inBuf->Release();
              feedOk = false;
              break;
            }
            BYTE* dst = nullptr;
            if (SUCCEEDED(inBuf->Lock(&dst, nullptr, nullptr)) && dst) {
              std::memcpy(dst, payload.data() + off, pktLen);
              inBuf->Unlock();
              inBuf->SetCurrentLength(pktLen);
            }
            inSample->AddBuffer(inBuf);
            inBuf->Release();

            HRESULT inHr = mft->ProcessInput(0, inSample, 0);
            if (inHr == kMfErrNotAccepting) {
              drainOutput();
              inHr = mft->ProcessInput(0, inSample, 0);
            }
            inSample->Release();
            if (FAILED(inHr)) {
              feedOk = false;
              break;
            }
            drainOutput();
          }

          if (feedOk) {
            mft->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0);
            drainOutput();
            ok = !outPcm.empty();
          }
          mft->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
        }
      }
    }
  }

  if (outType) outType->Release();
  if (inType) inType->Release();
  if (mft) mft->Release();
  pMFShutdown();
  if (comInited) {
    CoUninitialize();
  }
  if (!ok) {
    outPcm.clear();
  }
  return ok;
}

}  // namespace detail
#endif

inline bool decodeXwmaToS16(std::span<const uint8_t> payload,
                            const XwmaFormatConfig& cfg,
                            const XwmaBufferMeta& meta,
                            std::vector<int16_t>& outPcm,
                            XwmaPacketDecodeFn customDecoder = nullptr,
                            void* customUser = nullptr) {
  if (payload.size() > kMaxXwmaDecodedBytes) {
    return false;
  }
  uint32_t expectedBytes = 0u;
  if (!validateXwmaBuffer(&meta, static_cast<uint32_t>(payload.size()), cfg.blockAlign,
                          &expectedBytes)) {
    return false;
  }
  const uint32_t expectedSamples = expectedBytes / static_cast<uint32_t>(sizeof(int16_t));
  outPcm.clear();

  if (customDecoder != nullptr) {
    outPcm.reserve(expectedSamples);
    std::vector<int16_t> pktOut;
    size_t offset = 0u;
    for (uint32_t p = 0u; p < meta.packetCount && offset < payload.size(); ++p) {
      const size_t pktLen = std::min<size_t>(cfg.blockAlign, payload.size() - offset);
      pktOut.clear();
      if (!customDecoder(payload.subspan(offset, pktLen), cfg, pktOut, customUser)) {
        outPcm.assign(expectedSamples, int16_t{0});
        return true;
      }
      outPcm.insert(outPcm.end(), pktOut.begin(), pktOut.end());
      offset += pktLen;
    }
    if (outPcm.size() < expectedSamples) {
      outPcm.resize(expectedSamples, int16_t{0});
    } else if (outPcm.size() > expectedSamples) {
      outPcm.resize(expectedSamples);
    }
    return true;
  }

#ifdef _WIN32
  if (detail::tryDecodeXwmaViaMf(payload, cfg, meta, outPcm) && !outPcm.empty()) {
    if (outPcm.size() < expectedSamples) {
      outPcm.resize(expectedSamples, int16_t{0});
    } else if (outPcm.size() > expectedSamples) {
      outPcm.resize(expectedSamples);
    }
    return true;
  }
#endif

  outPcm.assign(expectedSamples, int16_t{0});
  return true;
}

}  // namespace dxca::xaudio2
