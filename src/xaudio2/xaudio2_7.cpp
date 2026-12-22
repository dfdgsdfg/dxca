// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-XA2-1.1, F-XA2-1.2, F-XA2-1.3 | lean: DxcaCore.VoiceAndSwitch, DxcaCore.GraphAndHrir, DxcaCore.PoolAndQueue, DxcaCore.IdSpace | tla: XAudio2VoiceGraph.tla, Xa2OperationSet.tla
#include <windows.h>
#include <mmreg.h>
#include <objbase.h>
#include <olectl.h>
#include <unknwn.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "protocol/com_lifecycle.hpp"
#include "xaudio2_engine.hpp"

#ifndef DXCA_XAUDIO2_MINOR_VER
#define DXCA_XAUDIO2_MINOR_VER 7
#endif

// Clean-room XAudio2 2.7 COM interface surface matching XAUDIO2_VER == 7 contract.
#pragma pack(push, 1)

struct XAUDIO27_DEVICE_DETAILS {
  WCHAR DeviceID[256];
  WCHAR DisplayName[256];
  UINT32 Role;
  WAVEFORMATEXTENSIBLE OutputFormat;
};

struct XAUDIO27_VOICE_DETAILS {
  UINT32 CreationFlags;
  UINT32 InputChannels;
  UINT32 InputSampleRate;
};

#if DXCA_XAUDIO2_MINOR_VER >= 4
struct XAUDIO27_SEND_DESCRIPTOR {
  UINT32 Flags;
  struct IXAudio2Voice_27* pOutputVoice;
};

struct XAUDIO27_VOICE_SENDS {
  UINT32 SendCount;
  XAUDIO27_SEND_DESCRIPTOR* pSends;
};
#else
struct XAUDIO27_VOICE_SENDS {
  UINT32 OutputCount;
  struct IXAudio2Voice_27** pOutputVoices;
};
#endif

struct XAUDIO27_EFFECT_DESCRIPTOR {
  IUnknown* pEffect;
  BOOL InitialState;
  UINT32 OutputChannels;
};

struct XAUDIO27_EFFECT_CHAIN {
  UINT32 EffectCount;
  XAUDIO27_EFFECT_DESCRIPTOR* pEffectDescriptors;
};

struct XAUDIO27_FILTER_PARAMETERS {
  UINT32 Type;
  float Frequency;
  float OneOverQ;
};

struct XAUDIO27_BUFFER {
  UINT32 Flags;
  UINT32 AudioBytes;
  const BYTE* pAudioData;
  UINT32 PlayBegin;
  UINT32 PlayLength;
  UINT32 LoopBegin;
  UINT32 LoopLength;
  UINT32 LoopCount;
  void* pContext;
};

struct XAUDIO27_BUFFER_WMA {
  const UINT32* pDecodedPacketCumulativeBytes;
  UINT32 PacketCount;
};

struct XAUDIO27_VOICE_STATE {
  void* pCurrentBufferContext;
  UINT32 BuffersQueued;
  UINT64 SamplesPlayed;
};

struct XAUDIO27_PERFORMANCE_DATA {
  UINT64 AudioCyclesSinceLastQuery;
  UINT64 TotalCyclesSinceLastQuery;
  UINT32 MinimumCyclesPerQuantum;
  UINT32 MaximumCyclesPerQuantum;
  UINT32 MemoryUsageInBytes;
  UINT32 CurrentLatencyInSamples;
  UINT32 GlitchesSinceEngineStarted;
  UINT32 ActiveSourceVoiceCount;
  UINT32 TotalSourceVoiceCount;
  UINT32 ActiveSubmixVoiceCount;
#if DXCA_XAUDIO2_MINOR_VER >= 3
  UINT32 ActiveResamplerCount;
  UINT32 ActiveMatrixMixCount;
#else
  UINT32 TotalSubmixVoiceCount;
#endif
  UINT32 ActiveXmaSourceVoices;
  UINT32 ActiveXmaStreams;
};

struct XAUDIO27_DEBUG_CONFIGURATION {
  UINT32 TraceMask;
  UINT32 BreakMask;
  BOOL LogThreadID;
  BOOL LogFileline;
  BOOL LogFunctionName;
  BOOL LogTiming;
};

struct IXAudio2EngineCallback_27 {
  virtual void STDMETHODCALLTYPE OnProcessingPassStart() = 0;
  virtual void STDMETHODCALLTYPE OnProcessingPassEnd() = 0;
  virtual void STDMETHODCALLTYPE OnCriticalError(HRESULT Error) = 0;
};

struct IXAudio2VoiceCallback_27 {
#if DXCA_XAUDIO2_MINOR_VER == 0
  virtual void STDMETHODCALLTYPE OnVoiceProcessingPassStart() = 0;
#else
  virtual void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32 BytesRequired) = 0;
#endif
  virtual void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() = 0;
  virtual void STDMETHODCALLTYPE OnStreamEnd() = 0;
  virtual void STDMETHODCALLTYPE OnBufferStart(void* pBufferContext) = 0;
  virtual void STDMETHODCALLTYPE OnBufferEnd(void* pBufferContext) = 0;
  virtual void STDMETHODCALLTYPE OnLoopEnd(void* pBufferContext) = 0;
  virtual void STDMETHODCALLTYPE OnVoiceError(void* pBufferContext, HRESULT Error) = 0;
};

struct IXAudio2Voice_27 {
  virtual void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO27_VOICE_DETAILS* pVoiceDetails) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO27_VOICE_SENDS* pSendList) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO27_EFFECT_CHAIN* pEffectChain) = 0;
  virtual HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) = 0;
  virtual HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetEffectParameters(UINT32 EffectIndex, const void* pParameters,
                                                        UINT32 ParametersByteSize,
                                                        UINT32 OperationSet) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetEffectParameters(UINT32 EffectIndex, void* pParameters,
                                                        UINT32 ParametersByteSize) = 0;
  virtual HRESULT STDMETHODCALLTYPE
  SetFilterParameters(const XAUDIO27_FILTER_PARAMETERS* pParameters, UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetFilterParameters(XAUDIO27_FILTER_PARAMETERS* pParameters) = 0;
#if DXCA_XAUDIO2_MINOR_VER >= 4
  virtual HRESULT STDMETHODCALLTYPE
  SetOutputFilterParameters(IXAudio2Voice_27* pDestinationVoice,
                            const XAUDIO27_FILTER_PARAMETERS* pParameters, UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetOutputFilterParameters(
      IXAudio2Voice_27* pDestinationVoice, XAUDIO27_FILTER_PARAMETERS* pParameters) = 0;
#endif
  virtual HRESULT STDMETHODCALLTYPE SetVolume(float Volume, UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetVolume(float* pVolume) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 Channels, const float* pVolumes,
                                                      UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetChannelVolumes(UINT32 Channels, float* pVolumes) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXAudio2Voice_27* pDestinationVoice,
                                                    UINT32 SourceChannels,
                                                    UINT32 DestinationChannels,
                                                    const float* pLevelMatrix,
                                                    UINT32 OperationSet) = 0;
#if DXCA_XAUDIO2_MINOR_VER == 0
  virtual HRESULT STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice_27* pDestinationVoice,
                                                    UINT32 SourceChannels,
                                                    UINT32 DestinationChannels,
                                                    float* pLevelMatrix) = 0;
#else
  virtual void STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice_27* pDestinationVoice,
                                                 UINT32 SourceChannels, UINT32 DestinationChannels,
                                                 float* pLevelMatrix) = 0;
#endif
  virtual void STDMETHODCALLTYPE DestroyVoice() = 0;
};

struct IXAudio2SourceVoice_27 : public IXAudio2Voice_27 {
  virtual HRESULT STDMETHODCALLTYPE Start(UINT32 Flags, UINT32 OperationSet) = 0;
  virtual HRESULT STDMETHODCALLTYPE Stop(UINT32 Flags, UINT32 OperationSet) = 0;
  virtual HRESULT STDMETHODCALLTYPE SubmitSourceBuffer(const XAUDIO27_BUFFER* pBuffer,
                                                       const void* pBufferWMA) = 0;
  virtual HRESULT STDMETHODCALLTYPE FlushSourceBuffers() = 0;
  virtual HRESULT STDMETHODCALLTYPE Discontinuity() = 0;
  virtual HRESULT STDMETHODCALLTYPE ExitLoop(UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetState(XAUDIO27_VOICE_STATE* pVoiceState) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetFrequencyRatio(float Ratio, UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetFrequencyRatio(float* pRatio) = 0;
#if DXCA_XAUDIO2_MINOR_VER >= 4
  virtual HRESULT STDMETHODCALLTYPE SetSourceSampleRate(UINT32 NewSourceSampleRate) = 0;
#endif
};

struct IXAudio2SubmixVoice_27 : public IXAudio2Voice_27 {};

struct IXAudio2MasteringVoice_27 : public IXAudio2Voice_27 {};

struct IXAudio2_27 : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetDeviceCount(UINT32* pCount) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDeviceDetails(UINT32 Index,
                                                     XAUDIO27_DEVICE_DETAILS* pDeviceDetails) = 0;
  virtual HRESULT STDMETHODCALLTYPE Initialize(UINT32 Flags, UINT32 XAudio2Processor) = 0;
  virtual HRESULT STDMETHODCALLTYPE RegisterForCallbacks(IXAudio2EngineCallback_27* pCallback) = 0;
  virtual void STDMETHODCALLTYPE UnregisterForCallbacks(IXAudio2EngineCallback_27* pCallback) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateSourceVoice(
      IXAudio2SourceVoice_27** ppSourceVoice, const WAVEFORMATEX* pSourceFormat, UINT32 Flags,
      float MaxFrequencyRatio, IXAudio2VoiceCallback_27* pCallback,
      const XAUDIO27_VOICE_SENDS* pSendList, const XAUDIO27_EFFECT_CHAIN* pEffectChain) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateSubmixVoice(
      IXAudio2SubmixVoice_27** ppSubmixVoice, UINT32 InputChannels, UINT32 InputSampleRate,
      UINT32 Flags, UINT32 ProcessingStage, const XAUDIO27_VOICE_SENDS* pSendList,
      const XAUDIO27_EFFECT_CHAIN* pEffectChain) = 0;
  virtual HRESULT STDMETHODCALLTYPE CreateMasteringVoice(
      IXAudio2MasteringVoice_27** ppMasteringVoice, UINT32 InputChannels, UINT32 InputSampleRate,
      UINT32 Flags, UINT32 DeviceIndex, const XAUDIO27_EFFECT_CHAIN* pEffectChain) = 0;
  virtual HRESULT STDMETHODCALLTYPE StartEngine() = 0;
  virtual void STDMETHODCALLTYPE StopEngine() = 0;
  virtual HRESULT STDMETHODCALLTYPE CommitChanges(UINT32 OperationSet) = 0;
  virtual void STDMETHODCALLTYPE GetPerformanceData(XAUDIO27_PERFORMANCE_DATA* pPerfData) = 0;
  virtual void STDMETHODCALLTYPE SetDebugConfiguration(
      const XAUDIO27_DEBUG_CONFIGURATION* pDebugConfiguration, void* pReserved) = 0;
};

#pragma pack(pop)

namespace {

using namespace dxca::xaudio2;

HINSTANCE gModule = nullptr;
std::atomic<LONG> gModuleObjects{0};

class ComVoiceRegistry27 {
public:
  void add(const void* comPtr, VoiceCore* core) {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    entries_.emplace_back(comPtr, core);
  }
  void remove(const void* comPtr) {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [comPtr](const auto& p) { return p.first == comPtr; }),
                   entries_.end());
  }
  VoiceCore* find(const void* comPtr) const {
    if (!comPtr) return nullptr;
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    for (const auto& p : entries_) {
      if (p.first == comPtr) return p.second;
    }
    return nullptr;
  }

private:
  mutable std::mutex mu_;
  std::vector<std::pair<const void*, VoiceCore*>> entries_;
};

ComVoiceRegistry27& voiceRegistry27() {
  static ComVoiceRegistry27 reg;
  return reg;
}

bool sendsDescriptorValid27(const XAUDIO27_VOICE_SENDS* sends) {
  if (!sends) return true;
#if DXCA_XAUDIO2_MINOR_VER >= 4
  return sends->SendCount == 0u || sends->pSends != nullptr;
#else
  return sends->OutputCount == 0u || sends->pOutputVoices != nullptr;
#endif
}

std::vector<XaVoiceSendTarget> translateSends27(const XAUDIO27_VOICE_SENDS* sends) {
  std::vector<XaVoiceSendTarget> out;
#if DXCA_XAUDIO2_MINOR_VER >= 4
  if (!sends || !sends->pSends) return out;
  for (UINT32 i = 0u; i < sends->SendCount; ++i) {
    out.push_back({sends->pSends[i].Flags, voiceRegistry27().find(sends->pSends[i].pOutputVoice)});
  }
#else
  if (!sends || !sends->pOutputVoices) return out;
  for (UINT32 i = 0u; i < sends->OutputCount; ++i) {
    out.push_back({0u, voiceRegistry27().find(sends->pOutputVoices[i])});
  }
#endif
  return out;
}

void applyChain27(VoiceCore& core, const XAUDIO27_EFFECT_CHAIN* chain) {
  if (!chain || chain->EffectCount == 0u) {
    core.setEffectChain(0u, nullptr, nullptr, nullptr);
    return;
  }
  if (!chain->pEffectDescriptors) return;
  std::vector<IUnknown*> effects(chain->EffectCount);
  std::vector<BOOL> states(chain->EffectCount);
  std::vector<uint32_t> outChs(chain->EffectCount);
  for (UINT32 i = 0u; i < chain->EffectCount; ++i) {
    effects[i] = chain->pEffectDescriptors[i].pEffect;
    states[i] = chain->pEffectDescriptors[i].InitialState;
    outChs[i] = chain->pEffectDescriptors[i].OutputChannels;
  }
  core.setEffectChain(chain->EffectCount, effects.data(), states.data(), outChs.data());
}

class VoiceCallbackBridge27 final : public SourceVoiceCore::CallbackSink {
public:
  explicit VoiceCallbackBridge27(IXAudio2VoiceCallback_27* cb) : cb_(cb) {}
  void onVoiceProcessingPassStart(uint32_t bytesRequired) override {
#if DXCA_XAUDIO2_MINOR_VER == 0
    (void)bytesRequired;
    if (cb_) cb_->OnVoiceProcessingPassStart();
#else
    if (cb_) cb_->OnVoiceProcessingPassStart(bytesRequired);
#endif
  }
  void onVoiceProcessingPassEnd() override {
    if (cb_) cb_->OnVoiceProcessingPassEnd();
  }
  void onStreamEnd() override {
    if (cb_) cb_->OnStreamEnd();
  }
  void onBufferStart(void* context) override {
    if (cb_) cb_->OnBufferStart(context);
  }
  void onBufferEnd(void* context) override {
    if (cb_) cb_->OnBufferEnd(context);
  }
  void onLoopEnd(void* context) override {
    if (cb_) cb_->OnLoopEnd(context);
  }
  void onVoiceError(void* context, HRESULT error) override {
    if (cb_) cb_->OnVoiceError(context, error);
  }

private:
  IXAudio2VoiceCallback_27* cb_;
};

class EngineCallbackBridge27 final : public EngineCore::EngineCallbackSink {
public:
  explicit EngineCallbackBridge27(IXAudio2EngineCallback_27* cb) : cb_(cb) {}
  IXAudio2EngineCallback_27* raw() const { return cb_; }
  void onProcessingPassStart() override {
    if (cb_) cb_->OnProcessingPassStart();
  }
  void onProcessingPassEnd() override {
    if (cb_) cb_->OnProcessingPassEnd();
  }
  void onCriticalError(HRESULT error) override {
    if (cb_) cb_->OnCriticalError(error);
  }

private:
  IXAudio2EngineCallback_27* cb_;
};

class Xa7SourceVoice final : public IXAudio2SourceVoice_27 {
public:
  Xa7SourceVoice(std::shared_ptr<EngineCore> engine, const WAVEFORMATEX& wfx, UINT32 flags,
                 float maxFreqRatio, IXAudio2VoiceCallback_27* cb,
                 const XAUDIO27_VOICE_SENDS* sendList, const XAUDIO27_EFFECT_CHAIN* effectChain)
      : engine_(std::move(engine)),
        cbBridge_(cb),
        core_(*engine_, wfx, flags, maxFreqRatio, cb ? &cbBridge_ : nullptr) {
    voiceRegistry27().add(static_cast<IXAudio2Voice_27*>(this), &core_);
    if (sendList) {
      if (!sendsDescriptorValid27(sendList)) {
        initHr_ = E_INVALIDARG;
      } else {
        initHr_ = core_.setSends(translateSends27(sendList), false);
      }
    }
    if (SUCCEEDED(initHr_) && effectChain) {
      if (effectChain->EffectCount > 0u && !effectChain->pEffectDescriptors) {
        initHr_ = E_INVALIDARG;
      } else {
        applyChain27(core_, effectChain);
      }
    }
  }

  bool isValid() const { return core_.isValid() && SUCCEEDED(initHr_); }
  HRESULT initHr() const { return initHr_; }

  void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO27_VOICE_DETAILS* d) override {
    if (!d) return;
    d->CreationFlags = core_.creationFlags();
    d->InputChannels = core_.inputChannels();
    d->InputSampleRate = core_.inputSampleRate();
  }
  HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO27_VOICE_SENDS* s) override {
    if (!s) return core_.setSends({}, true);
    if (!sendsDescriptorValid27(s)) return E_INVALIDARG;
    return core_.setSends(translateSends27(s), false);
  }
  HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO27_EFFECT_CHAIN* c) override {
    if (c && c->EffectCount > 0u && !c->pEffectDescriptors) return E_INVALIDARG;
    applyChain27(core_, c);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 idx, UINT32 opSet) override {
    return core_.enableEffect(idx, true, opSet);
  }
  HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 idx, UINT32 opSet) override {
    return core_.enableEffect(idx, false, opSet);
  }
  void STDMETHODCALLTYPE GetEffectState(UINT32 idx, BOOL* en) override {
    if (en) *en = core_.getEffectState(idx) ? TRUE : FALSE;
  }
  HRESULT STDMETHODCALLTYPE SetEffectParameters(UINT32 idx, const void* p, UINT32 sz,
                                                UINT32 opSet) override {
    return core_.setEffectParameters(idx, p, sz, opSet);
  }
  HRESULT STDMETHODCALLTYPE GetEffectParameters(UINT32 idx, void* p, UINT32 sz) override {
    return core_.getEffectParameters(idx, p, sz);
  }
  HRESULT STDMETHODCALLTYPE SetFilterParameters(const XAUDIO27_FILTER_PARAMETERS* p,
                                                UINT32 opSet) override {
    if (!p) return E_INVALIDARG;
    core_.setFilter(p->Type, p->Frequency, p->OneOverQ, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetFilterParameters(XAUDIO27_FILTER_PARAMETERS* p) override {
    if (!p) return;
    const XaFilterState f = core_.getFilter();
    p->Type = f.type;
    p->Frequency = f.frequency;
    p->OneOverQ = f.oneOverQ;
  }
#if DXCA_XAUDIO2_MINOR_VER >= 4
  HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(IXAudio2Voice_27* dst,
                                                      const XAUDIO27_FILTER_PARAMETERS* p,
                                                      UINT32 opSet) override {
    if (!p) return E_INVALIDARG;
    core_.setOutputFilter(dst ? voiceRegistry27().find(dst) : nullptr, p->Type, p->Frequency,
                          p->OneOverQ, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetOutputFilterParameters(IXAudio2Voice_27* dst,
                                                   XAUDIO27_FILTER_PARAMETERS* p) override {
    if (!p) return;
    const XaFilterState f = core_.getOutputFilter(dst ? voiceRegistry27().find(dst) : nullptr);
    p->Type = f.type;
    p->Frequency = f.frequency;
    p->OneOverQ = f.oneOverQ;
  }
#endif
  HRESULT STDMETHODCALLTYPE SetVolume(float v, UINT32 opSet) override {
    core_.setVolume(v, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetVolume(float* v) override {
    if (v) *v = core_.getVolume();
  }
  HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 ch, const float* v, UINT32 opSet) override {
    if (!dxca::generated::xa2_guards::validateXa2ChannelVolumes(v != nullptr, ch,
                                                                core_.inputChannels())) {
      return E_INVALIDARG;
    }
    core_.setChannelVolumes(ch, v, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetChannelVolumes(UINT32 ch, float* v) override {
    core_.getChannelVolumes(ch, v);
  }
  HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXAudio2Voice_27* dst, UINT32 sc, UINT32 dc,
                                            const float* m, UINT32 opSet) override {
    if (!dxca::generated::xa2_guards::validateXa2OutputMatrix(m != nullptr, sc, dc)) {
      return E_INVALIDARG;
    }
    core_.setOutputMatrix(dst ? voiceRegistry27().find(dst) : nullptr, sc, dc, m, opSet);
    return S_OK;
  }
#if DXCA_XAUDIO2_MINOR_VER == 0
  HRESULT STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice_27* dst, UINT32 sc, UINT32 dc,
                                            float* m) override {
    core_.getOutputMatrix(dst ? voiceRegistry27().find(dst) : nullptr, sc, dc, m);
    return S_OK;
  }
#else
  void STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice_27* dst, UINT32 sc, UINT32 dc,
                                         float* m) override {
    core_.getOutputMatrix(dst ? voiceRegistry27().find(dst) : nullptr, sc, dc, m);
  }
#endif
  void STDMETHODCALLTYPE DestroyVoice() override {
    voiceRegistry27().remove(static_cast<IXAudio2Voice_27*>(this));
    delete this;
  }

  HRESULT STDMETHODCALLTYPE Start(UINT32, UINT32 opSet) override { return core_.start(opSet); }
  HRESULT STDMETHODCALLTYPE Stop(UINT32 flags, UINT32 opSet) override {
    return core_.stop(flags, opSet);
  }
  HRESULT STDMETHODCALLTYPE SubmitSourceBuffer(const XAUDIO27_BUFFER* b,
                                               const void* pBufferWMA) override {
    if (!b) return E_INVALIDARG;
    XwmaBufferMeta wmaMeta{};
    const XwmaBufferMeta* wmaPtr = nullptr;
    if (pBufferWMA) {
      const auto* rawWma = static_cast<const XAUDIO27_BUFFER_WMA*>(pBufferWMA);
      wmaMeta.decodedPacketCumulativeBytes = rawWma->pDecodedPacketCumulativeBytes;
      wmaMeta.packetCount = rawWma->PacketCount;
      wmaPtr = &wmaMeta;
    }
    return core_.submitBuffer(b->Flags, b->AudioBytes, b->pAudioData, b->PlayBegin, b->PlayLength,
                              b->LoopBegin, b->LoopLength, b->LoopCount, b->pContext, wmaPtr);
  }
  HRESULT STDMETHODCALLTYPE FlushSourceBuffers() override { return core_.flushBuffers(); }
  HRESULT STDMETHODCALLTYPE Discontinuity() override { return core_.discontinuity(); }
  HRESULT STDMETHODCALLTYPE ExitLoop(UINT32 opSet) override { return core_.exitLoop(opSet); }
  void STDMETHODCALLTYPE GetState(XAUDIO27_VOICE_STATE* s) override {
    if (!s) return;
    core_.getStateZeroSyscall(0u, &s->pCurrentBufferContext, &s->BuffersQueued, &s->SamplesPlayed);
  }
  HRESULT STDMETHODCALLTYPE SetFrequencyRatio(float r, UINT32 opSet) override {
    return core_.setFrequencyRatio(r, opSet);
  }
  void STDMETHODCALLTYPE GetFrequencyRatio(float* r) override {
    if (r) *r = core_.getFrequencyRatio();
  }
#if DXCA_XAUDIO2_MINOR_VER >= 4
  HRESULT STDMETHODCALLTYPE SetSourceSampleRate(UINT32 rate) override {
    return core_.setSourceSampleRate(rate);
  }
#endif

private:
  std::shared_ptr<EngineCore> engine_;
  VoiceCallbackBridge27 cbBridge_;
  SourceVoiceCore core_;
  HRESULT initHr_ = S_OK;
};

class Xa7SubmixVoice final : public IXAudio2SubmixVoice_27 {
public:
  Xa7SubmixVoice(std::shared_ptr<EngineCore> engine, UINT32 ch, UINT32 rate, UINT32 flags,
                 UINT32 processingStage, const XAUDIO27_VOICE_SENDS* sends,
                 const XAUDIO27_EFFECT_CHAIN* chain)
      : engine_(std::move(engine)),
        core_(*engine_, VoiceCore::Kind::Submix, ch, rate, flags, processingStage) {
    engine_->registerVoice(&core_);
    voiceRegistry27().add(static_cast<IXAudio2Voice_27*>(this), &core_);
    if (sends) {
      if (!sendsDescriptorValid27(sends)) {
        initHr_ = E_INVALIDARG;
      } else {
        initHr_ = core_.setSends(translateSends27(sends), false);
      }
    }
    if (SUCCEEDED(initHr_) && chain) {
      if (chain->EffectCount > 0u && !chain->pEffectDescriptors) {
        initHr_ = E_INVALIDARG;
      } else {
        applyChain27(core_, chain);
      }
    }
  }
  HRESULT initHr() const { return initHr_; }

  void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO27_VOICE_DETAILS* d) override {
    if (!d) return;
    d->CreationFlags = core_.creationFlags();
    d->InputChannels = core_.inputChannels();
    d->InputSampleRate = core_.inputSampleRate();
  }
  HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO27_VOICE_SENDS* s) override {
    if (!s) return core_.setSends({}, true);
    if (!sendsDescriptorValid27(s)) return E_INVALIDARG;
    return core_.setSends(translateSends27(s), false);
  }
  HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO27_EFFECT_CHAIN* c) override {
    if (c && c->EffectCount > 0u && !c->pEffectDescriptors) return E_INVALIDARG;
    applyChain27(core_, c);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 idx, UINT32 opSet) override {
    return core_.enableEffect(idx, true, opSet);
  }
  HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 idx, UINT32 opSet) override {
    return core_.enableEffect(idx, false, opSet);
  }
  void STDMETHODCALLTYPE GetEffectState(UINT32 idx, BOOL* en) override {
    if (en) *en = core_.getEffectState(idx) ? TRUE : FALSE;
  }
  HRESULT STDMETHODCALLTYPE SetEffectParameters(UINT32 idx, const void* p, UINT32 sz,
                                                UINT32 opSet) override {
    return core_.setEffectParameters(idx, p, sz, opSet);
  }
  HRESULT STDMETHODCALLTYPE GetEffectParameters(UINT32 idx, void* p, UINT32 sz) override {
    return core_.getEffectParameters(idx, p, sz);
  }
  HRESULT STDMETHODCALLTYPE SetFilterParameters(const XAUDIO27_FILTER_PARAMETERS* p,
                                                UINT32 opSet) override {
    if (!p) return E_INVALIDARG;
    core_.setFilter(p->Type, p->Frequency, p->OneOverQ, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetFilterParameters(XAUDIO27_FILTER_PARAMETERS* p) override {
    if (!p) return;
    const XaFilterState f = core_.getFilter();
    p->Type = f.type;
    p->Frequency = f.frequency;
    p->OneOverQ = f.oneOverQ;
  }
#if DXCA_XAUDIO2_MINOR_VER >= 4
  HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(IXAudio2Voice_27* dst,
                                                      const XAUDIO27_FILTER_PARAMETERS* p,
                                                      UINT32 opSet) override {
    if (!p) return E_INVALIDARG;
    core_.setOutputFilter(dst ? voiceRegistry27().find(dst) : nullptr, p->Type, p->Frequency,
                          p->OneOverQ, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetOutputFilterParameters(IXAudio2Voice_27* dst,
                                                   XAUDIO27_FILTER_PARAMETERS* p) override {
    if (!p) return;
    const XaFilterState f = core_.getOutputFilter(dst ? voiceRegistry27().find(dst) : nullptr);
    p->Type = f.type;
    p->Frequency = f.frequency;
    p->OneOverQ = f.oneOverQ;
  }
#endif
  HRESULT STDMETHODCALLTYPE SetVolume(float v, UINT32 opSet) override {
    core_.setVolume(v, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetVolume(float* v) override {
    if (v) *v = core_.getVolume();
  }
  HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 ch, const float* v, UINT32 opSet) override {
    if (!dxca::generated::xa2_guards::validateXa2ChannelVolumes(v != nullptr, ch,
                                                                core_.inputChannels())) {
      return E_INVALIDARG;
    }
    core_.setChannelVolumes(ch, v, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetChannelVolumes(UINT32 ch, float* v) override {
    core_.getChannelVolumes(ch, v);
  }
  HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXAudio2Voice_27* dst, UINT32 sc, UINT32 dc,
                                            const float* m, UINT32 opSet) override {
    if (!dxca::generated::xa2_guards::validateXa2OutputMatrix(m != nullptr, sc, dc)) {
      return E_INVALIDARG;
    }
    core_.setOutputMatrix(dst ? voiceRegistry27().find(dst) : nullptr, sc, dc, m, opSet);
    return S_OK;
  }
#if DXCA_XAUDIO2_MINOR_VER == 0
  HRESULT STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice_27* dst, UINT32 sc, UINT32 dc,
                                            float* m) override {
    core_.getOutputMatrix(dst ? voiceRegistry27().find(dst) : nullptr, sc, dc, m);
    return S_OK;
  }
#else
  void STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice_27* dst, UINT32 sc, UINT32 dc,
                                         float* m) override {
    core_.getOutputMatrix(dst ? voiceRegistry27().find(dst) : nullptr, sc, dc, m);
  }
#endif
  void STDMETHODCALLTYPE DestroyVoice() override {
    voiceRegistry27().remove(static_cast<IXAudio2Voice_27*>(this));
    delete this;
  }

private:
  std::shared_ptr<EngineCore> engine_;
  VoiceCore core_;
  HRESULT initHr_ = S_OK;
};

class Xa7MasteringVoice final : public IXAudio2MasteringVoice_27 {
public:
  Xa7MasteringVoice(std::shared_ptr<EngineCore> engine, UINT32 ch, UINT32 rate, UINT32 flags,
                    const XAUDIO27_EFFECT_CHAIN* chain)
      : engine_(std::move(engine)), core_(*engine_, VoiceCore::Kind::Mastering, ch, rate, flags) {
    engine_->registerVoice(&core_);
    engine_->registerMasteringVoice(&core_, ch, rate);
    voiceRegistry27().add(static_cast<IXAudio2Voice_27*>(this), &core_);
    if (chain) applyChain27(core_, chain);
  }

  void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO27_VOICE_DETAILS* d) override {
    if (!d) return;
    d->CreationFlags = core_.creationFlags();
    d->InputChannels = core_.inputChannels();
    d->InputSampleRate = core_.inputSampleRate();
  }
  HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO27_VOICE_SENDS*) override {
    return kXaErrInvalidCall;
  }
  HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO27_EFFECT_CHAIN* c) override {
    if (c && c->EffectCount > 0u && !c->pEffectDescriptors) return E_INVALIDARG;
    applyChain27(core_, c);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 idx, UINT32 opSet) override {
    return core_.enableEffect(idx, true, opSet);
  }
  HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 idx, UINT32 opSet) override {
    return core_.enableEffect(idx, false, opSet);
  }
  void STDMETHODCALLTYPE GetEffectState(UINT32 idx, BOOL* en) override {
    if (en) *en = core_.getEffectState(idx) ? TRUE : FALSE;
  }
  HRESULT STDMETHODCALLTYPE SetEffectParameters(UINT32 idx, const void* p, UINT32 sz,
                                                UINT32 opSet) override {
    return core_.setEffectParameters(idx, p, sz, opSet);
  }
  HRESULT STDMETHODCALLTYPE GetEffectParameters(UINT32 idx, void* p, UINT32 sz) override {
    return core_.getEffectParameters(idx, p, sz);
  }
  HRESULT STDMETHODCALLTYPE SetFilterParameters(const XAUDIO27_FILTER_PARAMETERS* p,
                                                UINT32 opSet) override {
    if (!p) return E_INVALIDARG;
    core_.setFilter(p->Type, p->Frequency, p->OneOverQ, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetFilterParameters(XAUDIO27_FILTER_PARAMETERS* p) override {
    if (!p) return;
    const XaFilterState f = core_.getFilter();
    p->Type = f.type;
    p->Frequency = f.frequency;
    p->OneOverQ = f.oneOverQ;
  }
#if DXCA_XAUDIO2_MINOR_VER >= 4
  HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(IXAudio2Voice_27*,
                                                      const XAUDIO27_FILTER_PARAMETERS*,
                                                      UINT32) override {
    return kXaErrInvalidCall;
  }
  void STDMETHODCALLTYPE GetOutputFilterParameters(IXAudio2Voice_27*,
                                                   XAUDIO27_FILTER_PARAMETERS*) override {}
#endif
  HRESULT STDMETHODCALLTYPE SetVolume(float v, UINT32 opSet) override {
    core_.setVolume(v, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetVolume(float* v) override {
    if (v) *v = core_.getVolume();
  }
  HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 ch, const float* v, UINT32 opSet) override {
    if (!dxca::generated::xa2_guards::validateXa2ChannelVolumes(v != nullptr, ch,
                                                                core_.inputChannels())) {
      return E_INVALIDARG;
    }
    core_.setChannelVolumes(ch, v, opSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetChannelVolumes(UINT32 ch, float* v) override {
    core_.getChannelVolumes(ch, v);
  }
  HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXAudio2Voice_27*, UINT32, UINT32, const float*,
                                            UINT32) override {
    return kXaErrInvalidCall;
  }
#if DXCA_XAUDIO2_MINOR_VER == 0
  HRESULT STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice_27*, UINT32, UINT32, float*) override {
    return S_OK;
  }
#else
  void STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice_27*, UINT32, UINT32, float*) override {}
#endif
  void STDMETHODCALLTYPE DestroyVoice() override {
    voiceRegistry27().remove(static_cast<IXAudio2Voice_27*>(this));
    engine_->unregisterMasteringVoice(&core_);
    delete this;
  }

private:
  std::shared_ptr<EngineCore> engine_;
  VoiceCore core_;
};

class Xa7Engine final : public IXAudio2_27 {
public:
  Xa7Engine() : engine_(std::make_shared<EngineCore>()) {
    gModuleObjects.fetch_add(1, std::memory_order_relaxed);
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
    if (!ppvObject) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidIXAudio2_27)) {
      *ppvObject = static_cast<IXAudio2_27*>(this);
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
      const auto st0 =
          dxca::protocol::comLifecycleNextState("Alive", "ReleaseToZero", false, false);
      std::vector<EngineCallbackBridge27*> toUnregister;
      {
        dxca::protocol::ScopedHierarchicalLock lock(engCbMu_, dxca::protocol::LockLevel::Voice);
        toUnregister.swap(engCallbacks_);
      }
      for (auto* b : toUnregister) {
        engine_->unregisterEngineCallback(b);
        delete b;
      }
      engine_->shutdown();
      gModuleObjects.fetch_sub(1, std::memory_order_relaxed);
      if (st0 == dxca::protocol::ComObjState::Destroying &&
          dxca::protocol::comLifecycleNextState("Destroying", "FinishDestroy", false, true) ==
              dxca::protocol::ComObjState::Freed) {
        delete this;
      }
      return 0;
    }
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE GetDeviceCount(UINT32* pCount) override {
    if (!pCount) return E_INVALIDARG;
    *pCount = 1u;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetDeviceDetails(UINT32 Index, XAUDIO27_DEVICE_DETAILS* d) override {
    if (!d || Index != 0u) return E_INVALIDARG;
    std::memset(d, 0, sizeof(*d));
    copyWstrBounded(d->DeviceID, 256, L"{DXCA-COREAUDIO-DEFAULT}");
    copyWstrBounded(d->DisplayName, 256, L"dxca CoreAudio AUHAL");
    d->Role = 0xFu;  // GlobalDefaultDevice
    d->OutputFormat.Format.wFormatTag = kWaveFormatExtensible;
    d->OutputFormat.Format.nChannels = 2u;
    d->OutputFormat.Format.nSamplesPerSec = 48000u;
    d->OutputFormat.Format.wBitsPerSample = 32u;
    d->OutputFormat.Format.nBlockAlign = 8u;
    d->OutputFormat.Format.nAvgBytesPerSec = 384000u;
    d->OutputFormat.Format.cbSize = 22u;
    d->OutputFormat.Samples.wValidBitsPerSample = 32u;
    d->OutputFormat.dwChannelMask = 0x3u;
    d->OutputFormat.SubFormat = kSubformatIeeeFloat;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Initialize(UINT32, UINT32) override {
    return engine_->init() ? S_OK : kXaErrInvalidCall;
  }
  HRESULT STDMETHODCALLTYPE RegisterForCallbacks(IXAudio2EngineCallback_27* pCallback) override {
    if (!pCallback) return E_INVALIDARG;
    auto* b = new EngineCallbackBridge27(pCallback);
    {
      dxca::protocol::ScopedHierarchicalLock lock(engCbMu_, dxca::protocol::LockLevel::Voice);
      engCallbacks_.push_back(b);
    }
    engine_->registerEngineCallback(b);
    return S_OK;
  }
  void STDMETHODCALLTYPE UnregisterForCallbacks(IXAudio2EngineCallback_27* pCallback) override {
    EngineCallbackBridge27* victim = nullptr;
    {
      dxca::protocol::ScopedHierarchicalLock lock(engCbMu_, dxca::protocol::LockLevel::Voice);
      for (auto it = engCallbacks_.begin(); it != engCallbacks_.end(); ++it) {
        if ((*it)->raw() == pCallback) {
          victim = *it;
          engCallbacks_.erase(it);
          break;
        }
      }
    }
    if (victim) {
      engine_->unregisterEngineCallback(victim);
      delete victim;
    }
  }
  HRESULT STDMETHODCALLTYPE CreateSourceVoice(IXAudio2SourceVoice_27** ppSourceVoice,
                                              const WAVEFORMATEX* pSourceFormat, UINT32 Flags,
                                              float MaxFrequencyRatio,
                                              IXAudio2VoiceCallback_27* pCallback,
                                              const XAUDIO27_VOICE_SENDS* pSendList,
                                              const XAUDIO27_EFFECT_CHAIN* pEffectChain) override {
    if (!ppSourceVoice || !pSourceFormat) return E_INVALIDARG;
    if (!engine_->init()) return kXaErrInvalidCall;
    auto* v = new Xa7SourceVoice(engine_, *pSourceFormat, Flags, MaxFrequencyRatio, pCallback,
                                 pSendList, pEffectChain);
    if (!v->isValid()) {
      const HRESULT hr = FAILED(v->initHr()) ? v->initHr() : kXaErrInvalidCall;
      v->DestroyVoice();
      return hr;
    }
    *ppSourceVoice = v;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateSubmixVoice(IXAudio2SubmixVoice_27** ppSubmixVoice,
                                              UINT32 InputChannels, UINT32 InputSampleRate,
                                              UINT32 Flags, UINT32 ProcessingStage,
                                              const XAUDIO27_VOICE_SENDS* pSendList,
                                              const XAUDIO27_EFFECT_CHAIN* pEffectChain) override {
    if (!ppSubmixVoice ||
        !dxca::generated::xa2_guards::validateXa2SubmixCreate(InputChannels, InputSampleRate)) {
      return E_INVALIDARG;
    }
    if (!engine_->init()) return kXaErrInvalidCall;
    auto* v = new Xa7SubmixVoice(engine_, InputChannels, InputSampleRate, Flags, ProcessingStage,
                                 pSendList, pEffectChain);
    if (FAILED(v->initHr())) {
      const HRESULT hr = v->initHr();
      v->DestroyVoice();
      return hr;
    }
    *ppSubmixVoice = v;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE CreateMasteringVoice(
      IXAudio2MasteringVoice_27** ppMasteringVoice, UINT32 InputChannels, UINT32 InputSampleRate,
      UINT32 Flags, UINT32, const XAUDIO27_EFFECT_CHAIN* pEffectChain) override {
    if (!ppMasteringVoice) return E_INVALIDARG;
    if (pEffectChain && pEffectChain->EffectCount > 0u && !pEffectChain->pEffectDescriptors) {
      return E_INVALIDARG;
    }
    if (!engine_->init()) return kXaErrInvalidCall;
    if (engine_->masteringVoice() != nullptr) return kXaErrInvalidCall;
    const uint32_t ch = InputChannels == 0u ? 2u : InputChannels;
    const uint32_t rate = InputSampleRate == 0u ? 48000u : InputSampleRate;
    *ppMasteringVoice = new Xa7MasteringVoice(engine_, ch, rate, Flags, pEffectChain);
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE StartEngine() override {
    engine_->startEngine();
    return S_OK;
  }
  void STDMETHODCALLTYPE StopEngine() override { engine_->stopEngine(); }
  HRESULT STDMETHODCALLTYPE CommitChanges(UINT32 OperationSet) override {
    return engine_->commitChanges(OperationSet);
  }
  void STDMETHODCALLTYPE GetPerformanceData(XAUDIO27_PERFORMANCE_DATA* pPerfData) override {
    if (!pPerfData) return;
    std::memset(pPerfData, 0, sizeof(*pPerfData));
    uint32_t actSrc = 0u, totSrc = 0u, actSub = 0u, latSamp = 480u;
    engine_->getPerformanceCounts(actSrc, totSrc, actSub, latSamp);
    pPerfData->ActiveSourceVoiceCount = actSrc;
    pPerfData->TotalSourceVoiceCount = totSrc;
    pPerfData->ActiveSubmixVoiceCount = actSub;
#if DXCA_XAUDIO2_MINOR_VER <= 2
    pPerfData->TotalSubmixVoiceCount = actSub;
#endif
    pPerfData->CurrentLatencyInSamples = latSamp;
  }
  void STDMETHODCALLTYPE SetDebugConfiguration(const XAUDIO27_DEBUG_CONFIGURATION*,
                                               void*) override {}

private:
  ~Xa7Engine() = default;

  std::shared_ptr<EngineCore> engine_;
  std::atomic<LONG> refCount_{1};
  std::mutex engCbMu_;
  std::vector<EngineCallbackBridge27*> engCallbacks_;
};

constexpr GUID selectVersionedXAudio2Clsid() noexcept {
  switch (DXCA_XAUDIO2_MINOR_VER) {
    case 0:
      return {
          0xfac23f48u, 0x31f5u, 0x45a8u, {0xb4u, 0x9bu, 0x52u, 0x25u, 0xd6u, 0x14u, 0x01u, 0xaau}};
    case 1:
      return {
          0xe21a7345u, 0xeb21u, 0x468eu, {0xbeu, 0x50u, 0x80u, 0x4du, 0xb9u, 0x7cu, 0xf7u, 0x08u}};
    case 2:
      return {
          0xb802058au, 0x464au, 0x42dbu, {0xbcu, 0x10u, 0xb6u, 0x50u, 0xd6u, 0xf2u, 0x58u, 0x6au}};
    case 3:
      return {
          0x4c5e637au, 0x16c7u, 0x4de3u, {0x9cu, 0x46u, 0x5eu, 0xd2u, 0x21u, 0x81u, 0x96u, 0x2du}};
    case 4:
      return {
          0x03219e78u, 0x5bc3u, 0x44d1u, {0xb9u, 0x2eu, 0xf6u, 0x3du, 0x89u, 0xccu, 0x65u, 0x26u}};
    case 5:
      return {
          0x4c9b6ddeu, 0x6809u, 0x46e6u, {0xa2u, 0x78u, 0x9bu, 0x6au, 0x97u, 0x58u, 0x86u, 0x70u}};
    case 6:
      return {
          0x3eda9b49u, 0x2085u, 0x498bu, {0x9bu, 0xb2u, 0x39u, 0xa6u, 0x77u, 0x84u, 0x93u, 0xdeu}};
    case 7:
    default:
      return kClsidXAudio2_27;
  }
}

constexpr GUID selectVersionedXAudio2DebugClsid() noexcept {
  switch (DXCA_XAUDIO2_MINOR_VER) {
    case 0:
      return {
          0xfac23f48u, 0x31f5u, 0x45a8u, {0xb4u, 0x9bu, 0x52u, 0x25u, 0xd6u, 0x14u, 0x01u, 0xdbu}};
    case 1:
      return {
          0xf7a76c21u, 0x53d4u, 0x46bbu, {0xacu, 0x53u, 0x8bu, 0x45u, 0x9cu, 0xaeu, 0x46u, 0xbdu}};
    case 2:
      return {
          0x97dfb7e7u, 0x5161u, 0x4015u, {0x87u, 0xa9u, 0xc7u, 0x9eu, 0x6au, 0x19u, 0x52u, 0xccu}};
    case 3:
      return {
          0xef0aa05du, 0x8075u, 0x4e5du, {0xbeu, 0xadu, 0x45u, 0xbeu, 0x0cu, 0x3cu, 0xcbu, 0xb3u}};
    case 4:
      return {
          0x4256535cu, 0x1ea4u, 0x4d4bu, {0x8au, 0xd5u, 0xf9u, 0xdbu, 0x76u, 0x2eu, 0xcau, 0x9eu}};
    case 5:
      return {
          0x715bdd1au, 0xaa82u, 0x436bu, {0xb0u, 0xfau, 0x6au, 0xceu, 0xa3u, 0x9bu, 0xd0u, 0xa1u}};
    case 6:
      return {
          0x47199894u, 0x7cc2u, 0x444du, {0x98u, 0x73u, 0xceu, 0xd2u, 0x56u, 0x2cu, 0xc6u, 0x0eu}};
    case 7:
    default:
      return kClsidXAudio2Debug_27;
  }
}

constexpr GUID selectVersionedAudioReverbClsid() noexcept {
  switch (DXCA_XAUDIO2_MINOR_VER) {
    case 0:
      return {
          0x6f6ea3a9u, 0x2cf5u, 0x41cfu, {0x91u, 0xc1u, 0x21u, 0x70u, 0xb1u, 0x54u, 0x00u, 0x63u}};
    case 1:
      return {
          0xf4769300u, 0xb949u, 0x4df9u, {0xb3u, 0x33u, 0x00u, 0xd3u, 0x39u, 0x32u, 0xe9u, 0xa6u}};
    case 2:
      return {
          0x629cf0deu, 0x3eccu, 0x41e7u, {0x99u, 0x26u, 0xf7u, 0xe4u, 0x3eu, 0xebu, 0xecu, 0x51u}};
    case 3:
      return {
          0x9cab402cu, 0x1d37u, 0x44b4u, {0x88u, 0x6du, 0xfau, 0x4fu, 0x36u, 0x17u, 0x0au, 0x4cu}};
    case 4:
      return {
          0x8bb7778bu, 0x645bu, 0x4475u, {0x9au, 0x73u, 0x1du, 0xe3u, 0x17u, 0x0bu, 0xd3u, 0xafu}};
    case 5:
      return {
          0xd06df0d0u, 0x8518u, 0x441eu, {0x82u, 0x2fu, 0x54u, 0x51u, 0xd5u, 0xc5u, 0x95u, 0xb8u}};
    case 6:
      return {
          0xcecec95au, 0xd894u, 0x491au, {0xbeu, 0xe3u, 0x5eu, 0x10u, 0x6fu, 0xb5u, 0x9fu, 0x2du}};
    case 7:
    default:
      return kClsidAudioReverb_27;
  }
}

constexpr GUID selectVersionedAudioVolumeMeterClsid() noexcept {
  switch (DXCA_XAUDIO2_MINOR_VER) {
    case 0:
      return {
          0xc0c56f46u, 0x29b1u, 0x44e9u, {0x99u, 0x39u, 0xa3u, 0x2cu, 0xe8u, 0x68u, 0x67u, 0xe2u}};
    case 1:
      return {
          0xc1e3f122u, 0xa2eau, 0x442cu, {0x85u, 0x4fu, 0x20u, 0xd9u, 0x8fu, 0x83u, 0x57u, 0xa1u}};
    case 2:
      return {
          0xf5ca7b34u, 0x8055u, 0x42c0u, {0xb8u, 0x36u, 0x21u, 0x61u, 0x29u, 0xebu, 0x7eu, 0x30u}};
    case 3:
      return {
          0xe180344bu, 0xac83u, 0x4483u, {0x95u, 0x9eu, 0x18u, 0xa5u, 0xc5u, 0x6au, 0x5eu, 0x19u}};
    case 4:
      return {
          0xc7338b95u, 0x52b8u, 0x4542u, {0xaau, 0x79u, 0x42u, 0xebu, 0x01u, 0x6cu, 0x8cu, 0x1cu}};
    case 5:
      return {
          0x2139e6dau, 0xc341u, 0x4774u, {0x9au, 0xc3u, 0xb4u, 0xe0u, 0x26u, 0x34u, 0x7fu, 0x64u}};
    case 6:
      return {
          0xe48c5a3fu, 0x93efu, 0x43bbu, {0xa0u, 0x92u, 0x2cu, 0x7cu, 0xebu, 0x94u, 0x6fu, 0x27u}};
    case 7:
    default:
      return kClsidAudioVolumeMeter_27;
  }
}

#if DXCA_XAUDIO2_MINOR_VER >= 6
constexpr GUID kClsidXAudio2_26 = {
    0x3eda9b49u, 0x2085u, 0x498bu, {0x9bu, 0xb2u, 0x39u, 0xa6u, 0x77u, 0x84u, 0x93u, 0xdeu}};
constexpr GUID kClsidXAudio2Debug_26 = {
    0x47199894u, 0x7cc2u, 0x444du, {0x98u, 0x73u, 0xceu, 0xd2u, 0x56u, 0x2cu, 0xc6u, 0x0eu}};
#endif

constexpr GUID kClsidXAudio2_Active = selectVersionedXAudio2Clsid();
constexpr GUID kClsidXAudio2Debug_Active = selectVersionedXAudio2DebugClsid();
constexpr GUID kClsidAudioReverb_Active = selectVersionedAudioReverbClsid();
constexpr GUID kClsidAudioVolumeMeter_Active = selectVersionedAudioVolumeMeterClsid();

enum class CoclassKind {
  XAudio2,
  AudioReverb,
  AudioVolumeMeter,
};

class Xa7ClassFactory final : public IClassFactory {
public:
  explicit Xa7ClassFactory(CoclassKind kind) : kind_(kind) {
    gModuleObjects.fetch_add(1, std::memory_order_relaxed);
  }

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
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(refCount_.fetch_add(1, std::memory_order_relaxed) + 1);
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = refCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
      gModuleObjects.fetch_sub(1, std::memory_order_relaxed);
      delete this;
      return 0;
    }
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    if (kind_ == CoclassKind::XAudio2) {
      auto* eng = new Xa7Engine();
      const HRESULT hr = eng->QueryInterface(riid, ppv);
      eng->Release();
      return hr;
    }
    if (kind_ == CoclassKind::AudioReverb) {
      auto* fx = new DxcaXapoObject(DxcaXapoObject::Kind::Reverb, kClsidAudioReverb_Active);
      const HRESULT hr = fx->QueryInterface(riid, ppv);
      fx->Release();
      return hr;
    }
    auto* fx = new DxcaXapoObject(DxcaXapoObject::Kind::VolumeMeter, kClsidAudioVolumeMeter_Active);
    const HRESULT hr = fx->QueryInterface(riid, ppv);
    fx->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
    if (lock) {
      gModuleObjects.fetch_add(1, std::memory_order_relaxed);
    } else {
      gModuleObjects.fetch_sub(1, std::memory_order_relaxed);
    }
    return S_OK;
  }

private:
  ~Xa7ClassFactory() = default;

  CoclassKind kind_;
  std::atomic<LONG> refCount_{1};
};

void formatGuidBracesW(const GUID& g, wchar_t* out, size_t cap) {
  _snwprintf(out, cap - 1u, L"{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
             static_cast<unsigned long>(g.Data1), static_cast<unsigned>(g.Data2),
             static_cast<unsigned>(g.Data3), static_cast<unsigned>(g.Data4[0]),
             static_cast<unsigned>(g.Data4[1]), static_cast<unsigned>(g.Data4[2]),
             static_cast<unsigned>(g.Data4[3]), static_cast<unsigned>(g.Data4[4]),
             static_cast<unsigned>(g.Data4[5]), static_cast<unsigned>(g.Data4[6]),
             static_cast<unsigned>(g.Data4[7]));
  out[cap - 1u] = L'\0';
}

struct Xa7ComEntry {
  const GUID* clsid;
  const wchar_t* label;
};

constexpr Xa7ComEntry kComEntries[] = {
    {&kClsidXAudio2_Active, L"XAudio2"},
    {&kClsidXAudio2Debug_Active, L"XAudio2Debug"},
    {&kClsidAudioReverb_Active, L"AudioReverb"},
    {&kClsidAudioVolumeMeter_Active, L"AudioVolumeMeter"},
#if DXCA_XAUDIO2_MINOR_VER == 7
    {&kClsidAudioReverbDebug_27, L"AudioReverbDebug"},
    {&kClsidAudioVolumeMeterDebug_27, L"AudioVolumeMeterDebug"},
#endif
};

HRESULT registerCoclass(const Xa7ComEntry& entry, const wchar_t* modulePath) {
  wchar_t guidBuf[64]{};
  formatGuidBracesW(*entry.clsid, guidBuf, 64);

  wchar_t clsidPath[160]{};
  _snwprintf(clsidPath, 159u, L"CLSID\\%ls", guidBuf);
  clsidPath[159] = L'\0';

  HKEY key = nullptr;
  const LONG rc1 = RegCreateKeyExW(HKEY_CLASSES_ROOT, clsidPath, 0, nullptr,
                                   REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &key, nullptr);
  if (rc1 != ERROR_SUCCESS) return SELFREG_E_CLASS;
  RegSetValueExW(key, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(entry.label),
                 static_cast<DWORD>((wcslen(entry.label) + 1u) * sizeof(wchar_t)));

  HKEY inproc = nullptr;
  const LONG rc2 = RegCreateKeyExW(key, L"InprocServer32", 0, nullptr, REG_OPTION_NON_VOLATILE,
                                   KEY_WRITE, nullptr, &inproc, nullptr);
  if (rc2 == ERROR_SUCCESS) {
    RegSetValueExW(inproc, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(modulePath),
                   static_cast<DWORD>((wcslen(modulePath) + 1u) * sizeof(wchar_t)));
    static constexpr wchar_t kBoth[] = L"Both";
    RegSetValueExW(inproc, L"ThreadingModel", 0, REG_SZ, reinterpret_cast<const BYTE*>(kBoth),
                   sizeof(kBoth));
    RegCloseKey(inproc);
  }
  RegCloseKey(key);
  return rc2 == ERROR_SUCCESS ? S_OK : SELFREG_E_CLASS;
}

}  // namespace

extern "C" {

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  CoclassKind kind = CoclassKind::XAudio2;
  const bool matchXa =
      IsEqualGUID(rclsid, kClsidXAudio2_Active) || IsEqualGUID(rclsid, kClsidXAudio2Debug_Active)
#if DXCA_XAUDIO2_MINOR_VER >= 6
      || IsEqualGUID(rclsid, kClsidXAudio2_27) || IsEqualGUID(rclsid, kClsidXAudio2Debug_27) ||
      IsEqualGUID(rclsid, kClsidXAudio2_26) || IsEqualGUID(rclsid, kClsidXAudio2Debug_26)
#endif
      ;
  const bool matchReverb = IsEqualGUID(rclsid, kClsidAudioReverb_Active)
#if DXCA_XAUDIO2_MINOR_VER >= 6
                           || IsEqualGUID(rclsid, kClsidAudioReverb_27) ||
                           IsEqualGUID(rclsid, kClsidAudioReverbDebug_27)
#endif
      ;
  const bool matchMeter = IsEqualGUID(rclsid, kClsidAudioVolumeMeter_Active)
#if DXCA_XAUDIO2_MINOR_VER >= 6
                          || IsEqualGUID(rclsid, kClsidAudioVolumeMeter_27) ||
                          IsEqualGUID(rclsid, kClsidAudioVolumeMeterDebug_27)
#endif
      ;
  if (matchXa) {
    kind = CoclassKind::XAudio2;
  } else if (matchReverb) {
    kind = CoclassKind::AudioReverb;
  } else if (matchMeter) {
    kind = CoclassKind::AudioVolumeMeter;
  } else {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* cf = new Xa7ClassFactory(kind);
  const HRESULT hr = cf->QueryInterface(riid, ppv);
  cf->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return gModuleObjects.load(std::memory_order_acquire) == 0 ? S_OK : S_FALSE;
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t modPath[MAX_PATH]{};
  if (gModule) {
    GetModuleFileNameW(gModule, modPath, MAX_PATH);
  }
  if (modPath[0] == L'\0') {
    _snwprintf(modPath, MAX_PATH - 1u, L"xaudio2_%d.dll", DXCA_XAUDIO2_MINOR_VER);
    modPath[MAX_PATH - 1u] = L'\0';
  }
  for (const auto& entry : kComEntries) {
    const HRESULT hr = registerCoclass(entry, modPath);
    if (FAILED(hr)) return hr;
  }
  return S_OK;
}

HRESULT WINAPI DllUnregisterServer(void) {
  for (const auto& entry : kComEntries) {
    wchar_t guidBuf[64]{};
    formatGuidBracesW(*entry.clsid, guidBuf, 64);
    wchar_t inprocPath[192]{};
    _snwprintf(inprocPath, 191u, L"CLSID\\%ls\\InprocServer32", guidBuf);
    inprocPath[191] = L'\0';
    RegDeleteKeyW(HKEY_CLASSES_ROOT, inprocPath);
    wchar_t clsidPath[160]{};
    _snwprintf(clsidPath, 159u, L"CLSID\\%ls", guidBuf);
    clsidPath[159] = L'\0';
    RegDeleteKeyW(HKEY_CLASSES_ROOT, clsidPath);
  }
  return S_OK;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    gModule = hinst;
  }
  return TRUE;
}

}  // extern "C"
