// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "dmusic_state.hpp"

namespace dxca::dmusic::com {

class DxcaSegment final : public IDirectMusicSegment8Com {
public:
  explicit DxcaSegment(DmusSegmentData data) : data_(std::move(data)) {
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSegment() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  const DmusSegmentData& data() const noexcept { return data_; }
  uint32_t repeats() const noexcept { return data_.repeats; }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicSegment) ||
        IsEqualGUID(riid, kIidIDirectMusicSegment2) ||
        IsEqualGUID(riid, kIidIDirectMusicSegment8)) {
      *ppv = static_cast<IDirectMusicSegment8Com*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE GetLength(int32_t* pmtLength) override {
    if (!pmtLength) return E_POINTER;
    *pmtLength = static_cast<int32_t>(data_.lengthMusicTime);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetLength(int32_t mtLength) override {
    data_.lengthMusicTime = std::max<int32_t>(0, mtLength);
    data_.durationUs = musicTimeToMicros(data_.lengthMusicTime, data_.defaultTempoBpm);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetRepeats(DWORD* pdwRepeats) override {
    if (!pdwRepeats) return E_POINTER;
    *pdwRepeats = data_.repeats;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetRepeats(DWORD dwRepeats) override {
    data_.repeats = dwRepeats;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDefaultResolution(DWORD* p) override {
    if (p) *p = 0u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetDefaultResolution(DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetTrack(REFGUID, DWORD, DWORD, void** pp) override {
    if (pp) *pp = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE GetTrackGroup(IUnknown* pTrack, DWORD* pdwGroupBits) override {
    if (!pTrack || !pdwGroupBits) return E_POINTER;
    *pdwGroupBits = 1u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE InsertTrack(IUnknown*, DWORD) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE RemoveTrack(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE InitPlay(IUnknown** ppSegState, IUnknown*, DWORD) override;
  HRESULT STDMETHODCALLTYPE GetGraph(IUnknown** pp) override {
    if (pp) *pp = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE SetGraph(IUnknown*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE AddNotificationType(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE RemoveNotificationType(REFGUID) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetParam(REFGUID, DWORD, DWORD, int32_t, int32_t*, void*) override {
    return kDmusErrNotFound;
  }
  HRESULT STDMETHODCALLTYPE SetParam(REFGUID, DWORD, DWORD, int32_t, void*) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Clone(int32_t, int32_t, IDirectMusicSegment8Com** pp) override {
    if (!pp) return E_POINTER;
    *pp = new (std::nothrow) DxcaSegment(data_);
    return *pp ? S_OK : E_OUTOFMEMORY;
  }
  HRESULT STDMETHODCALLTYPE SetStartPoint(int32_t) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetStartPoint(int32_t* p) override {
    if (p) *p = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetLoopPoints(int32_t, int32_t) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE GetLoopPoints(int32_t* a, int32_t* b) override {
    if (a) *a = 0;
    if (b) *b = static_cast<int32_t>(data_.lengthMusicTime);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetPChannelsUsed(DWORD, DWORD*) override { return S_OK; }
  HRESULT STDMETHODCALLTYPE SetTrackConfig(REFGUID, DWORD, DWORD, DWORD, DWORD) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetAudioPathConfig(IUnknown** pp) override {
    if (pp) *pp = nullptr;
    return E_NOINTERFACE;
  }
  HRESULT STDMETHODCALLTYPE Compose(int32_t, IUnknown*, IUnknown*, IUnknown** pp) override {
    if (!pp) return E_POINTER;
    *pp = nullptr;
    auto* composed = new (std::nothrow) DxcaSegment(data_);
    if (!composed) return E_OUTOFMEMORY;
    *pp = static_cast<IDirectMusicSegment8Com*>(composed);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Download(IUnknown*) override {
    if (!data_.dlsBytes.empty()) {
      (void)winedxca_midi_command(DXCA_MIDI_ACT_LOAD_BANK, 0u, data_.dlsBytes.data(),
                                  static_cast<uint32_t>(data_.dlsBytes.size()), nullptr);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Unload(IUnknown*) override { return S_OK; }

private:
  LONG refCount_ = 1;
  DmusSegmentData data_{};
};

class DxcaSegmentState final : public IDirectMusicSegmentState8Com {
public:
  explicit DxcaSegmentState(DxcaSegment* seg) : segment_(seg) {
    if (segment_) segment_->AddRef();
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaSegmentState() {
    if (segment_) segment_->Release();
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  void setPlaying(bool v) noexcept { playing_.store(v, std::memory_order_release); }
  bool isPlaying() const noexcept { return playing_.load(std::memory_order_acquire); }
  DxcaSegment* segment() const noexcept { return segment_; }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicSegmentState) ||
        IsEqualGUID(riid, kIidIDirectMusicSegmentState8)) {
      *ppv = static_cast<IDirectMusicSegmentState8Com*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE GetRepeats(DWORD* pdwRepeats) override {
    return segment_ ? segment_->GetRepeats(pdwRepeats) : E_FAIL;
  }
  HRESULT STDMETHODCALLTYPE GetSegment(IDirectMusicSegment8Com** ppSegment) override {
    if (!ppSegment) return E_POINTER;
    *ppSegment = segment_;
    if (segment_) segment_->AddRef();
    return segment_ ? S_OK : E_FAIL;
  }
  HRESULT STDMETHODCALLTYPE GetStartTime(int32_t* p) override {
    if (p) *p = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetSeek(int32_t* p) override {
    if (p) *p = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetStartPoint(int32_t* p) override {
    if (p) *p = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetTrackConfig(REFGUID, DWORD, DWORD, DWORD, DWORD) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetObjectInPath(DWORD, DWORD, DWORD, REFGUID, DWORD, REFIID riid,
                                            void** pp) override {
    return createDsoundObjectForPath(riid, pp);
  }

  void setVoiceSlot(uint32_t voiceId, uint32_t bufferId, uint32_t slotIdx = 0u,
                    bool slotOwned = false, uint32_t playSeq = 0u) noexcept {
    voiceId_ = voiceId;
    bufferId_ = bufferId;
    slotIdx_ = slotIdx;
    slotOwned_ = slotOwned;
    playSeq_ = playSeq;
  }
  uint32_t voiceId() const noexcept { return voiceId_; }
  uint32_t bufferId() const noexcept { return bufferId_; }
  uint32_t slotIdx() const noexcept { return slotIdx_; }
  bool slotOwned() const noexcept { return slotOwned_; }
  uint32_t playSeq() const noexcept { return playSeq_; }
  void clearSlotOwned() noexcept { slotOwned_ = false; }

private:
  LONG refCount_ = 1;
  DxcaSegment* segment_ = nullptr;
  std::atomic<bool> playing_{true};
  uint32_t voiceId_ = 0u;
  uint32_t bufferId_ = 0u;
  uint32_t slotIdx_ = 0u;
  bool slotOwned_ = false;
  uint32_t playSeq_ = 0u;
};

class DxcaAudioPath final : public IDirectMusicAudioPath8Com {
public:
  DxcaAudioPath() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaAudioPath() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIDirectMusicAudioPath)) {
      *ppv = static_cast<IDirectMusicAudioPath8Com*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE GetObjectInPath(DWORD, DWORD, DWORD, REFGUID, DWORD, REFIID riid,
                                            void** pp) override {
    return createDsoundObjectForPath(riid, pp);
  }
  HRESULT STDMETHODCALLTYPE Activate(BOOL fActivate) override {
    active_ = (fActivate != FALSE);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE SetVolume(LONG lVolume, DWORD) override {
    volumeMb_ = lVolume;
    (void)winedxca_midi_command(DXCA_MIDI_ACT_SET_VOLUME, dmusAttenuationMbToWinmmVol(lVolume),
                                nullptr, 0u, nullptr);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE ConvertPChannel(DWORD inCh, DWORD* outCh) override {
    if (!outCh) return E_POINTER;
    *outCh = inCh;
    return S_OK;
  }

private:
  LONG refCount_ = 1;
  bool active_ = true;
  LONG volumeMb_ = 0;
};

IDirectMusicSegment8Com* newDmusEmptySegment();
IUnknown* newDmusReferenceClock();
IUnknown* newDmusDownloadedInstrument();
IUnknown* newDmusPort();
HRESULT createDmusLoaderObject(IUnknown** out);
HRESULT createDmusSegmentObject(IUnknown** out);
HRESULT createDmusCollectionObject(IUnknown** out);
HRESULT createDmusDirectMusic8Object(IUnknown** out);
IDirectMusic8Com* newDmusDirectMusic8();

}  // namespace dxca::dmusic::com
