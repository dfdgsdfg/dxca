// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <windows.h>
#include <objbase.h>
#include <unknwn.h>
#include <xapo.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <shared_mutex>

#include "generated/frontend_math.generated.hpp"
#include "generated/xa2_guards.generated.hpp"
#include "protocol/com_lifecycle.hpp"
#include "xaudio2_math.hpp"

namespace dxca::xaudio2 {

inline constexpr GUID kClsidAudioReverb_27 = {
    0x6a93130e, 0x1d53, 0x41d1, {0xa9, 0xcf, 0xe7, 0x58, 0x80, 0x0b, 0xb1, 0x79}};
inline constexpr GUID kClsidAudioReverbDebug_27 = {
    0xc4f82dd4, 0xcb4e, 0x4ce1, {0x8b, 0xdb, 0xee, 0x32, 0xd4, 0x19, 0x82, 0x69}};
inline constexpr GUID kClsidAudioReverb_29 = {
    0xc2633b16, 0x471b, 0x4498, {0xb8, 0xc5, 0x4f, 0x09, 0x59, 0xe2, 0xec, 0x09}};
inline constexpr GUID kClsidAudioVolumeMeter_27 = {
    0xcac1105f, 0x619b, 0x4d04, {0x83, 0x1a, 0x44, 0xe1, 0xcb, 0xf1, 0x2d, 0x57}};
inline constexpr GUID kClsidAudioVolumeMeter_29 = {
    0x4fc3b166, 0x972a, 0x40cf, {0xbc, 0x37, 0x7d, 0xb0, 0x3d, 0xb2, 0xfb, 0xa3}};
inline constexpr GUID kClsidAudioVolumeMeterDebug_27 = {
    0x2d9a0f9c, 0xe67b, 0x4b24, {0xab, 0x44, 0x92, 0xb3, 0xe7, 0x70, 0xc0, 0x20}};
inline constexpr GUID kClsidFXReverb27 = {
    0xa90bc001, 0xe897, 0xe897, {0x74, 0x39, 0x43, 0x55, 0x00, 0x00, 0x00, 0x02}};
inline constexpr GUID kClsidFXReverb29 = {
    0x7d9aca56, 0xcb68, 0x4807, {0xb6, 0x32, 0xb1, 0x37, 0x35, 0x2e, 0x85, 0x96}};
inline constexpr GUID kClsidFXEq27 = {
    0xa90bc001, 0xe897, 0xe897, {0x74, 0x39, 0x43, 0x55, 0x00, 0x00, 0x00, 0x00}};
inline constexpr GUID kClsidFXEq29 = {
    0xf5e01117, 0xd6c4, 0x485a, {0xa3, 0xf5, 0x69, 0x51, 0x96, 0xf3, 0xdb, 0xfa}};
inline constexpr GUID kClsidFXLimiter27 = {
    0xa90bc001, 0xe897, 0xe897, {0x74, 0x39, 0x43, 0x55, 0x00, 0x00, 0x00, 0x01}};
inline constexpr GUID kClsidFXLimiter29 = {
    0xc4137916, 0x2be1, 0x46fd, {0x85, 0x99, 0x44, 0x15, 0x36, 0xf4, 0x98, 0x56}};
inline constexpr GUID kClsidFXEcho27 = {
    0xa90bc001, 0xe897, 0xe897, {0x74, 0x39, 0x43, 0x55, 0x00, 0x00, 0x00, 0x03}};
inline constexpr GUID kClsidFXEcho29 = {
    0x5039d740, 0xf736, 0x449a, {0x84, 0xd3, 0xa5, 0x62, 0x02, 0x55, 0x7b, 0x87}};

inline constexpr GUID kIidIXAPO = {
    0xa410b984, 0x9839, 0x4819, {0xa0, 0xbe, 0x28, 0x56, 0xae, 0x6b, 0x3a, 0xdb}};
inline constexpr GUID kIidIXAPO27 = {
    0xa90bc001, 0xe897, 0xe897, {0x55, 0xe4, 0x9e, 0x47, 0x00, 0x00, 0x00, 0x00}};
inline constexpr GUID kIidIXAPOParameters = {
    0x26d95c66, 0x80f2, 0x499a, {0xad, 0x54, 0x5a, 0xe7, 0xf0, 0x1c, 0x6d, 0x98}};
inline constexpr GUID kIidIXAPO27Parameters = {
    0xa90bc001, 0xe897, 0xe897, {0x55, 0xe4, 0x9e, 0x47, 0x00, 0x00, 0x00, 0x01}};
inline constexpr GUID kIidDxcaXapoMarker = {
    0x7d8a3201, 0x44c1, 0x4e99, {0x9a, 0x11, 0xde, 0xad, 0xc0, 0xde, 0x00, 0x01}};

inline void copyWstrBounded(wchar_t* dst, size_t dstCap, const wchar_t* src) {
  if (!dst || dstCap == 0u) {
    return;
  }
  size_t i = 0u;
  if (src) {
    for (; i + 1u < dstCap && src[i] != L'\0'; ++i) {
      dst[i] = src[i];
    }
  }
  dst[i] = L'\0';
}

class DxcaXapoHost {
public:
  virtual ~DxcaXapoHost() = default;
  virtual void onXapoParametersChanged() = 0;
};

struct DxcaXapoHostSlot {
  explicit DxcaXapoHostSlot(DxcaXapoHost* initialHost = nullptr) noexcept : host(initialHost) {}
  dxca::protocol::SharedMutex mu;
  DxcaXapoHost* host DXCA_GUARDED_BY(mu) = nullptr;
};

class DxcaXapoObject final : public IXAPO, public IXAPOParameters {
public:
  enum class Kind {
    Reverb,
    VolumeMeter,
    FxReverb,
    FxEq,
    FxEcho,
    FxMasteringLimiter,
    Passthrough,
  };

  DxcaXapoObject(Kind kind, const GUID& clsid) : kind_(kind), clsid_(clsid) {
    if (kind == Kind::Reverb) {
      reverbConvertI3dl2ToNative(DxcaXAudio2FxReverbI3dl2Params{}, reverbParams_);
    } else if (kind == Kind::FxReverb) {
      fxReverbParams_ = DxcaFxReverbSimpleParams{};
    } else if (kind == Kind::FxEq) {
      fxEqParams_ = DxcaFxEqParams{};
    } else if (kind == Kind::FxEcho) {
      fxEchoParams_ = DxcaFxEchoParams{};
    } else if (kind == Kind::FxMasteringLimiter) {
      fxLimiterParams_ = DxcaFxLimiterParams{};
    }
  }

  Kind kind() const { return kind_; }
  bool isReverbKind() const { return kind_ == Kind::Reverb || kind_ == Kind::FxReverb; }
  bool isUnixFxKind() const {
    return kind_ == Kind::FxEq || kind_ == Kind::FxEcho || kind_ == Kind::FxMasteringLimiter;
  }
  DxcaXAudio2FxReverbParams reverbParams() const {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    return reverbParams_;
  }
  bool reverbDisableLateField() const {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    return reverbDisableLateField_ != 0;
  }
  FxEffectEfxMapping fxToEfxMapping() const {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    switch (kind_) {
      case Kind::FxReverb:
        return fxReverbSimpleToEfx(fxReverbParams_);
      case Kind::FxEq:
        return fxEqParamsToEfx(fxEqParams_);
      case Kind::FxEcho: {
        DxcaFxEchoParams clamped = fxEchoParams_;
        if (std::isfinite(clamped.delay)) {
          clamped.delay = std::min(clamped.delay, fxEchoMaxDelayMs_);
        }
        return fxEchoParamsToEfx(clamped);
      }
      case Kind::FxMasteringLimiter:
        return fxLimiterParamsToEfx(fxLimiterParams_);
      default:
        return FxEffectEfxMapping{};
    }
  }
  void setOwnerEngine(std::shared_ptr<DxcaXapoHostSlot> slot, uint32_t busId) {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    ownerSlot_ = std::move(slot);
    ownerBusId_ = busId;
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
    if (!ppvObject) {
      return E_POINTER;
    }
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIXAPO) ||
        IsEqualGUID(riid, kIidIXAPO27)) {
      *ppvObject = static_cast<IXAPO*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidIXAPOParameters) || IsEqualGUID(riid, kIidIXAPO27Parameters)) {
      *ppvObject = static_cast<IXAPOParameters*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, kIidDxcaXapoMarker)) {
      *ppvObject = this;
      AddRef();
      return S_OK;
    }
    *ppvObject = nullptr;
    return E_NOINTERFACE;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(refCount_.fetch_add(1, std::memory_order_relaxed) + 1);
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = refCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
      delete this;
      return 0;
    }
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE
  GetRegistrationProperties(XAPO_REGISTRATION_PROPERTIES** props) override {
    if (!props) {
      return E_POINTER;
    }
    auto* p = static_cast<XAPO_REGISTRATION_PROPERTIES*>(
        CoTaskMemAlloc(sizeof(XAPO_REGISTRATION_PROPERTIES)));
    if (!p) {
      return E_OUTOFMEMORY;
    }
    std::memset(p, 0, sizeof(*p));
    p->clsid = clsid_;
    const wchar_t* friendly = L"dxca XAPO";
    if (kind_ == Kind::Reverb)
      friendly = L"dxca AudioReverb";
    else if (kind_ == Kind::FxReverb)
      friendly = L"dxca FXReverb";
    else if (kind_ == Kind::FxEq)
      friendly = L"dxca FXEQ";
    else if (kind_ == Kind::FxEcho)
      friendly = L"dxca FXEcho";
    else if (kind_ == Kind::FxMasteringLimiter)
      friendly = L"dxca FXMasteringLimiter";
    copyWstrBounded(p->FriendlyName, 256, friendly);
    copyWstrBounded(p->CopyrightInfo, 256, L"LGPL-2.1-or-later Clean-Room dxca");
    p->MajorVersion = 2;
    p->MinorVersion = 9;
    p->Flags = XAPO_FLAG_CHANNELS_MUST_MATCH | XAPO_FLAG_FRAMERATE_MUST_MATCH |
               XAPO_FLAG_BITSPERSAMPLE_MUST_MATCH | XAPO_FLAG_INPLACE_SUPPORTED;
    p->MinInputBufferCount = 1;
    p->MaxInputBufferCount = 1;
    p->MinOutputBufferCount = 1;
    p->MaxOutputBufferCount = 1;
    *props = p;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE IsInputFormatSupported(const WAVEFORMATEX*,
                                                   const WAVEFORMATEX* inputFmt,
                                                   WAVEFORMATEX**) override {
    return inputFmt ? S_OK : E_POINTER;
  }

  HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(const WAVEFORMATEX*,
                                                    const WAVEFORMATEX* outputFmt,
                                                    WAVEFORMATEX**) override {
    return outputFmt ? S_OK : E_POINTER;
  }

  HRESULT STDMETHODCALLTYPE Initialize(const void* data, UINT32 dataLen) override {
    if (data && dataLen > 0u) {
      if (kind_ == Kind::FxEcho && dataLen == sizeof(float)) {
        float maxDelay = 500.0f;
        std::memcpy(&maxDelay, data, sizeof(float));
        dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
        const int64_t rawMilli =
            std::isfinite(maxDelay)
                ? static_cast<int64_t>(std::llround(static_cast<double>(maxDelay) * 1000.0))
                : 500000;
        fxEchoMaxDelayMs_ =
            static_cast<float>(dxca::generated::xa2_guards::clampXa2EchoMaxDelayMilli(rawMilli)) *
            0.001f;
        return S_OK;
      }
      SetParameters(data, dataLen);
    }
    return S_OK;
  }

  void observeVolumeMeterSamples(const float* samples, size_t sampleCount) {
    if (kind_ != Kind::VolumeMeter || !samples || sampleCount == 0u) {
      return;
    }
    float peak = 0.0f;
    double sumSq = 0.0;
    for (size_t i = 0u; i < sampleCount; ++i) {
      const float v = std::fabs(samples[i]);
      if (v > peak) peak = v;
      sumSq += static_cast<double>(v) * static_cast<double>(v);
    }
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    lastPeak_ = peak;
    lastRms_ = static_cast<float>(std::sqrt(sumSq / static_cast<double>(sampleCount)));
  }

  void STDMETHODCALLTYPE Reset() override {}

  HRESULT STDMETHODCALLTYPE LockForProcess(UINT32 inCount,
                                           const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* inParams,
                                           UINT32,
                                           const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS*) override {
    uint32_t ch = 1u;
    if (inCount > 0u && inParams && inParams[0].pFormat && inParams[0].pFormat->nChannels > 0u) {
      ch = inParams[0].pFormat->nChannels;
    }
    lockedChannels_.store(ch, std::memory_order_release);
    return S_OK;
  }

  void STDMETHODCALLTYPE UnlockForProcess() override {}

  void STDMETHODCALLTYPE Process(UINT32, const XAPO_PROCESS_BUFFER_PARAMETERS* inParams, UINT32,
                                 XAPO_PROCESS_BUFFER_PARAMETERS* outParams,
                                 WINBOOL enabled) override {
    const uint32_t ch = std::max<uint32_t>(1u, lockedChannels_.load(std::memory_order_acquire));
    if (kind_ == Kind::VolumeMeter && inParams && inParams->pBuffer &&
        inParams->ValidFrameCount > 0u && enabled) {
      const float* f = static_cast<const float*>(inParams->pBuffer);
      float peak = 0.0f;
      double sumSq = 0.0;
      const size_t sampleCount = static_cast<size_t>(inParams->ValidFrameCount) * ch;
      for (size_t i = 0u; i < sampleCount; ++i) {
        const float v = std::fabs(f[i]);
        peak = std::max(peak, v);
        sumSq += static_cast<double>(v) * static_cast<double>(v);
      }
      dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
      lastPeak_ = peak;
      lastRms_ = static_cast<float>(std::sqrt(sumSq / static_cast<double>(sampleCount)));
    }
    if (inParams && outParams && inParams->pBuffer && outParams->pBuffer &&
        inParams->pBuffer != outParams->pBuffer && inParams->ValidFrameCount > 0u) {
      const size_t copyBytes = static_cast<size_t>(inParams->ValidFrameCount) * ch * sizeof(float);
      std::memcpy(outParams->pBuffer, inParams->pBuffer, copyBytes);
      outParams->ValidFrameCount = inParams->ValidFrameCount;
      outParams->BufferFlags = inParams->BufferFlags;
    }
  }

  UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 outputFrames) override { return outputFrames; }
  UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 inputFrames) override { return inputFrames; }

  std::shared_ptr<DxcaXapoHostSlot> setParametersNoNotify(const void* params, UINT32 paramsLen) {
    if (!params || paramsLen == 0u) {
      return nullptr;
    }
    std::shared_ptr<DxcaXapoHostSlot> slot;
    {
      dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
      if (kind_ == Kind::Reverb) {
        const uint32_t revVer = dxca::generated::xa2_guards::classifyXa2ReverbParamSize(
            paramsLen, static_cast<uint32_t>(sizeof(DxcaXAudio2FxReverbParams28)),
            static_cast<uint32_t>(sizeof(DxcaXAudio2FxReverbParams29)));
        if (revVer == 3u) {
          DxcaXAudio2FxReverbParams29 p29{};
          std::memcpy(&p29, params, sizeof(p29));
          reverbParams_.wetDryMix = p29.wetDryMix;
          reverbParams_.reflectionsDelay = p29.reflectionsDelay;
          reverbParams_.reverbDelay = p29.reverbDelay;
          reverbParams_.rearDelay = p29.rearDelay;
          reverbSideDelay_ = p29.sideDelay;
          reverbParams_.positionLeft = p29.positionLeft;
          reverbParams_.positionRight = p29.positionRight;
          reverbParams_.positionMatrixLeft = p29.positionMatrixLeft;
          reverbParams_.positionMatrixRight = p29.positionMatrixRight;
          reverbParams_.earlyDiffusion = p29.earlyDiffusion;
          reverbParams_.lateDiffusion = p29.lateDiffusion;
          reverbParams_.lowEqGain = p29.lowEqGain;
          reverbParams_.lowEqCutoff = p29.lowEqCutoff;
          reverbParams_.highEqGain = p29.highEqGain;
          reverbParams_.highEqCutoff = p29.highEqCutoff;
          reverbParams_.roomFilterFreq = p29.roomFilterFreq;
          reverbParams_.roomFilterMain = p29.roomFilterMain;
          reverbParams_.roomFilterHf = p29.roomFilterHf;
          reverbParams_.reflectionsGain = p29.reflectionsGain;
          reverbParams_.reverbGain = p29.reverbGain;
          reverbParams_.decayTime = p29.decayTime;
          reverbParams_.density = p29.density;
          reverbParams_.roomSize = p29.roomSize;
          reverbDisableLateField_ = p29.disableLateField;
        } else if (revVer == 2u) {
          DxcaXAudio2FxReverbParams28 p28{};
          std::memcpy(&p28, params, sizeof(p28));
          reverbParams_.wetDryMix = p28.wetDryMix;
          reverbParams_.reflectionsDelay = p28.reflectionsDelay;
          reverbParams_.reverbDelay = p28.reverbDelay;
          reverbParams_.rearDelay = p28.rearDelay;
          reverbSideDelay_ = p28.sideDelay;
          reverbParams_.positionLeft = p28.positionLeft;
          reverbParams_.positionRight = p28.positionRight;
          reverbParams_.positionMatrixLeft = p28.positionMatrixLeft;
          reverbParams_.positionMatrixRight = p28.positionMatrixRight;
          reverbParams_.earlyDiffusion = p28.earlyDiffusion;
          reverbParams_.lateDiffusion = p28.lateDiffusion;
          reverbParams_.lowEqGain = p28.lowEqGain;
          reverbParams_.lowEqCutoff = p28.lowEqCutoff;
          reverbParams_.highEqGain = p28.highEqGain;
          reverbParams_.highEqCutoff = p28.highEqCutoff;
          reverbParams_.roomFilterFreq = p28.roomFilterFreq;
          reverbParams_.roomFilterMain = p28.roomFilterMain;
          reverbParams_.roomFilterHf = p28.roomFilterHf;
          reverbParams_.reflectionsGain = p28.reflectionsGain;
          reverbParams_.reverbGain = p28.reverbGain;
          reverbParams_.decayTime = p28.decayTime;
          reverbParams_.density = p28.density;
          reverbParams_.roomSize = p28.roomSize;
          reverbDisableLateField_ = 0;
        } else {
          const size_t copyBytes = dxca::generated::frontend_math::boundedOutCopyBytes(
              paramsLen, static_cast<uint32_t>(sizeof(DxcaXAudio2FxReverbParams)));
          std::memcpy(&reverbParams_, params, copyBytes);
          reverbSideDelay_ = 5u;
          reverbDisableLateField_ = 0;
        }
        slot = ownerSlot_;
      } else if (kind_ == Kind::FxReverb) {
        const size_t copyBytes = dxca::generated::frontend_math::boundedOutCopyBytes(
            paramsLen, static_cast<uint32_t>(sizeof(DxcaFxReverbSimpleParams)));
        std::memcpy(&fxReverbParams_, params, copyBytes);
        slot = ownerSlot_;
      } else if (kind_ == Kind::FxEq) {
        const size_t copyBytes = dxca::generated::frontend_math::boundedOutCopyBytes(
            paramsLen, static_cast<uint32_t>(sizeof(DxcaFxEqParams)));
        std::memcpy(&fxEqParams_, params, copyBytes);
        slot = ownerSlot_;
      } else if (kind_ == Kind::FxEcho) {
        const size_t copyBytes = dxca::generated::frontend_math::boundedOutCopyBytes(
            paramsLen, static_cast<uint32_t>(sizeof(DxcaFxEchoParams)));
        std::memcpy(&fxEchoParams_, params, copyBytes);
        slot = ownerSlot_;
      } else if (kind_ == Kind::FxMasteringLimiter) {
        const size_t copyBytes = dxca::generated::frontend_math::boundedOutCopyBytes(
            paramsLen, static_cast<uint32_t>(sizeof(DxcaFxLimiterParams)));
        std::memcpy(&fxLimiterParams_, params, copyBytes);
        slot = ownerSlot_;
      }
    }
    return slot;
  }

  void STDMETHODCALLTYPE SetParameters(const void* params, UINT32 paramsLen) override {
    std::shared_ptr<DxcaXapoHostSlot> slot = setParametersNoNotify(params, paramsLen);
    if (slot) {
      dxca::protocol::ScopedHierarchicalSharedLock hostLock(slot->mu,
                                                            dxca::protocol::LockLevel::Callback);
      if (slot->host) {
        slot->host->onXapoParametersChanged();
      }
    }
  }

  void STDMETHODCALLTYPE GetParameters(void* params, UINT32 paramsLen) override {
    if (!params || paramsLen == 0u) {
      return;
    }
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    if (kind_ == Kind::Reverb) {
      const uint32_t revVer = dxca::generated::xa2_guards::classifyXa2ReverbParamSize(
          paramsLen, static_cast<uint32_t>(sizeof(DxcaXAudio2FxReverbParams28)),
          static_cast<uint32_t>(sizeof(DxcaXAudio2FxReverbParams29)));
      if (revVer == 3u) {
        DxcaXAudio2FxReverbParams29 p29{};
        p29.wetDryMix = reverbParams_.wetDryMix;
        p29.reflectionsDelay = reverbParams_.reflectionsDelay;
        p29.reverbDelay = reverbParams_.reverbDelay;
        p29.rearDelay = reverbParams_.rearDelay;
        p29.sideDelay = reverbSideDelay_;
        p29.positionLeft = reverbParams_.positionLeft;
        p29.positionRight = reverbParams_.positionRight;
        p29.positionMatrixLeft = reverbParams_.positionMatrixLeft;
        p29.positionMatrixRight = reverbParams_.positionMatrixRight;
        p29.earlyDiffusion = reverbParams_.earlyDiffusion;
        p29.lateDiffusion = reverbParams_.lateDiffusion;
        p29.lowEqGain = reverbParams_.lowEqGain;
        p29.lowEqCutoff = reverbParams_.lowEqCutoff;
        p29.highEqGain = reverbParams_.highEqGain;
        p29.highEqCutoff = reverbParams_.highEqCutoff;
        p29.roomFilterFreq = reverbParams_.roomFilterFreq;
        p29.roomFilterMain = reverbParams_.roomFilterMain;
        p29.roomFilterHf = reverbParams_.roomFilterHf;
        p29.reflectionsGain = reverbParams_.reflectionsGain;
        p29.reverbGain = reverbParams_.reverbGain;
        p29.decayTime = reverbParams_.decayTime;
        p29.density = reverbParams_.density;
        p29.roomSize = reverbParams_.roomSize;
        p29.disableLateField = reverbDisableLateField_;
        std::memcpy(params, &p29, sizeof(p29));
      } else if (revVer == 2u) {
        DxcaXAudio2FxReverbParams28 p28{};
        p28.wetDryMix = reverbParams_.wetDryMix;
        p28.reflectionsDelay = reverbParams_.reflectionsDelay;
        p28.reverbDelay = reverbParams_.reverbDelay;
        p28.rearDelay = reverbParams_.rearDelay;
        p28.sideDelay = reverbSideDelay_;
        p28.positionLeft = reverbParams_.positionLeft;
        p28.positionRight = reverbParams_.positionRight;
        p28.positionMatrixLeft = reverbParams_.positionMatrixLeft;
        p28.positionMatrixRight = reverbParams_.positionMatrixRight;
        p28.earlyDiffusion = reverbParams_.earlyDiffusion;
        p28.lateDiffusion = reverbParams_.lateDiffusion;
        p28.lowEqGain = reverbParams_.lowEqGain;
        p28.lowEqCutoff = reverbParams_.lowEqCutoff;
        p28.highEqGain = reverbParams_.highEqGain;
        p28.highEqCutoff = reverbParams_.highEqCutoff;
        p28.roomFilterFreq = reverbParams_.roomFilterFreq;
        p28.roomFilterMain = reverbParams_.roomFilterMain;
        p28.roomFilterHf = reverbParams_.roomFilterHf;
        p28.reflectionsGain = reverbParams_.reflectionsGain;
        p28.reverbGain = reverbParams_.reverbGain;
        p28.decayTime = reverbParams_.decayTime;
        p28.density = reverbParams_.density;
        p28.roomSize = reverbParams_.roomSize;
        std::memcpy(params, &p28, sizeof(p28));
      } else {
        const size_t copyBytes = dxca::generated::frontend_math::boundedOutCopyBytes(
            paramsLen, static_cast<uint32_t>(sizeof(DxcaXAudio2FxReverbParams)));
        std::memcpy(params, &reverbParams_, copyBytes);
      }
    } else if (kind_ == Kind::FxReverb) {
      const size_t copyBytes = dxca::generated::frontend_math::boundedOutCopyBytes(
          paramsLen, static_cast<uint32_t>(sizeof(DxcaFxReverbSimpleParams)));
      std::memcpy(params, &fxReverbParams_, copyBytes);
    } else if (kind_ == Kind::FxEq) {
      const size_t copyBytes = dxca::generated::frontend_math::boundedOutCopyBytes(
          paramsLen, static_cast<uint32_t>(sizeof(DxcaFxEqParams)));
      std::memcpy(params, &fxEqParams_, copyBytes);
    } else if (kind_ == Kind::FxEcho) {
      const size_t copyBytes = dxca::generated::frontend_math::boundedOutCopyBytes(
          paramsLen, static_cast<uint32_t>(sizeof(DxcaFxEchoParams)));
      std::memcpy(params, &fxEchoParams_, copyBytes);
    } else if (kind_ == Kind::FxMasteringLimiter) {
      const size_t copyBytes = dxca::generated::frontend_math::boundedOutCopyBytes(
          paramsLen, static_cast<uint32_t>(sizeof(DxcaFxLimiterParams)));
      std::memcpy(params, &fxLimiterParams_, copyBytes);
    } else if (kind_ == Kind::VolumeMeter) {
#pragma pack(push, 1)
      struct VolumeMeterLevelsWin32 {
        float* pPeakLevels;
        float* pRMSLevels;
        UINT32 ChannelCount;
      };
#pragma pack(pop)
      if (paramsLen >= sizeof(VolumeMeterLevelsWin32)) {
        VolumeMeterLevelsWin32 lv{};
        std::memcpy(&lv, params, sizeof(lv));
        const uint32_t chCount =
            dxca::generated::xa2_guards::clampXa2VolumeMeterChannels(lv.ChannelCount, 64u);
        if (lv.pPeakLevels) {
          for (uint32_t c = 0u; c < chCount; ++c) {
            lv.pPeakLevels[c] = lastPeak_;
          }
        }
        if (lv.pRMSLevels) {
          for (uint32_t c = 0u; c < chCount; ++c) {
            lv.pRMSLevels[c] = lastRms_;
          }
        }
      }
    }
  }

private:
  ~DxcaXapoObject() = default;

  Kind kind_;
  GUID clsid_;
  std::atomic<LONG> refCount_{1};
  std::atomic<uint32_t> lockedChannels_{1u};
  mutable dxca::protocol::RecursiveMutex mu_;
  DxcaXAudio2FxReverbParams reverbParams_ DXCA_GUARDED_BY(mu_){};
  uint8_t reverbSideDelay_ DXCA_GUARDED_BY(mu_) = 5u;
  int32_t reverbDisableLateField_ DXCA_GUARDED_BY(mu_) = 0;
  DxcaFxReverbSimpleParams fxReverbParams_ DXCA_GUARDED_BY(mu_){};
  DxcaFxEqParams fxEqParams_ DXCA_GUARDED_BY(mu_){};
  DxcaFxEchoParams fxEchoParams_ DXCA_GUARDED_BY(mu_){};
  float fxEchoMaxDelayMs_ DXCA_GUARDED_BY(mu_) = 2000.0f;
  DxcaFxLimiterParams fxLimiterParams_ DXCA_GUARDED_BY(mu_){};
  float lastPeak_ DXCA_GUARDED_BY(mu_) = 0.0f;
  float lastRms_ DXCA_GUARDED_BY(mu_) = 0.0f;
  std::shared_ptr<DxcaXapoHostSlot> ownerSlot_ DXCA_GUARDED_BY(mu_){};
  uint32_t ownerBusId_ DXCA_GUARDED_BY(mu_) = 0u;
};

inline HRESULT createDxcaFxObject(REFCLSID clsid, IUnknown** pEffect, const void* initDat,
                                  UINT32 initDataByteSize) {
  if (!pEffect) {
    return E_INVALIDARG;
  }
  DxcaXapoObject* obj = nullptr;
  if (IsEqualGUID(clsid, kClsidFXReverb29) || IsEqualGUID(clsid, kClsidFXReverb27)) {
    obj = new DxcaXapoObject(DxcaXapoObject::Kind::FxReverb, clsid);
  } else if (IsEqualGUID(clsid, kClsidFXEq29) || IsEqualGUID(clsid, kClsidFXEq27)) {
    obj = new DxcaXapoObject(DxcaXapoObject::Kind::FxEq, clsid);
  } else if (IsEqualGUID(clsid, kClsidFXEcho29) || IsEqualGUID(clsid, kClsidFXEcho27)) {
    obj = new DxcaXapoObject(DxcaXapoObject::Kind::FxEcho, clsid);
  } else if (IsEqualGUID(clsid, kClsidFXLimiter29) || IsEqualGUID(clsid, kClsidFXLimiter27)) {
    obj = new DxcaXapoObject(DxcaXapoObject::Kind::FxMasteringLimiter, clsid);
  } else {
    return REGDB_E_CLASSNOTREG;
  }
  if (initDat && initDataByteSize > 0u) {
    obj->Initialize(initDat, initDataByteSize);
  }
  *pEffect = static_cast<IXAPO*>(obj);
  return S_OK;
}

}  // namespace dxca::xaudio2
