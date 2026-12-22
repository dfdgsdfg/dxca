// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-DS-1.1, F-DS-2.1 | lean: DxcaCore.CircularCursor, DxcaCore.DsoundDmo, DxcaCore.FrontendProtocols, DxcaCore.EfxSchema, DxcaCore.EaxLowering, DxcaCore.DsoundFxLowering | tla: ComLifecycleAndCallback.tla
#define WIN32_LEAN_AND_MEAN
#define INITGUID

#include <windows.h>
#include <objbase.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <mediaobj.h>
#include <dsound.h>

#include "dsound_math.hpp"
#include "protocol/com_lifecycle.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

namespace {

__attribute__((used)) const char kDxcaBinaryMarker[] = "DXCA_BINARY_V1";

inline constexpr GUID kMediaTypeAudio = {
    0x73647561u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
inline constexpr GUID kMediaSubtypePcm = {
    0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
inline constexpr GUID kMediaSubtypeIeeeFloat = {
    0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
inline constexpr GUID kFormatWaveFormatEx = {
    0x05589F81u, 0xC356u, 0x11CEu, {0xBFu, 0x01u, 0x00u, 0xAAu, 0x00u, 0x55u, 0x59u, 0x5Au}};

inline constexpr HRESULT kDmoErrInvalidStreamIndex = static_cast<HRESULT>(0x80040201u);
inline constexpr HRESULT kDmoErrInvalidType = static_cast<HRESULT>(0x80040202u);
inline constexpr HRESULT kDmoErrTypeNotSet = static_cast<HRESULT>(0x80040203u);
inline constexpr HRESULT kDmoErrNotAccepting = static_cast<HRESULT>(0x80040204u);
inline constexpr HRESULT kDmoErrNoMoreItems = static_cast<HRESULT>(0x80040206u);
inline constexpr DWORD kDmoInputStreamFWholeSamples = 0x00000001u;

std::atomic<LONG> gActiveObjects{0};
HMODULE gModuleHandle = nullptr;

bool parseWaveMediaType(const DMO_MEDIA_TYPE* pmt, WAVEFORMATEX* outWfx, bool* outIsFloat) {
  if (!pmt || !IsEqualGUID(pmt->majortype, kMediaTypeAudio) ||
      !IsEqualGUID(pmt->formattype, kFormatWaveFormatEx) || !pmt->pbFormat ||
      pmt->cbFormat < sizeof(WAVEFORMATEX)) {
    return false;
  }
  const auto* wfx = reinterpret_cast<const WAVEFORMATEX*>(pmt->pbFormat);
  if (wfx->nChannels == 0u || wfx->nChannels > 2u || wfx->nSamplesPerSec == 0u) {
    return false;
  }
  const bool subFloat = IsEqualGUID(pmt->subtype, kMediaSubtypeIeeeFloat) ||
                        wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
  const bool subPcm =
      IsEqualGUID(pmt->subtype, kMediaSubtypePcm) || wfx->wFormatTag == WAVE_FORMAT_PCM;
  bool isExt = false;
  bool isF32 = false;
  WAVEFORMATEX normWfx = *wfx;
  if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
    if (pmt->cbFormat < sizeof(WAVEFORMATEXTENSIBLE)) {
      return false;
    }
    const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(pmt->pbFormat);
    isExt = true;
    normWfx = ext->Format;
    if (IsEqualGUID(ext->SubFormat, kMediaSubtypeIeeeFloat)) {
      isF32 = true;
    } else if (IsEqualGUID(ext->SubFormat, kMediaSubtypePcm)) {
      isF32 = false;
    } else {
      return false;
    }
  } else if (subFloat) {
    isF32 = true;
  } else if (subPcm) {
    isF32 = false;
  } else {
    return false;
  }
  if (!dxca::dsound::validateDmoWaveFormat(
          normWfx.wFormatTag, normWfx.nChannels, normWfx.nSamplesPerSec, normWfx.wBitsPerSample,
          normWfx.nBlockAlign, normWfx.nAvgBytesPerSec, isExt, isF32)) {
    return false;
  }
  *outWfx = normWfx;
  *outIsFloat = isF32;
  return true;
}

class DxcaDmoBase : public IMediaObject, public IMediaObjectInPlace {
public:
  DxcaDmoBase() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  virtual ~DxcaDmoBase() {
    {
      dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
      freeMediaType(inputType_);
      freeMediaType(outputType_);
    }
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  virtual HRESULT queryEffectInterface(REFIID riid, void** ppv) = 0;
  virtual void processFramesFloat(float* data, uint32_t frames, uint32_t channels,
                                  uint32_t sampleRate, bool zeroInput) = 0;
  virtual void resetEffectState() {}
  virtual DxcaDmoBase* cloneSelf() = 0;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMediaObject)) {
      *ppv = static_cast<IMediaObject*>(this);
      AddRef();
      return S_OK;
    }
    if (IsEqualGUID(riid, IID_IMediaObjectInPlace)) {
      *ppv = static_cast<IMediaObjectInPlace*>(this);
      AddRef();
      return S_OK;
    }
    if (SUCCEEDED(queryEffectInterface(riid, ppv))) {
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  // IMediaObject methods.
  HRESULT STDMETHODCALLTYPE GetStreamCount(DWORD* pcIn, DWORD* pcOut) override {
    if (!pcIn || !pcOut) return E_POINTER;
    *pcIn = 1u;
    *pcOut = 1u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInputStreamInfo(DWORD idx, DWORD* flags) override {
    if (!dxca::dsound::validateDmoStreamIndex(idx)) return kDmoErrInvalidStreamIndex;
    if (!flags) return E_POINTER;
    *flags = kDmoInputStreamFWholeSamples;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOutputStreamInfo(DWORD idx, DWORD* flags) override {
    if (!dxca::dsound::validateDmoStreamIndex(idx)) return kDmoErrInvalidStreamIndex;
    if (!flags) return E_POINTER;
    *flags = kDmoInputStreamFWholeSamples;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInputType(DWORD idx, DWORD typeIdx, DMO_MEDIA_TYPE* pmt) override {
    const uint32_t st = dxca::dsound::validateDmoSupportedTypeIndex(idx, typeIdx);
    if (st == 1u) return kDmoErrInvalidStreamIndex;
    if (st == 2u) return kDmoErrNoMoreItems;
    return querySupportedType(typeIdx, pmt);
  }
  HRESULT STDMETHODCALLTYPE GetOutputType(DWORD idx, DWORD typeIdx, DMO_MEDIA_TYPE* pmt) override {
    const uint32_t st = dxca::dsound::validateDmoSupportedTypeIndex(idx, typeIdx);
    if (st == 1u) return kDmoErrInvalidStreamIndex;
    if (st == 2u) return kDmoErrNoMoreItems;
    return querySupportedType(typeIdx, pmt);
  }
  HRESULT STDMETHODCALLTYPE SetInputType(DWORD idx, const DMO_MEDIA_TYPE* pmt,
                                         DWORD flags) override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    WAVEFORMATEX wfx{};
    bool isF32 = false;
    const bool clearReq = (flags & DMO_SET_TYPEF_CLEAR) != 0u;
    const bool typeValid = (!clearReq) && parseWaveMediaType(pmt, &wfx, &isF32);
    const bool matchesOther =
        typeValid &&
        (wfx.nChannels == wfx_.nChannels && wfx.nSamplesPerSec == wfx_.nSamplesPerSec &&
         wfx.wBitsPerSample == wfx_.wBitsPerSample && isF32 == isFloat_);
    const auto st = dxca::dsound::stepDmoSetType(false, inputSet_, outputSet_, idx, flags,
                                                 typeValid, matchesOther);
    if (st.code == 1u) return kDmoErrInvalidStreamIndex;
    if (st.code == 2u) return kDmoErrInvalidType;
    if (clearReq) {
      freeMediaType(inputType_);
    } else if (st.commitFormat) {
      freeMediaType(inputType_);
      copyMediaType(inputType_, *pmt);
      wfx_ = wfx;
      isFloat_ = isF32;
    }
    inputSet_ = st.nextInputSet;
    outputSet_ = st.nextOutputSet;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetOutputType(DWORD idx, const DMO_MEDIA_TYPE* pmt,
                                          DWORD flags) override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    WAVEFORMATEX wfx{};
    bool isF32 = false;
    const bool clearReq = (flags & DMO_SET_TYPEF_CLEAR) != 0u;
    const bool typeValid = (!clearReq) && parseWaveMediaType(pmt, &wfx, &isF32);
    const bool matchesOther =
        typeValid &&
        (wfx.nChannels == wfx_.nChannels && wfx.nSamplesPerSec == wfx_.nSamplesPerSec &&
         wfx.wBitsPerSample == wfx_.wBitsPerSample && isF32 == isFloat_);
    const auto st = dxca::dsound::stepDmoSetType(true, inputSet_, outputSet_, idx, flags, typeValid,
                                                 matchesOther);
    if (st.code == 1u) return kDmoErrInvalidStreamIndex;
    if (st.code == 2u) return kDmoErrInvalidType;
    if (clearReq) {
      freeMediaType(outputType_);
    } else if (st.commitFormat) {
      freeMediaType(outputType_);
      copyMediaType(outputType_, *pmt);
      wfx_ = wfx;
      isFloat_ = isF32;
    }
    inputSet_ = st.nextInputSet;
    outputSet_ = st.nextOutputSet;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInputCurrentType(DWORD idx, DMO_MEDIA_TYPE* pmt) override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    const uint32_t st = dxca::dsound::validateDmoCurrentTypeQuery(idx, pmt != nullptr, inputSet_);
    if (st == 1u) return kDmoErrInvalidStreamIndex;
    if (st == 2u) return E_POINTER;
    if (st == 3u) return kDmoErrTypeNotSet;
    copyMediaType(*pmt, inputType_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOutputCurrentType(DWORD idx, DMO_MEDIA_TYPE* pmt) override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    const uint32_t st = dxca::dsound::validateDmoCurrentTypeQuery(idx, pmt != nullptr, outputSet_);
    if (st == 1u) return kDmoErrInvalidStreamIndex;
    if (st == 2u) return E_POINTER;
    if (st == 3u) return kDmoErrTypeNotSet;
    copyMediaType(*pmt, outputType_);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInputSizeInfo(DWORD idx, DWORD* size, DWORD* maxLookahead,
                                             DWORD* align) override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    const auto info = dxca::dsound::computeDmoSizeInfo(
        idx, (size != nullptr && maxLookahead != nullptr && align != nullptr), inputSet_,
        outputSet_, wfx_.nBlockAlign);
    if (info.code == 1u) return kDmoErrInvalidStreamIndex;
    if (info.code == 2u) return E_POINTER;
    if (info.code == 3u) return kDmoErrTypeNotSet;
    *size = static_cast<DWORD>(info.minSize);
    *maxLookahead = 0u;
    *align = static_cast<DWORD>(info.align);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetOutputSizeInfo(DWORD idx, DWORD* size, DWORD* align) override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    const auto info = dxca::dsound::computeDmoSizeInfo(idx, (size != nullptr && align != nullptr),
                                                       inputSet_, outputSet_, wfx_.nBlockAlign);
    if (info.code == 1u) return kDmoErrInvalidStreamIndex;
    if (info.code == 2u) return E_POINTER;
    if (info.code == 3u) return kDmoErrTypeNotSet;
    *size = static_cast<DWORD>(info.minSize);
    *align = static_cast<DWORD>(info.align);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInputMaxLatency(DWORD idx, REFERENCE_TIME* lat) override {
    if (!dxca::dsound::validateDmoStreamIndex(idx)) return kDmoErrInvalidStreamIndex;
    if (!lat) return E_POINTER;
    *lat = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetInputMaxLatency(DWORD idx, REFERENCE_TIME) override {
    return dxca::dsound::validateDmoStreamIndex(idx) ? S_OK : kDmoErrInvalidStreamIndex;
  }
  HRESULT STDMETHODCALLTYPE Flush() override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    stagedBytes_.clear();
    resetEffectState();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Discontinuity(DWORD idx) override {
    return dxca::dsound::validateDmoStreamIndex(idx) ? S_OK : kDmoErrInvalidStreamIndex;
  }
  HRESULT STDMETHODCALLTYPE AllocateStreamingResources() override { return S_OK; }
  HRESULT STDMETHODCALLTYPE FreeStreamingResources() override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    stagedBytes_.clear();
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetInputStatus(DWORD idx, DWORD* flags) override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    const auto st =
        dxca::dsound::computeDmoInputStatus(idx, flags != nullptr, !stagedBytes_.empty());
    if (st.code == 1u) return kDmoErrInvalidStreamIndex;
    if (st.code == 2u) return E_POINTER;
    *flags = static_cast<DWORD>(st.flags);  // DMO_INPUT_STATUSF_ACCEPT_DATA
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ProcessInput(DWORD idx, IMediaBuffer* buf, DWORD, REFERENCE_TIME ts,
                                         REFERENCE_TIME) override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    const uint32_t code = dxca::dsound::stepDmoProcessInput(idx, buf != nullptr, inputSet_,
                                                            outputSet_, !stagedBytes_.empty());
    if (code == 1u) return kDmoErrInvalidStreamIndex;
    if (code == 2u) return E_POINTER;
    if (code == 3u) return kDmoErrTypeNotSet;
    if (code == 4u) return kDmoErrNotAccepting;
    BYTE* ptr = nullptr;
    DWORD len = 0u;
    const HRESULT hr = buf->GetBufferAndLength(&ptr, &len);
    if (FAILED(hr)) return hr;
    if (ptr && len > 0u) {
      stagedBytes_.assign(ptr, ptr + len);
      lastTs_ = ts;
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ProcessOutput(DWORD dwFlags, DWORD count,
                                          DMO_OUTPUT_DATA_BUFFER* outBufs, DWORD* status) override {
    if (status) *status = 0u;
    if (count == 0u || !outBufs) return E_INVALIDARG;
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    BYTE* dst = nullptr;
    DWORD maxLen = 0u;
    const bool hasOutBuf = (outBufs[0].pBuffer != nullptr);
    if (hasOutBuf) {
      if (FAILED(outBufs[0].pBuffer->GetMaxLength(&maxLen)) ||
          FAILED(outBufs[0].pBuffer->GetBufferAndLength(&dst, nullptr)) || !dst) {
        return E_POINTER;
      }
    }
    const uint32_t ch = std::clamp<uint32_t>(wfx_.nChannels, 1u, 2u);
    const uint32_t bytesPerSample = isFloat_ ? 4u : (wfx_.wBitsPerSample == 8u ? 1u : 2u);
    const uint32_t bpf = ch * bytesPerSample;
    const auto plan = dxca::dsound::stepDmoStreamOutput(inputSet_, outputSet_,
                                                        static_cast<uint32_t>(stagedBytes_.size()),
                                                        maxLen, bpf, hasOutBuf, dwFlags);
    if (plan.code == 2u) return kDmoErrTypeNotSet;
    if (plan.code == 1u) return S_FALSE;
    if (plan.discardInPlace) {
      processLocked(static_cast<ULONG>(stagedBytes_.size()), stagedBytes_.data(), lastTs_,
                    DMO_INPLACE_NORMAL);
      stagedBytes_.clear();
      outBufs[0].dwStatus = 0u;
      return S_OK;
    }
    const DWORD copyBytes = static_cast<DWORD>(plan.copyBytes);
    std::memcpy(dst, stagedBytes_.data(), copyBytes);
    processLocked(copyBytes, dst, lastTs_, DMO_INPLACE_NORMAL);
    outBufs[0].pBuffer->SetLength(copyBytes);
    outBufs[0].dwStatus = static_cast<DWORD>(plan.outStatus);
    outBufs[0].rtTimestamp = lastTs_;
    stagedBytes_.erase(stagedBytes_.begin(), stagedBytes_.begin() + copyBytes);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Lock(LONG bLock) override DXCA_NO_THREAD_SAFETY_ANALYSIS {
    const DWORD tid = GetCurrentThreadId();
    if (bLock != 0) {
      lockCs_.enter();
      lockOwnerTid_ = tid;
      const auto st = dxca::dsound::stepDmoLock(true, lockDepth_);
      lockDepth_ = static_cast<uint32_t>(st.nextDepth);
    } else if (lockOwnerTid_ == tid) {
      const auto st = dxca::dsound::stepDmoLock(false, lockDepth_);
      if (st.shouldLeave) {
        lockDepth_ = static_cast<uint32_t>(st.nextDepth);
        if (lockDepth_ == 0u) {
          lockOwnerTid_ = 0u;
        }
        lockCs_.leave();
      }
    }
    return S_OK;
  }

  // IMediaObjectInPlace methods.
  HRESULT STDMETHODCALLTYPE Process(ULONG ulSize, BYTE* pData, REFERENCE_TIME ts,
                                    DWORD dwFlags) override {
    dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
    return processLocked(ulSize, pData, ts, dwFlags);
  }
  HRESULT processLocked(ULONG ulSize, BYTE* pData, REFERENCE_TIME, DWORD dwFlags)
      DXCA_REQUIRES(lockCs_) {
    const uint32_t ch = std::clamp<uint32_t>(wfx_.nChannels, 1u, 2u);
    const uint32_t sr = std::max<uint32_t>(wfx_.nSamplesPerSec, 8000u);
    const bool is8Bit = !isFloat_ && (wfx_.wBitsPerSample == 8u);
    const uint32_t bpf = isFloat_ ? (ch * 4u) : (is8Bit ? ch : (ch * 2u));
    const auto plan = dxca::dsound::planDmoInPlaceProcess(
        pData != nullptr, static_cast<uint32_t>(ulSize), dwFlags, inputSet_, outputSet_, bpf);
    if (plan.code == 1u) return E_POINTER;
    if (plan.code == 2u) return E_INVALIDARG;
    if (plan.code == 3u) return kDmoErrTypeNotSet;
    const uint32_t frames = static_cast<uint32_t>(plan.frames);
    if (frames == 0u) return S_OK;

    const bool zeroIn = plan.zeroIn;
    const size_t totalSamp = static_cast<size_t>(frames) * ch;
    std::vector<float> tmp(totalSamp, 0.0f);
    if (!zeroIn) {
      if (isFloat_) {
        std::memcpy(tmp.data(), pData, totalSamp * sizeof(float));
      } else if (is8Bit) {
        for (size_t i = 0; i < totalSamp; ++i) {
          tmp[i] = (static_cast<float>(pData[i]) - 128.0f) / 128.0f;
        }
      } else {
        const auto* s16 = reinterpret_cast<const int16_t*>(pData);
        for (size_t i = 0; i < totalSamp; ++i) {
          tmp[i] = static_cast<float>(s16[i]) / 32768.0f;
        }
      }
    }
    processFramesFloat(tmp.data(), frames, ch, sr, zeroIn);
    if (isFloat_) {
      std::memcpy(pData, tmp.data(), totalSamp * sizeof(float));
    } else if (is8Bit) {
      for (size_t i = 0; i < totalSamp; ++i) {
        const long v = std::lround(std::clamp(tmp[i], -1.0f, 1.0f) * 127.0f) + 128l;
        pData[i] = static_cast<uint8_t>(std::clamp(v, 0l, 255l));
      }
    } else {
      auto* d16 = reinterpret_cast<int16_t*>(pData);
      for (size_t i = 0; i < totalSamp; ++i) {
        const long v = std::lround(std::clamp(tmp[i], -1.0f, 1.0f) * 32767.0f);
        d16[i] = static_cast<int16_t>(std::clamp(v, -32768l, 32767l));
      }
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Clone(IMediaObjectInPlace** ppObj) override {
    if (!ppObj) return E_POINTER;
    DxcaDmoBase* copy = cloneSelf();
    if (!copy) return E_OUTOFMEMORY;
    {
      dxca::protocol::ScopedHierarchicalLock dmoLock(lockCs_, dxca::protocol::LockLevel::Xapo);
      if (inputSet_) copy->SetInputType(0u, &inputType_, 0u);
      if (outputSet_) copy->SetOutputType(0u, &outputType_, 0u);
    }
    *ppObj = static_cast<IMediaObjectInPlace*>(copy);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetLatency(REFERENCE_TIME* pLat) override {
    if (!pLat) return E_POINTER;
    *pLat = 0;
    return S_OK;
  }

private:
  HRESULT querySupportedType(DWORD typeIdx, DMO_MEDIA_TYPE* pmt) const {
    if (typeIdx >= 2u) return kDmoErrNoMoreItems;
    if (pmt) {
      std::memset(pmt, 0, sizeof(*pmt));
      pmt->majortype = kMediaTypeAudio;
      pmt->subtype = (typeIdx == 0u) ? kMediaSubtypePcm : kMediaSubtypeIeeeFloat;
      pmt->bFixedSizeSamples = TRUE;
      pmt->formattype = kFormatWaveFormatEx;
    }
    return S_OK;
  }
  static void freeMediaType(DMO_MEDIA_TYPE& mt) {
    if (mt.pbFormat) {
      CoTaskMemFree(mt.pbFormat);
      mt.pbFormat = nullptr;
    }
    mt.cbFormat = 0u;
  }
  static void copyMediaType(DMO_MEDIA_TYPE& dst, const DMO_MEDIA_TYPE& src) {
    dst = src;
    dst.pUnk = nullptr;
    dst.pbFormat = nullptr;
    if (src.pbFormat && src.cbFormat > 0u) {
      dst.pbFormat = static_cast<BYTE*>(CoTaskMemAlloc(src.cbFormat));
      if (dst.pbFormat) {
        std::memcpy(dst.pbFormat, src.pbFormat, src.cbFormat);
      } else {
        dst.cbFormat = 0u;
      }
    }
  }

  dxca::protocol::TryAddRefCounter refCount_{1};
  dxca::protocol::CriticalSection lockCs_{};
  DWORD lockOwnerTid_ = 0u;
  uint32_t lockDepth_ = 0u;
  bool inputSet_ DXCA_GUARDED_BY(lockCs_) = false;
  bool outputSet_ DXCA_GUARDED_BY(lockCs_) = false;
  bool isFloat_ DXCA_GUARDED_BY(lockCs_) = false;
  WAVEFORMATEX wfx_ DXCA_GUARDED_BY(lockCs_){WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0};
  DMO_MEDIA_TYPE inputType_ DXCA_GUARDED_BY(lockCs_){};
  DMO_MEDIA_TYPE outputType_ DXCA_GUARDED_BY(lockCs_){};
  std::vector<uint8_t> stagedBytes_ DXCA_GUARDED_BY(lockCs_){};
  REFERENCE_TIME lastTs_ DXCA_GUARDED_BY(lockCs_) = 0;
};

class DmoGargle final : public DxcaDmoBase, public IDirectSoundFXGargle {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override {
    return DxcaDmoBase::QueryInterface(r, p);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaDmoBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaDmoBase::Release(); }
  HRESULT STDMETHODCALLTYPE SetAllParameters(LPCDSFXGargle p) override {
    if (!p || !dxca::dsound::validateDsfxGargle(p->dwRateHz, p->dwWaveShape)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAllParameters(LPDSFXGargle p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT queryEffectInterface(REFIID riid, void** ppv) override {
    if (IsEqualGUID(riid, IID_IDirectSoundFXGargle)) {
      *ppv = static_cast<IDirectSoundFXGargle*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  void processFramesFloat(float* data, uint32_t frames, uint32_t ch, uint32_t sr, bool) override {
    const float rate = std::clamp(static_cast<float>(params_.dwRateHz), 1.0f, 1000.0f);
    for (uint32_t f = 0u; f < frames; ++f) {
      const float env = (params_.dwWaveShape == DSFXGARGLE_WAVE_SQUARE)
                            ? (phase_ < 0.5f ? 1.0f : 0.0f)
                            : (phase_ < 0.5f ? phase_ * 2.0f : 2.0f - phase_ * 2.0f);
      for (uint32_t c = 0u; c < ch; ++c) {
        data[f * ch + c] *= env;
      }
      phase_ += rate / static_cast<float>(sr);
      if (phase_ >= 1.0f) phase_ -= std::floor(phase_);
    }
  }
  void resetEffectState() override { phase_ = 0.0f; }
  DxcaDmoBase* cloneSelf() override {
    auto* c = new (std::nothrow) DmoGargle();
    if (c) c->params_ = params_;
    return c;
  }

private:
  DSFXGargle params_{20u, DSFXGARGLE_WAVE_TRIANGLE};
  float phase_ = 0.0f;
};

class DmoDelayModBase : public DxcaDmoBase {
protected:
  void ensureRing(uint32_t ch) {
    const size_t need = static_cast<size_t>(kRingFrames) * std::max<uint32_t>(ch, 1u);
    if (ring_.size() != need) {
      ring_.assign(need, 0.0f);
      writeIdx_ = 0u;
    }
  }
  void resetEffectState() override {
    std::fill(ring_.begin(), ring_.end(), 0.0f);
    writeIdx_ = 0u;
    lfoPhase_ = 0.0f;
  }
  static constexpr uint32_t kRingFrames = 65536u;
  std::vector<float> ring_{};
  uint32_t writeIdx_ = 0u;
  float lfoPhase_ = 0.0f;
};

class DmoChorus final : public DmoDelayModBase, public IDirectSoundFXChorus {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override {
    return DxcaDmoBase::QueryInterface(r, p);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaDmoBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaDmoBase::Release(); }
  HRESULT STDMETHODCALLTYPE SetAllParameters(LPCDSFXChorus p) override {
    if (!p ||
        !dxca::dsound::validateDsfxChorus(p->fWetDryMix, p->fDepth, p->fFeedback, p->fFrequency,
                                          p->lWaveform, p->fDelay, p->lPhase)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAllParameters(LPDSFXChorus p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT queryEffectInterface(REFIID riid, void** ppv) override {
    if (IsEqualGUID(riid, IID_IDirectSoundFXChorus)) {
      *ppv = static_cast<IDirectSoundFXChorus*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  void processFramesFloat(float* data, uint32_t frames, uint32_t ch, uint32_t sr, bool) override {
    ensureRing(ch);
    const float wet = std::clamp(params_.fWetDryMix / 100.0f, 0.0f, 1.0f);
    const float fb = static_cast<float>(dxca::dsound::clampDmoFeedbackMilli(
                         dxca::efx_ir::quantizeFiniteI64(params_.fFeedback, 10.0, 250), true)) *
                     0.001f;
    const float baseMs = std::clamp(params_.fDelay, 0.0f, 20.0f);
    const float depthMs = std::clamp(params_.fDepth / 100.0f, 0.0f, 1.0f) * 5.0f;
    const float freq = std::clamp(params_.fFrequency, 0.01f, 10.0f);
    for (uint32_t f = 0u; f < frames; ++f) {
      const float lfo = std::sin(2.0f * 3.14159265f * lfoPhase_);
      const uint64_t delayUs = static_cast<uint64_t>(std::max<int64_t>(
          0,
          dxca::efx_ir::quantizeFiniteI64(baseMs + depthMs * (0.5f + 0.5f * lfo), 1000.0, 16000)));
      const uint32_t dFrames =
          dxca::dsound::computeDmoRingDelayFrames(delayUs, sr, 4096u, kRingFrames);
      const uint32_t readIdx = (writeIdx_ + kRingFrames - dFrames) & (kRingFrames - 1u);
      for (uint32_t c = 0u; c < ch; ++c) {
        const float x = data[f * ch + c];
        const float d = ring_[readIdx * ch + c];
        ring_[writeIdx_ * ch + c] = x + d * fb;
        data[f * ch + c] = x * (1.0f - wet) + d * wet;
      }
      writeIdx_ = (writeIdx_ + 1u) & (kRingFrames - 1u);
      lfoPhase_ += freq / static_cast<float>(sr);
      if (lfoPhase_ >= 1.0f) lfoPhase_ -= std::floor(lfoPhase_);
    }
  }
  DxcaDmoBase* cloneSelf() override {
    auto* c = new (std::nothrow) DmoChorus();
    if (c) c->params_ = params_;
    return c;
  }

private:
  DSFXChorus params_{50.0f, 10.0f, 25.0f, 1.1f, DSFXCHORUS_WAVE_SIN, 16.0f, DSFXCHORUS_PHASE_90};
};

class DmoFlanger final : public DmoDelayModBase, public IDirectSoundFXFlanger {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override {
    return DxcaDmoBase::QueryInterface(r, p);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaDmoBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaDmoBase::Release(); }
  HRESULT STDMETHODCALLTYPE SetAllParameters(LPCDSFXFlanger p) override {
    if (!p ||
        !dxca::dsound::validateDsfxFlanger(p->fWetDryMix, p->fDepth, p->fFeedback, p->fFrequency,
                                           p->lWaveform, p->fDelay, p->lPhase)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAllParameters(LPDSFXFlanger p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT queryEffectInterface(REFIID riid, void** ppv) override {
    if (IsEqualGUID(riid, IID_IDirectSoundFXFlanger)) {
      *ppv = static_cast<IDirectSoundFXFlanger*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  void processFramesFloat(float* data, uint32_t frames, uint32_t ch, uint32_t sr, bool) override {
    ensureRing(ch);
    const float wet = std::clamp(params_.fWetDryMix / 100.0f, 0.0f, 1.0f);
    const float fb = static_cast<float>(dxca::dsound::clampDmoFeedbackMilli(
                         dxca::efx_ir::quantizeFiniteI64(params_.fFeedback, 10.0, -500), true)) *
                     0.001f;
    const float baseMs = std::clamp(params_.fDelay, 0.0f, 4.0f);
    const float depthMs = std::clamp(params_.fDepth / 100.0f, 0.0f, 1.0f) * 3.0f;
    const float freq = std::clamp(params_.fFrequency, 0.01f, 10.0f);
    for (uint32_t f = 0u; f < frames; ++f) {
      const float lfo = std::sin(2.0f * 3.14159265f * lfoPhase_);
      const uint64_t delayUs = static_cast<uint64_t>(std::max<int64_t>(
          0,
          dxca::efx_ir::quantizeFiniteI64(baseMs + depthMs * (0.5f + 0.5f * lfo), 1000.0, 2000)));
      const uint32_t dFrames =
          dxca::dsound::computeDmoRingDelayFrames(delayUs, sr, 2048u, kRingFrames);
      const uint32_t readIdx = (writeIdx_ + kRingFrames - dFrames) & (kRingFrames - 1u);
      for (uint32_t c = 0u; c < ch; ++c) {
        const float x = data[f * ch + c];
        const float d = ring_[readIdx * ch + c];
        ring_[writeIdx_ * ch + c] = x + d * fb;
        data[f * ch + c] = x * (1.0f - wet) + d * wet;
      }
      writeIdx_ = (writeIdx_ + 1u) & (kRingFrames - 1u);
      lfoPhase_ += freq / static_cast<float>(sr);
      if (lfoPhase_ >= 1.0f) lfoPhase_ -= std::floor(lfoPhase_);
    }
  }
  DxcaDmoBase* cloneSelf() override {
    auto* c = new (std::nothrow) DmoFlanger();
    if (c) c->params_ = params_;
    return c;
  }

private:
  DSFXFlanger params_{
      50.0f, 100.0f, -50.0f, 0.25f, DSFXFLANGER_WAVE_SIN, 2.0f, DSFXFLANGER_PHASE_ZERO};
};

class DmoEcho final : public DmoDelayModBase, public IDirectSoundFXEcho {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override {
    return DxcaDmoBase::QueryInterface(r, p);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaDmoBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaDmoBase::Release(); }
  HRESULT STDMETHODCALLTYPE SetAllParameters(LPCDSFXEcho p) override {
    if (!p || !dxca::dsound::validateDsfxEcho(p->fWetDryMix, p->fFeedback, p->fLeftDelay,
                                              p->fRightDelay, p->lPanDelay)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAllParameters(LPDSFXEcho p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT queryEffectInterface(REFIID riid, void** ppv) override {
    if (IsEqualGUID(riid, IID_IDirectSoundFXEcho)) {
      *ppv = static_cast<IDirectSoundFXEcho*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  void processFramesFloat(float* data, uint32_t frames, uint32_t ch, uint32_t sr, bool) override {
    ensureRing(ch);
    const float wet = std::clamp(params_.fWetDryMix / 100.0f, 0.0f, 1.0f);
    const float fb = static_cast<float>(dxca::dsound::clampDmoFeedbackMilli(
                         dxca::efx_ir::quantizeFiniteI64(params_.fFeedback, 10.0, 500), false)) *
                     0.001f;
    const uint64_t lUs = static_cast<uint64_t>(
        std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(params_.fLeftDelay, 1000.0, 500000)));
    const uint64_t rUs = static_cast<uint64_t>(
        std::max<int64_t>(0, dxca::efx_ir::quantizeFiniteI64(params_.fRightDelay, 1000.0, 500000)));
    const uint32_t dL =
        dxca::dsound::computeDmoRingDelayFrames(lUs, sr, kRingFrames - 1u, kRingFrames);
    const uint32_t dR =
        dxca::dsound::computeDmoRingDelayFrames(rUs, sr, kRingFrames - 1u, kRingFrames);
    for (uint32_t f = 0u; f < frames; ++f) {
      for (uint32_t c = 0u; c < ch; ++c) {
        const uint32_t d = (c == 0u) ? dL : dR;
        const uint32_t rIdx = (writeIdx_ + kRingFrames - d) & (kRingFrames - 1u);
        const float x = data[f * ch + c];
        const float tap = ring_[rIdx * ch + c];
        ring_[writeIdx_ * ch + c] = x + tap * fb;
        data[f * ch + c] = x * (1.0f - wet) + tap * wet;
      }
      writeIdx_ = (writeIdx_ + 1u) & (kRingFrames - 1u);
    }
  }
  DxcaDmoBase* cloneSelf() override {
    auto* c = new (std::nothrow) DmoEcho();
    if (c) c->params_ = params_;
    return c;
  }

private:
  DSFXEcho params_{50.0f, 50.0f, 500.0f, 500.0f, DSFXECHO_PANDELAY_MIN};
};

class DmoDistortion final : public DxcaDmoBase, public IDirectSoundFXDistortion {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override {
    return DxcaDmoBase::QueryInterface(r, p);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaDmoBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaDmoBase::Release(); }
  HRESULT STDMETHODCALLTYPE SetAllParameters(LPCDSFXDistortion p) override {
    if (!p || !dxca::dsound::validateDsfxDistortion(p->fGain, p->fEdge, p->fPostEQCenterFrequency,
                                                    p->fPostEQBandwidth, p->fPreLowpassCutoff)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAllParameters(LPDSFXDistortion p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT queryEffectInterface(REFIID riid, void** ppv) override {
    if (IsEqualGUID(riid, IID_IDirectSoundFXDistortion)) {
      *ppv = static_cast<IDirectSoundFXDistortion*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  void processFramesFloat(float* data, uint32_t frames, uint32_t ch, uint32_t, bool) override {
    const float drive = 1.0f + std::clamp(params_.fEdge / 100.0f, 0.0f, 1.0f) * 8.0f;
    const float postGain = std::pow(10.0f, std::clamp(params_.fGain, -60.0f, 0.0f) / 20.0f);
    const size_t n = static_cast<size_t>(frames) * ch;
    for (size_t i = 0; i < n; ++i) {
      data[i] = std::tanh(data[i] * drive) * postGain;
    }
  }
  DxcaDmoBase* cloneSelf() override {
    auto* c = new (std::nothrow) DmoDistortion();
    if (c) c->params_ = params_;
    return c;
  }

private:
  DSFXDistortion params_{-18.0f, 15.0f, 2400.0f, 2400.0f, 8000.0f};
};

class DmoCompressor final : public DxcaDmoBase, public IDirectSoundFXCompressor {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override {
    return DxcaDmoBase::QueryInterface(r, p);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaDmoBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaDmoBase::Release(); }
  HRESULT STDMETHODCALLTYPE SetAllParameters(LPCDSFXCompressor p) override {
    if (!p || !dxca::dsound::validateDsfxCompressor(p->fGain, p->fAttack, p->fRelease,
                                                    p->fThreshold, p->fRatio, p->fPredelay)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetLatency(REFERENCE_TIME* pLat) override {
    if (!pLat) return E_POINTER;
    const int64_t pdUs = dxca::efx_ir::quantizeFiniteI64(params_.fPredelay, 1000.0, 4000);
    *pLat = static_cast<REFERENCE_TIME>(dxca::dsound::computeDmoCompressorLatencyHns(pdUs));
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAllParameters(LPDSFXCompressor p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT queryEffectInterface(REFIID riid, void** ppv) override {
    if (IsEqualGUID(riid, IID_IDirectSoundFXCompressor)) {
      *ppv = static_cast<IDirectSoundFXCompressor*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  void processFramesFloat(float* data, uint32_t frames, uint32_t ch, uint32_t sr, bool) override {
    const float makeup = std::pow(10.0f, std::clamp(params_.fGain, -60.0f, 60.0f) / 20.0f);
    const float thresh = std::pow(10.0f, std::clamp(params_.fThreshold, -60.0f, 0.0f) / 20.0f);
    const float ratio = std::clamp(params_.fRatio, 1.0f, 100.0f);
    const float attCoeff =
        std::exp(-1.0f / (std::max(0.0005f, params_.fAttack * 0.001f) * static_cast<float>(sr)));
    const float relCoeff =
        std::exp(-1.0f / (std::max(0.01f, params_.fRelease * 0.001f) * static_cast<float>(sr)));
    for (uint32_t f = 0u; f < frames; ++f) {
      float peak = 0.0f;
      for (uint32_t c = 0u; c < ch; ++c) {
        peak = std::max(peak, std::fabs(data[f * ch + c]));
      }
      const float coeff = (peak > env_) ? attCoeff : relCoeff;
      env_ = coeff * env_ + (1.0f - coeff) * peak;
      float g = 1.0f;
      if (env_ > thresh && env_ > 1.0e-6f) {
        g = std::pow(env_ / thresh, 1.0f / ratio - 1.0f);
      }
      for (uint32_t c = 0u; c < ch; ++c) {
        data[f * ch + c] *= g * makeup;
      }
    }
  }
  void resetEffectState() override { env_ = 0.0f; }
  DxcaDmoBase* cloneSelf() override {
    auto* c = new (std::nothrow) DmoCompressor();
    if (c) c->params_ = params_;
    return c;
  }

private:
  DSFXCompressor params_{0.0f, 10.0f, 200.0f, -20.0f, 3.0f, 4.0f};
  float env_ = 0.0f;
};

class DmoParamEq final : public DxcaDmoBase, public IDirectSoundFXParamEq {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override {
    return DxcaDmoBase::QueryInterface(r, p);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaDmoBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaDmoBase::Release(); }
  HRESULT STDMETHODCALLTYPE SetAllParameters(LPCDSFXParamEq p) override {
    if (!p || !dxca::dsound::validateDsfxParamEq(p->fCenter, p->fBandwidth, p->fGain)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAllParameters(LPDSFXParamEq p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT queryEffectInterface(REFIID riid, void** ppv) override {
    if (IsEqualGUID(riid, IID_IDirectSoundFXParamEq)) {
      *ppv = static_cast<IDirectSoundFXParamEq*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  void processFramesFloat(float* data, uint32_t frames, uint32_t ch, uint32_t sr, bool) override {
    const float fc = std::clamp(params_.fCenter, 20.0f, static_cast<float>(sr) * 0.45f);
    const float gainDb = std::clamp(params_.fGain, -15.0f, 15.0f);
    const float bw = std::max(0.1f, params_.fBandwidth / 12.0f);
    const float A = std::pow(10.0f, gainDb / 40.0f);
    const float w0 = 2.0f * 3.14159265f * fc / static_cast<float>(sr);
    const float alpha =
        std::sin(w0) * std::sinh(0.34657359f * bw * w0 / std::max(1e-4f, std::sin(w0)));
    const float b0 = 1.0f + alpha * A;
    const float b1 = -2.0f * std::cos(w0);
    const float b2 = 1.0f - alpha * A;
    const float a0 = 1.0f + alpha / A;
    const float a1 = b1;
    const float a2 = 1.0f - alpha / A;
    for (uint32_t f = 0u; f < frames; ++f) {
      for (uint32_t c = 0u; c < ch; ++c) {
        const float x = data[f * ch + c];
        const float y = (b0 * x + b1 * x1_[c] + b2 * x2_[c] - a1 * y1_[c] - a2 * y2_[c]) / a0;
        x2_[c] = x1_[c];
        x1_[c] = x;
        y2_[c] = y1_[c];
        y1_[c] = y;
        data[f * ch + c] = y;
      }
    }
  }
  void resetEffectState() override {
    x1_.fill(0.0f);
    x2_.fill(0.0f);
    y1_.fill(0.0f);
    y2_.fill(0.0f);
  }
  DxcaDmoBase* cloneSelf() override {
    auto* c = new (std::nothrow) DmoParamEq();
    if (c) c->params_ = params_;
    return c;
  }

private:
  DSFXParamEq params_{8000.0f, 12.0f, 0.0f};
  std::array<float, 2> x1_{};
  std::array<float, 2> x2_{};
  std::array<float, 2> y1_{};
  std::array<float, 2> y2_{};
};

class DmoWavesReverb final : public DmoDelayModBase, public IDirectSoundFXWavesReverb {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override {
    return DxcaDmoBase::QueryInterface(r, p);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaDmoBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaDmoBase::Release(); }
  HRESULT STDMETHODCALLTYPE SetAllParameters(LPCDSFXWavesReverb p) override {
    if (!p || !dxca::dsound::validateDsfxWavesReverb(p->fInGain, p->fReverbMix, p->fReverbTime,
                                                     p->fHighFreqRTRatio)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAllParameters(LPDSFXWavesReverb p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT queryEffectInterface(REFIID riid, void** ppv) override {
    if (IsEqualGUID(riid, IID_IDirectSoundFXWavesReverb)) {
      *ppv = static_cast<IDirectSoundFXWavesReverb*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  void processFramesFloat(float* data, uint32_t frames, uint32_t ch, uint32_t sr, bool) override {
    ensureRing(ch);
    const float inGain = std::pow(10.0f, std::clamp(params_.fInGain, -96.0f, 0.0f) / 20.0f);
    const float mix = std::clamp(
        std::pow(10.0f, std::clamp(params_.fReverbMix, -96.0f, 0.0f) / 20.0f), 0.0f, 1.0f);
    const float fb = static_cast<float>(dxca::dsound::clampDmoFeedbackMilli(
                         dxca::efx_ir::quantizeFiniteI64(
                             0.45f + (params_.fReverbTime / 3000.0f) * 0.45f, 1000.0, 600),
                         false)) *
                     0.001f;
    const uint32_t dSamp = dxca::dsound::computeDmoRingDelayFrames(29000u, sr, 8192u, kRingFrames);
    for (uint32_t f = 0u; f < frames; ++f) {
      const uint32_t rIdx = (writeIdx_ + kRingFrames - dSamp) & (kRingFrames - 1u);
      for (uint32_t c = 0u; c < ch; ++c) {
        const float x = data[f * ch + c] * inGain;
        const float tail = ring_[rIdx * ch + c];
        ring_[writeIdx_ * ch + c] = x + tail * fb;
        data[f * ch + c] = x + tail * mix;
      }
      writeIdx_ = (writeIdx_ + 1u) & (kRingFrames - 1u);
    }
  }
  DxcaDmoBase* cloneSelf() override {
    auto* c = new (std::nothrow) DmoWavesReverb();
    if (c) c->params_ = params_;
    return c;
  }

private:
  DSFXWavesReverb params_{0.0f, 0.0f, 1000.0f, 0.001f};
};

class DmoI3dl2Reverb final : public DmoDelayModBase, public IDirectSoundFXI3DL2Reverb {
public:
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID r, void** p) override {
    return DxcaDmoBase::QueryInterface(r, p);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return DxcaDmoBase::AddRef(); }
  ULONG STDMETHODCALLTYPE Release() override { return DxcaDmoBase::Release(); }
  HRESULT STDMETHODCALLTYPE SetAllParameters(LPCDSFXI3DL2Reverb p) override {
    if (!p || !dxca::dsound::validateDsfxI3dl2Reverb(
                  p->lRoom, p->lRoomHF, p->flRoomRolloffFactor, p->flDecayTime, p->flDecayHFRatio,
                  p->lReflections, p->flReflectionsDelay, p->lReverb, p->flReverbDelay,
                  p->flDiffusion, p->flDensity, p->flHFReference)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAllParameters(LPDSFXI3DL2Reverb p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPreset(DWORD preset) override {
    if (!dxca::dsound::validateI3dl2PresetAndQuality(preset, quality_)) {
      return DSERR_INVALIDPARAM;
    }
    preset_ = preset;
    const auto p = dxca::dsound::lookupI3dl2EnvPreset(preset);
    params_.lRoom = static_cast<LONG>(p.roomMb);
    params_.lRoomHF = static_cast<LONG>(p.roomHfMb);
    params_.flRoomRolloffFactor = 0.0f;
    params_.flDecayTime = static_cast<float>(p.decayTimeMs) * 0.001f;
    params_.flDecayHFRatio = static_cast<float>(p.decayHfRatioMilli) * 0.001f;
    params_.lReflections = static_cast<LONG>(p.reflMb);
    params_.flReflectionsDelay = static_cast<float>(p.reflDelayUs) * 1.0e-6f;
    params_.lReverb = static_cast<LONG>(p.reverbMb);
    params_.flReverbDelay = static_cast<float>(p.reverbDelayUs) * 1.0e-6f;
    params_.flDiffusion = static_cast<float>(p.diffusionMilli) * 0.1f;
    params_.flDensity = static_cast<float>(p.densityMilli) * 0.1f;
    params_.flHFReference = 5000.0f;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetPreset(LPDWORD preset) override {
    if (!preset) return DSERR_INVALIDPARAM;
    *preset = preset_;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE SetQuality(LONG quality) override {
    if (!dxca::dsound::validateI3dl2PresetAndQuality(preset_, quality)) {
      return DSERR_INVALIDPARAM;
    }
    quality_ = quality;
    return DS_OK;
  }
  HRESULT STDMETHODCALLTYPE GetQuality(LONG* quality) override {
    if (!quality) return DSERR_INVALIDPARAM;
    *quality = quality_;
    return DS_OK;
  }
  HRESULT queryEffectInterface(REFIID riid, void** ppv) override {
    if (IsEqualGUID(riid, IID_IDirectSoundFXI3DL2Reverb)) {
      *ppv = static_cast<IDirectSoundFXI3DL2Reverb*>(this);
      AddRef();
      return S_OK;
    }
    return E_NOINTERFACE;
  }
  void processFramesFloat(float* data, uint32_t frames, uint32_t ch, uint32_t sr, bool) override {
    ensureRing(ch);
    const float room =
        std::pow(10.0f, static_cast<float>(std::clamp<LONG>(params_.lRoom, -10000, 0)) / 2000.0f);
    const float fb = static_cast<float>(dxca::dsound::clampDmoFeedbackMilli(
                         dxca::efx_ir::quantizeFiniteI64(
                             0.4f + (params_.flDecayTime / 20.0f) * 0.5f, 1000.0, 500),
                         false)) *
                     0.001f;
    const uint32_t dSamp = dxca::dsound::computeDmoRingDelayFrames(37000u, sr, 8192u, kRingFrames);
    for (uint32_t f = 0u; f < frames; ++f) {
      const uint32_t rIdx = (writeIdx_ + kRingFrames - dSamp) & (kRingFrames - 1u);
      for (uint32_t c = 0u; c < ch; ++c) {
        const float x = data[f * ch + c];
        const float tail = ring_[rIdx * ch + c];
        ring_[writeIdx_ * ch + c] = x + tail * fb;
        data[f * ch + c] = x + tail * room;
      }
      writeIdx_ = (writeIdx_ + 1u) & (kRingFrames - 1u);
    }
  }
  DxcaDmoBase* cloneSelf() override {
    auto* c = new (std::nothrow) DmoI3dl2Reverb();
    if (c) {
      c->params_ = params_;
      c->preset_ = preset_;
      c->quality_ = quality_;
    }
    return c;
  }

private:
  DSFXI3DL2Reverb params_{-1000,  -100, 0.0f,   1.49f,  0.83f,  -2602,
                          0.007f, 200,  0.011f, 100.0f, 100.0f, 5000.0f};
  DWORD preset_ = DSFX_I3DL2_ENVIRONMENT_PRESET_DEFAULT;
  LONG quality_ = 2;
};

enum class DmoKind {
  Gargle,
  Chorus,
  Flanger,
  Echo,
  Distortion,
  Compressor,
  ParamEq,
  WavesReverb,
  I3dl2Reverb,
};

struct ClsidEntry {
  const GUID* clsid;
  DmoKind kind;
  const wchar_t* regStr;
  const wchar_t* desc;
};

inline const std::array<ClsidEntry, 9>& dmoEntries() {
  static const std::array<ClsidEntry, 9> kTable = {{
      {&GUID_DSFX_STANDARD_GARGLE, DmoKind::Gargle, L"{DAFD8210-5711-4B91-9FE3-F75B7AE279BF}",
       L"DirectSoundFX Gargle"},
      {&GUID_DSFX_STANDARD_CHORUS, DmoKind::Chorus, L"{EFE6629C-81F7-4281-BD91-C9D604A95AF6}",
       L"DirectSoundFX Chorus"},
      {&GUID_DSFX_STANDARD_FLANGER, DmoKind::Flanger, L"{EFCA3D92-DFD8-4672-A603-7420894BAD98}",
       L"DirectSoundFX Flanger"},
      {&GUID_DSFX_STANDARD_ECHO, DmoKind::Echo, L"{EF3E932C-D40B-4F51-8CCF-3F98F1B29D5D}",
       L"DirectSoundFX Echo"},
      {&GUID_DSFX_STANDARD_DISTORTION, DmoKind::Distortion,
       L"{EF114C90-CD1D-484E-96E5-09CFAF912A21}", L"DirectSoundFX Distortion"},
      {&GUID_DSFX_STANDARD_COMPRESSOR, DmoKind::Compressor,
       L"{EF011F79-4000-406D-87AF-BFFB3FC39D57}", L"DirectSoundFX Compressor"},
      {&GUID_DSFX_STANDARD_PARAMEQ, DmoKind::ParamEq, L"{120CED89-3BF4-4173-A132-3CB406CF3231}",
       L"DirectSoundFX ParamEq"},
      {&GUID_DSFX_WAVES_REVERB, DmoKind::WavesReverb, L"{87FC0268-9A55-4360-95AA-004A1D9DE26C}",
       L"DirectSoundFX WavesReverb"},
      {&GUID_DSFX_STANDARD_I3DL2REVERB, DmoKind::I3dl2Reverb,
       L"{EF985E71-D5C7-42D4-BA4D-2D073E2E96F4}", L"DirectSoundFX I3DL2Reverb"},
  }};
  return kTable;
}

class DsdmoClassFactory final : public IClassFactory {
public:
  explicit DsdmoClassFactory(DmoKind kind) : kind_(kind) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DsdmoClassFactory() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IClassFactory)) {
      *ppv = static_cast<IClassFactory*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    DxcaDmoBase* obj = nullptr;
    switch (kind_) {
      case DmoKind::Gargle:
        obj = new (std::nothrow) DmoGargle();
        break;
      case DmoKind::Chorus:
        obj = new (std::nothrow) DmoChorus();
        break;
      case DmoKind::Flanger:
        obj = new (std::nothrow) DmoFlanger();
        break;
      case DmoKind::Echo:
        obj = new (std::nothrow) DmoEcho();
        break;
      case DmoKind::Distortion:
        obj = new (std::nothrow) DmoDistortion();
        break;
      case DmoKind::Compressor:
        obj = new (std::nothrow) DmoCompressor();
        break;
      case DmoKind::ParamEq:
        obj = new (std::nothrow) DmoParamEq();
        break;
      case DmoKind::WavesReverb:
        obj = new (std::nothrow) DmoWavesReverb();
        break;
      case DmoKind::I3dl2Reverb:
        obj = new (std::nothrow) DmoI3dl2Reverb();
        break;
    }
    if (!obj) return E_OUTOFMEMORY;
    const HRESULT hr = obj->QueryInterface(riid, ppv);
    obj->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override {
    if (fLock) {
      gActiveObjects.fetch_add(1, std::memory_order_relaxed);
    } else {
      gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
    }
    return S_OK;
  }

private:
  DmoKind kind_;
  dxca::protocol::TryAddRefCounter refCount_{1};
};

}  // namespace

extern "C" {

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    gModuleHandle = hinstDLL;
    DisableThreadLibraryCalls(hinstDLL);
  }
  return TRUE;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  for (const auto& e : dmoEntries()) {
    if (IsEqualGUID(rclsid, *e.clsid)) {
      auto* fac = new (std::nothrow) DsdmoClassFactory(e.kind);
      if (!fac) return E_OUTOFMEMORY;
      const HRESULT hr = fac->QueryInterface(riid, ppv);
      fac->Release();
      return hr;
    }
  }
  return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return (gActiveObjects.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t modPath[MAX_PATH] = L"C:\\windows\\system32\\dsdmo.dll";
  if (gModuleHandle) {
    wchar_t queried[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(gModuleHandle, queried, MAX_PATH);
    if (len > 0u && len < MAX_PATH) {
      wcsncpy(modPath, queried, MAX_PATH - 1u);
      modPath[MAX_PATH - 1u] = L'\0';
    }
  }
  for (const auto& e : dmoEntries()) {
    wchar_t sub[96]{};
    wchar_t inp[128]{};
    _snwprintf(sub, 95u, L"CLSID\\%ls", e.regStr);
    _snwprintf(inp, 127u, L"CLSID\\%ls\\InprocServer32", e.regStr);
    HKEY hk = nullptr;
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, sub, 0u, nullptr, 0u, KEY_WRITE, nullptr, &hk,
                        nullptr) == ERROR_SUCCESS) {
      RegSetValueExW(hk, nullptr, 0u, REG_SZ, reinterpret_cast<const BYTE*>(e.desc),
                     static_cast<DWORD>((std::wcslen(e.desc) + 1u) * sizeof(wchar_t)));
      RegCloseKey(hk);
    }
    HKEY hkIn = nullptr;
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, inp, 0u, nullptr, 0u, KEY_WRITE, nullptr, &hkIn,
                        nullptr) == ERROR_SUCCESS) {
      RegSetValueExW(hkIn, nullptr, 0u, REG_SZ, reinterpret_cast<const BYTE*>(modPath),
                     static_cast<DWORD>((std::wcslen(modPath) + 1u) * sizeof(wchar_t)));
      static constexpr wchar_t kTM[] = L"Both";
      RegSetValueExW(hkIn, L"ThreadingModel", 0u, REG_SZ, reinterpret_cast<const BYTE*>(kTM),
                     static_cast<DWORD>(sizeof(kTM)));
      RegCloseKey(hkIn);
    }
  }
  return S_OK;
}

HRESULT WINAPI DllUnregisterServer(void) {
  for (const auto& e : dmoEntries()) {
    wchar_t sub[96]{};
    wchar_t inp[128]{};
    _snwprintf(sub, 95u, L"CLSID\\%ls", e.regStr);
    _snwprintf(inp, 127u, L"CLSID\\%ls\\InprocServer32", e.regStr);
    RegDeleteKeyW(HKEY_CLASSES_ROOT, inp);
    RegDeleteKeyW(HKEY_CLASSES_ROOT, sub);
  }
  return S_OK;
}

}  // extern "C"
