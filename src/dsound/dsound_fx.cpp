// Layer 2: DirectSound 8 built-in FX nodes, custom DMO bridge, and SetFX/GetObjectInPath.
#include "dsound_objects.hpp"

namespace dxca::dsound::detail {

class DxcaFxGargle final : public IDirectSoundFXGargle, public DxcaFxNode {
public:
  DxcaFxGargle(DxcaDirectSoundBuffer* owner, uint32_t auxSlot) : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXGargle)) {
      *ppv = static_cast<IDirectSoundFXGargle*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXGargle* p) override {
    if (!p || !dxca::dsound::validateDsfxGargle(p->dwRateHz, p->dwWaveShape)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXGargle* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_GARGLE; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff =
        dxca::dsound::lowerDsfxGargle(effId, params_.dwRateHz, params_.dwWaveShape);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXGargle params_{20u, DSFXGARGLE_WAVE_TRIANGLE};
};

class DxcaFxChorus final : public IDirectSoundFXChorus, public DxcaFxNode {
public:
  DxcaFxChorus(DxcaDirectSoundBuffer* owner, uint32_t auxSlot) : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXChorus)) {
      *ppv = static_cast<IDirectSoundFXChorus*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXChorus* p) override {
    if (!p ||
        !dxca::dsound::validateDsfxChorus(p->fWetDryMix, p->fDepth, p->fFeedback, p->fFrequency,
                                          p->lWaveform, p->fDelay, p->lPhase)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXChorus* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_CHORUS; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxChorus(
        effId, params_.fWetDryMix, params_.fDepth, params_.fFeedback, params_.fFrequency,
        params_.lWaveform, params_.fDelay, params_.lPhase);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXChorus params_{50.0f, 10.0f, 25.0f, 1.1f, DSFXCHORUS_WAVE_SIN, 16.0f, DSFXCHORUS_PHASE_90};
};

class DxcaFxFlanger final : public IDirectSoundFXFlanger, public DxcaFxNode {
public:
  DxcaFxFlanger(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXFlanger)) {
      *ppv = static_cast<IDirectSoundFXFlanger*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXFlanger* p) override {
    if (!p ||
        !dxca::dsound::validateDsfxFlanger(p->fWetDryMix, p->fDepth, p->fFeedback, p->fFrequency,
                                           p->lWaveform, p->fDelay, p->lPhase)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXFlanger* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_FLANGER; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxFlanger(
        effId, params_.fWetDryMix, params_.fDepth, params_.fFeedback, params_.fFrequency,
        params_.lWaveform, params_.fDelay, params_.lPhase);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXFlanger params_{
      50.0f, 100.0f, -50.0f, 0.25f, DSFXFLANGER_WAVE_SIN, 2.0f, DSFXFLANGER_PHASE_ZERO};
};

class DxcaFxEcho final : public IDirectSoundFXEcho, public DxcaFxNode {
public:
  DxcaFxEcho(DxcaDirectSoundBuffer* owner, uint32_t auxSlot) : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXEcho)) {
      *ppv = static_cast<IDirectSoundFXEcho*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXEcho* p) override {
    if (!p || !dxca::dsound::validateDsfxEcho(p->fWetDryMix, p->fFeedback, p->fLeftDelay,
                                              p->fRightDelay, p->lPanDelay)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXEcho* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_ECHO; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff =
        dxca::dsound::lowerDsfxEcho(effId, params_.fWetDryMix, params_.fFeedback,
                                    params_.fLeftDelay, params_.fRightDelay, params_.lPanDelay);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXEcho params_{50.0f, 50.0f, 500.0f, 500.0f, 0};
};

class DxcaFxDistortion final : public IDirectSoundFXDistortion, public DxcaFxNode {
public:
  DxcaFxDistortion(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXDistortion)) {
      *ppv = static_cast<IDirectSoundFXDistortion*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXDistortion* p) override {
    if (!p || !dxca::dsound::validateDsfxDistortion(p->fGain, p->fEdge, p->fPostEQCenterFrequency,
                                                    p->fPostEQBandwidth, p->fPreLowpassCutoff)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXDistortion* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_DISTORTION; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxDistortion(
        effId, params_.fGain, params_.fEdge, params_.fPostEQCenterFrequency,
        params_.fPostEQBandwidth, params_.fPreLowpassCutoff);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXDistortion params_{-18.0f, 15.0f, 2400.0f, 2400.0f, 8000.0f};
};

class DxcaFxCompressor final : public IDirectSoundFXCompressor, public DxcaFxNode {
public:
  DxcaFxCompressor(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXCompressor)) {
      *ppv = static_cast<IDirectSoundFXCompressor*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXCompressor* p) override {
    if (!p || !dxca::dsound::validateDsfxCompressor(p->fGain, p->fAttack, p->fRelease,
                                                    p->fThreshold, p->fRatio, p->fPredelay)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXCompressor* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_COMPRESSOR; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff =
        dxca::dsound::lowerDsfxCompressor(effId, params_.fGain, params_.fAttack, params_.fRelease,
                                          params_.fThreshold, params_.fRatio);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXCompressor params_{0.0f, 10.0f, 200.0f, -20.0f, 3.0f, 4.0f};
};

class DxcaFxParamEq final : public IDirectSoundFXParamEq, public DxcaFxNode {
public:
  DxcaFxParamEq(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXParamEq)) {
      *ppv = static_cast<IDirectSoundFXParamEq*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXParamEq* p) override {
    if (!p || !dxca::dsound::validateDsfxParamEq(p->fCenter, p->fBandwidth, p->fGain)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXParamEq* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_PARAMEQ; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff =
        dxca::dsound::lowerDsfxParamEq(effId, params_.fCenter, params_.fBandwidth, params_.fGain);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXParamEq params_{8000.0f, 12.0f, 0.0f};
};

class DxcaFxWavesReverb final : public IDirectSoundFXWavesReverb, public DxcaFxNode {
public:
  DxcaFxWavesReverb(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXWavesReverb)) {
      *ppv = static_cast<IDirectSoundFXWavesReverb*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(const DSFXWavesReverb* p) override {
    if (!p || !dxca::dsound::validateDsfxWavesReverb(p->fInGain, p->fReverbMix, p->fReverbTime,
                                                     p->fHighFreqRTRatio)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(DSFXWavesReverb* p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_WAVES_REVERB; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxWavesReverb(
        effId, params_.fInGain, params_.fReverbMix, params_.fReverbTime, params_.fHighFreqRTRatio);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DSFXWavesReverb params_{0.0f, 0.0f, 1000.0f, 0.001f};
};

class DxcaFxI3dl2Reverb final : public IDirectSoundFXI3DL2Reverb, public DxcaFxNode {
public:
  DxcaFxI3dl2Reverb(DxcaDirectSoundBuffer* owner, uint32_t auxSlot)
      : owner_(owner), auxSlot_(auxSlot) {}

  HRESULT WINAPI QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectSoundFXI3DL2Reverb)) {
      *ppv = static_cast<IDirectSoundFXI3DL2Reverb*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG WINAPI AddRef() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG WINAPI Release() override {
    const int32_t next = refCount_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT WINAPI SetAllParameters(LPCDSFXI3DL2Reverb p) override {
    if (!p || !dxca::dsound::validateDsfxI3dl2Reverb(
                  p->lRoom, p->lRoomHF, p->flRoomRolloffFactor, p->flDecayTime, p->flDecayHFRatio,
                  p->lReflections, p->flReflectionsDelay, p->lReverb, p->flReverbDelay,
                  p->flDiffusion, p->flDensity, p->flHFReference)) {
      return DSERR_INVALIDPARAM;
    }
    params_ = *p;
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetAllParameters(LPDSFXI3DL2Reverb p) override {
    if (!p) return DSERR_INVALIDPARAM;
    *p = params_;
    return DS_OK;
  }
  HRESULT WINAPI SetPreset(DWORD dwPreset) override {
    if (!dxca::dsound::validateI3dl2PresetAndQuality(dwPreset, quality_)) {
      return DSERR_INVALIDPARAM;
    }
    preset_ = dwPreset;
    const auto p = dxca::dsound::lookupI3dl2EnvPreset(dwPreset);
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
    pushToUnix();
    return DS_OK;
  }
  HRESULT WINAPI GetPreset(DWORD* pdwPreset) override {
    if (!pdwPreset) return DSERR_INVALIDPARAM;
    *pdwPreset = preset_;
    return DS_OK;
  }
  HRESULT WINAPI SetQuality(LONG lQuality) override {
    if (!dxca::dsound::validateI3dl2PresetAndQuality(preset_, lQuality)) {
      return DSERR_INVALIDPARAM;
    }
    quality_ = lQuality;
    return DS_OK;
  }
  HRESULT WINAPI GetQuality(LONG* plQuality) override {
    if (!plQuality) return DSERR_INVALIDPARAM;
    *plQuality = quality_;
    return DS_OK;
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override { return QueryInterface(riid, ppv); }
  ULONG AddRefFx() override { return AddRef(); }
  ULONG ReleaseFx() override { return Release(); }
  REFCLSID clsid() const noexcept override { return GUID_DSFX_STANDARD_I3DL2REVERB; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {
    if (!owner_ || auxSlot_ == 0u || auxSlot_ > 4u) return;
    const uint32_t effId = kFxEffectBaseId + (auxSlot_ - 1u);
    const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerDsfxI3dl2Reverb(
        effId, params_.lRoom, params_.lRoomHF, params_.flRoomRolloffFactor, params_.flDecayTime,
        params_.flDecayHFRatio, params_.lReflections, params_.flReflectionsDelay, params_.lReverb,
        params_.flReverbDelay, params_.flDiffusion, params_.flDensity);
    winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 0, nullptr);
    DxcaCmdEfxSlotPayload slot{kFxAuxSlotBase + (auxSlot_ - 1u), effId, 1.0f, 1u};
    winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 0, nullptr);
  }

private:
  dxca::protocol::TryAddRefCounter refCount_{1};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  DWORD preset_ = 0u;
  LONG quality_ = 2;
  DSFXI3DL2Reverb params_{-1000,  -100, 0.0f,   1.49f,  0.83f,  -2602,
                          0.007f, 200,  0.011f, 100.0f, 100.0f, 5000.0f};
};

class DxcaMemMediaBuffer final : public IMediaBuffer {
public:
  DxcaMemMediaBuffer(BYTE* ptr, DWORD len, DWORD cap) : ptr_(ptr), len_(len), cap_(cap) {}
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IMediaBuffer)) {
      *ppv = static_cast<IMediaBuffer*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(ref_.addRef()); }
  ULONG STDMETHODCALLTYPE Release() override {
    const int32_t next = ref_.release();
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE SetLength(DWORD cbLen) override {
    if (cbLen > cap_) return E_INVALIDARG;
    len_ = cbLen;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetMaxLength(DWORD* pcbMax) override {
    if (!pcbMax) return E_POINTER;
    *pcbMax = cap_;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetBufferAndLength(BYTE** ppBuf, DWORD* pcbLen) override {
    if (ppBuf) *ppBuf = ptr_;
    if (pcbLen) *pcbLen = len_;
    return S_OK;
  }

private:
  dxca::protocol::TryAddRefCounter ref_{1};
  BYTE* ptr_;
  DWORD len_;
  DWORD cap_;
};

class DxcaFxCustomDmo final : public DxcaFxNode {
public:
  static DxcaFxCustomDmo* create(REFCLSID clsid, DxcaDirectSoundBuffer* owner, uint32_t auxSlot,
                                 const WAVEFORMATEX* wfx) {
    IMediaObjectInPlace* inPlace = nullptr;
    IMediaObject* dmo = nullptr;
    if (FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_IMediaObjectInPlace,
                                reinterpret_cast<void**>(&inPlace)))) {
      inPlace = nullptr;
      if (FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_IMediaObject,
                                  reinterpret_cast<void**>(&dmo)))) {
        return nullptr;
      }
    }
    if (!dmo && inPlace) {
      inPlace->QueryInterface(IID_IMediaObject, reinterpret_cast<void**>(&dmo));
    }
    if (dmo && wfx) {
      static constexpr GUID kMtAudio = {
          0x73647561u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
      static constexpr GUID kStPcm = {
          0x00000001u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
      static constexpr GUID kStFloat = {
          0x00000003u, 0x0000u, 0x0010u, {0x80u, 0x00u, 0x00u, 0xAAu, 0x00u, 0x38u, 0x9Bu, 0x71u}};
      static constexpr GUID kFmtWfx = {
          0x05589F81u, 0xC356u, 0x11CEu, {0xBFu, 0x01u, 0x00u, 0xAAu, 0x00u, 0x55u, 0x59u, 0x5Au}};
      WAVEFORMATEX copyWfx = *wfx;
      copyWfx.cbSize = 0u;
      DMO_MEDIA_TYPE mt{};
      mt.majortype = kMtAudio;
      mt.subtype = (copyWfx.wFormatTag == WAVE_FORMAT_IEEE_FLOAT) ? kStFloat : kStPcm;
      mt.bFixedSizeSamples = TRUE;
      mt.lSampleSize = std::max<ULONG>(copyWfx.nBlockAlign, 1u);
      mt.formattype = kFmtWfx;
      mt.cbFormat = sizeof(WAVEFORMATEX);
      mt.pbFormat = reinterpret_cast<BYTE*>(&copyWfx);
      const HRESULT hrIn = dmo->SetInputType(0u, &mt, 0u);
      const HRESULT hrOut = dmo->SetOutputType(0u, &mt, 0u);
      if (FAILED(hrIn) || FAILED(hrOut)) {
        dmo->Release();
        if (inPlace) inPlace->Release();
        return nullptr;
      }
      dmo->AllocateStreamingResources();
    }
    const DWORD avgBps = (wfx && wfx->nAvgBytesPerSec > 0u) ? wfx->nAvgBytesPerSec : 176400u;
    return new (std::nothrow) DxcaFxCustomDmo(clsid, owner, auxSlot, inPlace, dmo, avgBps);
  }

  ~DxcaFxCustomDmo() override {
    if (dmo_) dmo_->Release();
    if (inPlace_) inPlace_->Release();
  }

  HRESULT QueryFxInterface(REFIID riid, void** ppv) override {
    if (dmo_) {
      return dmo_->QueryInterface(riid, ppv);
    }
    if (inPlace_) {
      return inPlace_->QueryInterface(riid, ppv);
    }
    return E_NOINTERFACE;
  }
  ULONG AddRefFx() override { return static_cast<ULONG>(refCount_.addRef()); }
  ULONG ReleaseFx() override {
    const int32_t next = refCount_.release();
    if (next == 0) {
      delete this;
      return 0u;
    }
    return static_cast<ULONG>(next);
  }
  REFCLSID clsid() const noexcept override { return clsid_; }
  uint32_t auxSlot() const noexcept override { return auxSlot_; }
  bool isCustomDmo() const noexcept override { return true; }
  void setAuxSlot(uint32_t slot) noexcept override { auxSlot_ = slot; }
  void detachOwner() noexcept override { owner_ = nullptr; }
  void pushToUnix() override {}

  void processInPlace(uint8_t* data, uint32_t bytes, uint64_t startByteOffset) override {
    if (!data || bytes == 0u) return;
    const REFERENCE_TIME refTs = static_cast<REFERENCE_TIME>(
        (startByteOffset * 10000000ull) / std::max<uint32_t>(1u, avgBytesPerSec_));
    if (inPlace_) {
      inPlace_->Process(bytes, data, refTs, DMO_INPLACE_NORMAL);
      return;
    }
    if (dmo_) {
      std::vector<uint8_t> outVec(bytes, 0u);
      auto* inBuf = new (std::nothrow) DxcaMemMediaBuffer(data, bytes, bytes);
      auto* outBuf = new (std::nothrow) DxcaMemMediaBuffer(outVec.data(), 0u, bytes);
      if (inBuf && outBuf) {
        if (SUCCEEDED(dmo_->ProcessInput(0u, inBuf, 0u, refTs, 0))) {
          DMO_OUTPUT_DATA_BUFFER odb{outBuf, 0u, 0, 0};
          DWORD status = 0u;
          if (SUCCEEDED(dmo_->ProcessOutput(0u, 1u, &odb, &status))) {
            BYTE* outPtr = nullptr;
            DWORD outLen = 0u;
            if (SUCCEEDED(outBuf->GetBufferAndLength(&outPtr, &outLen)) && outPtr && outLen > 0u) {
              std::memcpy(data, outPtr, std::min<DWORD>(bytes, outLen));
            }
          }
        }
      }
      if (inBuf) inBuf->Release();
      if (outBuf) outBuf->Release();
    }
  }

private:
  DxcaFxCustomDmo(REFCLSID clsid, DxcaDirectSoundBuffer* owner, uint32_t auxSlot,
                  IMediaObjectInPlace* inPlace, IMediaObject* dmo, DWORD avgBps)
      : clsid_(clsid),
        owner_(owner),
        auxSlot_(auxSlot),
        inPlace_(inPlace),
        dmo_(dmo),
        avgBytesPerSec_(avgBps) {}

  dxca::protocol::TryAddRefCounter refCount_{1};
  GUID clsid_{};
  DxcaDirectSoundBuffer* owner_ = nullptr;
  uint32_t auxSlot_ = 0u;
  IMediaObjectInPlace* inPlace_ = nullptr;
  IMediaObject* dmo_ = nullptr;
  DWORD avgBytesPerSec_ = 176400u;
};

DxcaFxNode* createDsfxNode(REFCLSID clsid, DxcaDirectSoundBuffer* owner, uint32_t auxSlot,
                           const WAVEFORMATEX* wfx) {
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_GARGLE))
    return new (std::nothrow) DxcaFxGargle(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_CHORUS))
    return new (std::nothrow) DxcaFxChorus(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_FLANGER))
    return new (std::nothrow) DxcaFxFlanger(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_ECHO))
    return new (std::nothrow) DxcaFxEcho(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_DISTORTION))
    return new (std::nothrow) DxcaFxDistortion(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_COMPRESSOR))
    return new (std::nothrow) DxcaFxCompressor(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_PARAMEQ))
    return new (std::nothrow) DxcaFxParamEq(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_WAVES_REVERB))
    return new (std::nothrow) DxcaFxWavesReverb(owner, auxSlot);
  if (IsEqualGUID(clsid, GUID_DSFX_STANDARD_I3DL2REVERB))
    return new (std::nothrow) DxcaFxI3dl2Reverb(owner, auxSlot);
  return DxcaFxCustomDmo::create(clsid, owner, auxSlot, wfx);
}

HRESULT WINAPI DxcaDirectSoundBuffer::SetFX(DWORD dwEffectsCount, LPDSEFFECTDESC pDSFXDesc,
                                            LPDWORD pdwResultCodes) {
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  DWORD curPlay = 0u;
  DWORD curWrite = 0u;
  bool curPlaying = false;
  if (!isPrimary_) {
    readCursorAndStateLocked(curPlay, curWrite, curPlaying);
  }
  bool hasLocks = false;
  if (slab_) {
    dxca::protocol::ScopedHierarchicalCs slabLock(&slab_->cs, dxca::protocol::LockLevel::Xapo);
    hasLocks = !slab_->activeLocks.empty();
  }
  const uint32_t pre = dxca::dsound::validateSetFxPreconditions(
      isPrimary_, (flags_ & DSBCAPS_CTRLFX) != 0u, curPlaying, hasLocks, dwEffectsCount,
      pDSFXDesc != nullptr, pdwResultCodes != nullptr);
  if (pre != 0u) {
    if (pre == 1u) return DSERR_CONTROLUNAVAIL;
    if (pre == 2u) return DSERR_INVALIDCALL;
    return DSERR_INVALIDPARAM;
  }
  if (dwEffectsCount == 0u) {
    bool hadCustomDmo = false;
    for (DxcaFxNode* n : fxChain_) {
      if (n && n->isCustomDmo()) {
        hadCustomDmo = true;
        break;
      }
    }
    clearFxChain();
    // Restore original unprocessed PCM when removing a custom DMO from a static buffer.
    if (hadCustomDmo && slab_ && !slab_->pcmBytes.empty()) {
      const uint32_t totalBytes = static_cast<uint32_t>(slab_->pcmBytes.size());
      uint32_t poolOff = 0u;
      if (totalBytes <= kMaxInlinePoolUpload &&
          stagePoolSlice(slab_->pcmBytes.data(), totalBytes, &poolOff)) {
        DxcaCmdBufferDataPayload bp{
            slab_->bufferId, slab_->dxcaFormat, slab_->fmt.Format.nSamplesPerSec,
            poolOff,         totalBytes,        0u};
        winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp), 1, nullptr);
      } else {
        winedxca_upload_buffer_sync(slab_->bufferId, slab_->dxcaFormat,
                                    slab_->fmt.Format.nSamplesPerSec, slab_->pcmBytes.data(),
                                    totalBytes);
      }
      slab_->uploadedOnce = true;
    }
    bufLock.unlock();
    pushVoiceParams();
    return DS_OK;
  }

  bool anyBadParam = false;
  bool anyUnknown = false;
  std::vector<DxcaFxNode*> created;
  created.reserve(dwEffectsCount);
  for (DWORD i = 0u; i < dwEffectsCount; ++i) {
    const uint32_t clsPre = dxca::dsound::classifyDsEffectDesc(
        pDSFXDesc[i].dwSize, static_cast<uint32_t>(sizeof(DSEFFECTDESC)), pDSFXDesc[i].dwFlags,
        static_cast<uint32_t>(pDSFXDesc[i].dwReserved1),
        static_cast<uint32_t>(pDSFXDesc[i].dwReserved2), true);
    if (clsPre != 0u) {
      if (pdwResultCodes) pdwResultCodes[i] = DSFXR_FAILED;
      anyBadParam = true;
      continue;
    }
    DxcaFxNode* node =
        createDsfxNode(pDSFXDesc[i].guidDSFXClass, this, 0u, slab_ ? &slab_->fmt.Format : nullptr);
    const uint32_t clsFinal = dxca::dsound::classifyDsEffectDesc(
        pDSFXDesc[i].dwSize, static_cast<uint32_t>(sizeof(DSEFFECTDESC)), pDSFXDesc[i].dwFlags,
        static_cast<uint32_t>(pDSFXDesc[i].dwReserved1),
        static_cast<uint32_t>(pDSFXDesc[i].dwReserved2), node != nullptr);
    if (clsFinal != 0u || !node) {
      if (node) {
        node->detachOwner();
        node->ReleaseFx();
      }
      if (pdwResultCodes) pdwResultCodes[i] = (clsFinal == 2u) ? DSFXR_UNKNOWN : DSFXR_FAILED;
      anyUnknown = true;
      continue;
    }
    created.push_back(node);
    if (pdwResultCodes) {
      pdwResultCodes[i] = DSFXR_LOCSOFTWARE;
    }
  }
  if (anyBadParam || anyUnknown) {
    for (DxcaFxNode* n : created) {
      n->detachOwner();
      n->ReleaseFx();
    }
    return anyBadParam ? DSERR_INVALIDPARAM : DSERR_OBJECTNOTFOUND;
  }
  bool prevHadCustomDmo = false;
  for (DxcaFxNode* n : fxChain_) {
    if (n && n->isCustomDmo()) {
      prevHadCustomDmo = true;
      break;
    }
  }
  clearFxChain();
  bool hasCustomDmo = false;
  for (size_t idx = 0u; idx < created.size(); ++idx) {
    DxcaFxNode* n = created[idx];
    if (n->isCustomDmo()) {
      n->setAuxSlot(0u);
      hasCustomDmo = true;
      continue;
    }
    const uint32_t slot = gState.allocFxSlot();
    n->setAuxSlot(slot);
    if (slot != 0u) {
      n->pushToUnix();
    }
  }
  fxChain_ = std::move(created);
  // Apply custom DMOs to a clean copy of slab_->pcmBytes, or restore clean PCM when replacing
  // a custom DMO chain with standard Unix FX.
  if ((hasCustomDmo || prevHadCustomDmo) && slab_ && !slab_->pcmBytes.empty()) {
    std::vector<uint8_t> processed = slab_->pcmBytes;
    const uint32_t totalBytes = static_cast<uint32_t>(processed.size());
    if (hasCustomDmo) {
      for (DxcaFxNode* n : fxChain_) {
        if (n && n->isCustomDmo()) {
          n->processInPlace(processed.data(), totalBytes, 0u);
        }
      }
    }
    uint32_t poolOff = 0u;
    if (totalBytes <= kMaxInlinePoolUpload &&
        stagePoolSlice(processed.data(), totalBytes, &poolOff)) {
      DxcaCmdBufferDataPayload bp{
          slab_->bufferId, slab_->dxcaFormat, slab_->fmt.Format.nSamplesPerSec,
          poolOff,         totalBytes,        0u};
      winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &bp, sizeof(bp), 1, nullptr);
    } else {
      winedxca_upload_buffer_sync(slab_->bufferId, slab_->dxcaFormat,
                                  slab_->fmt.Format.nSamplesPerSec, processed.data(), totalBytes);
    }
    slab_->uploadedOnce = true;
  }
  bufLock.unlock();
  pushVoiceParams();
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::AcquireResources(DWORD dwFlags, DWORD dwEffectsCount,
                                                       LPDWORD pdwResultCodes) {
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  const uint32_t verdict = dxca::dsound::validateAcquireResources(
      isPrimary_, (flags_ & DSBCAPS_CTRLFX) != 0u, (flags_ & DSBCAPS_LOCDEFER) != 0u, dwFlags,
      dwEffectsCount, static_cast<uint32_t>(fxChain_.size()), pdwResultCodes != nullptr);
  if (verdict != 0u) {
    if (verdict == 1u) return DSERR_CONTROLUNAVAIL;
    if (verdict == 2u) return DSERR_INVALIDCALL;
    return DSERR_INVALIDPARAM;
  }
  for (DWORD i = 0u; i < dwEffectsCount; ++i) {
    pdwResultCodes[i] = fxChain_[i] ? DSFXR_LOCSOFTWARE : DSFXR_UNALLOCATED;
  }
  return DS_OK;
}

HRESULT WINAPI DxcaDirectSoundBuffer::GetObjectInPath(REFGUID rguidObject, DWORD dwIndex,
                                                      REFGUID rguidInterface, LPVOID* ppObject) {
  if (!ppObject) {
    return DSERR_INVALIDPARAM;
  }
  *ppObject = nullptr;
  if (isPrimary_ || (flags_ & DSBCAPS_CTRLFX) == 0u) {
    return DSERR_CONTROLUNAVAIL;
  }
  dxca::protocol::ScopedHierarchicalCs bufLock(&cs_, dxca::protocol::LockLevel::Voice);
  DWORD matchIdx = 0u;
  const bool anyObj = IsEqualGUID(rguidObject, GUID_All_Objects);
  for (DxcaFxNode* node : fxChain_) {
    if (!node) continue;
    if (anyObj || IsEqualGUID(node->clsid(), rguidObject)) {
      if (matchIdx == dwIndex) {
        return node->QueryFxInterface(rguidInterface, ppObject);
      }
      ++matchIdx;
    }
  }
  return DSERR_OBJECTNOTFOUND;
}

}  // namespace dxca::dsound::detail
