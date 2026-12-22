// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-XA2-1.1, F-XA2-1.2, F-XA2-1.3, F-XA2-2.2 | lean: DxcaCore.VoiceAndSwitch, DxcaCore.GraphAndHrir, DxcaCore.PoolAndQueue, DxcaCore.IdSpace, DxcaCore.SpatialAndCoreAudio | tla: XAudio2VoiceGraph.tla, Xa2OperationSet.tla
#include <windows.h>
#include <objbase.h>
extern "C" {
#include <x3daudio.h>
}
#include <xapofx.h>
#include <xaudio2.h>
#include <xaudio2fx.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "protocol/com_lifecycle.hpp"
#include "x3daudio_bridge.hpp"
#include "xaudio2_engine.hpp"

namespace {

using namespace dxca::xaudio2;

class ComVoiceRegistry {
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
    if (!comPtr) {
      return nullptr;
    }
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    for (const auto& p : entries_) {
      if (p.first == comPtr) {
        return p.second;
      }
    }
    return nullptr;
  }

private:
  mutable std::mutex mu_;
  std::vector<std::pair<const void*, VoiceCore*>> entries_;
};

ComVoiceRegistry& voiceRegistry() {
  static ComVoiceRegistry reg;
  return reg;
}

bool sendsDescriptorValid(const XAUDIO2_VOICE_SENDS* sends) {
  return !sends || sends->SendCount == 0u || sends->pSends != nullptr;
}

std::vector<XaVoiceSendTarget> translateSends(const XAUDIO2_VOICE_SENDS* sends) {
  std::vector<XaVoiceSendTarget> out;
  if (!sends || !sends->pSends) {
    return out;
  }
  for (UINT32 i = 0u; i < sends->SendCount; ++i) {
    VoiceCore* target = voiceRegistry().find(sends->pSends[i].pOutputVoice);
    out.push_back({sends->pSends[i].Flags, target});
  }
  return out;
}

void applyInitialEffectChain(VoiceCore& core, const XAUDIO2_EFFECT_CHAIN* chain) {
  if (!chain || chain->EffectCount == 0u || !chain->pEffectDescriptors) {
    return;
  }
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

class VoiceCallbackBridge final : public SourceVoiceCore::CallbackSink {
public:
  explicit VoiceCallbackBridge(IXAudio2VoiceCallback* cb) : cb_(cb) {}
  void onVoiceProcessingPassStart(uint32_t bytesRequired) override {
    if (cb_) cb_->OnVoiceProcessingPassStart(bytesRequired);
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
  IXAudio2VoiceCallback* cb_;
};

class EngineCallbackBridge final : public EngineCore::EngineCallbackSink {
public:
  explicit EngineCallbackBridge(IXAudio2EngineCallback* cb) : cb_(cb) {}
  IXAudio2EngineCallback* raw() const { return cb_; }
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
  IXAudio2EngineCallback* cb_;
};

template <typename ComVoiceIface>
HRESULT voiceSetEffectChainCommon(VoiceCore& core, const XAUDIO2_EFFECT_CHAIN* pEffectChain) {
  if (!pEffectChain || pEffectChain->EffectCount == 0u) {
    core.setEffectChain(0u, nullptr, nullptr, nullptr);
    return S_OK;
  }
  if (!pEffectChain->pEffectDescriptors) {
    return E_INVALIDARG;
  }
  applyInitialEffectChain(core, pEffectChain);
  return S_OK;
}

class Xa9SourceVoice final : public IXAudio2SourceVoice {
public:
  Xa9SourceVoice(std::shared_ptr<EngineCore> engine, const WAVEFORMATEX& wfx, UINT32 flags,
                 float maxFreqRatio, IXAudio2VoiceCallback* cb, const XAUDIO2_VOICE_SENDS* sendList,
                 const XAUDIO2_EFFECT_CHAIN* effectChain)
      : engine_(std::move(engine)),
        cbBridge_(cb),
        core_(*engine_, wfx, flags, maxFreqRatio, cb ? &cbBridge_ : nullptr) {
    voiceRegistry().add(static_cast<IXAudio2Voice*>(this), &core_);
    if (sendList) {
      if (!sendsDescriptorValid(sendList)) {
        initHr_ = E_INVALIDARG;
      } else {
        initHr_ = core_.setSends(translateSends(sendList), false);
      }
    }
    if (SUCCEEDED(initHr_) && effectChain) {
      if (effectChain->EffectCount > 0u && !effectChain->pEffectDescriptors) {
        initHr_ = E_INVALIDARG;
      } else {
        applyInitialEffectChain(core_, effectChain);
      }
    }
  }

  ~Xa9SourceVoice() = default;
  bool isValid() const { return core_.isValid() && SUCCEEDED(initHr_); }
  HRESULT initHr() const { return initHr_; }

  void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO2_VOICE_DETAILS* pVoiceDetails) override {
    if (!pVoiceDetails) return;
    pVoiceDetails->CreationFlags = core_.creationFlags();
    pVoiceDetails->ActiveFlags = core_.creationFlags();
    pVoiceDetails->InputChannels = core_.inputChannels();
    pVoiceDetails->InputSampleRate = core_.inputSampleRate();
  }
  HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO2_VOICE_SENDS* pSendList) override {
    if (!pSendList) return core_.setSends({}, true);
    if (!sendsDescriptorValid(pSendList)) return E_INVALIDARG;
    return core_.setSends(translateSends(pSendList), false);
  }
  HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO2_EFFECT_CHAIN* pEffectChain) override {
    return voiceSetEffectChainCommon<IXAudio2SourceVoice>(core_, pEffectChain);
  }
  HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) override {
    return core_.enableEffect(EffectIndex, true, OperationSet);
  }
  HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) override {
    return core_.enableEffect(EffectIndex, false, OperationSet);
  }
  void STDMETHODCALLTYPE GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) override {
    if (pEnabled) *pEnabled = core_.getEffectState(EffectIndex) ? TRUE : FALSE;
  }
  HRESULT STDMETHODCALLTYPE SetEffectParameters(UINT32 EffectIndex, const void* pParameters,
                                                UINT32 ParametersByteSize,
                                                UINT32 OperationSet) override {
    return core_.setEffectParameters(EffectIndex, pParameters, ParametersByteSize, OperationSet);
  }
  HRESULT STDMETHODCALLTYPE GetEffectParameters(UINT32 EffectIndex, void* pParameters,
                                                UINT32 ParametersByteSize) override {
    return core_.getEffectParameters(EffectIndex, pParameters, ParametersByteSize);
  }
  HRESULT STDMETHODCALLTYPE SetFilterParameters(const XAUDIO2_FILTER_PARAMETERS* pParameters,
                                                UINT32 OperationSet) override {
    if (!pParameters) return E_INVALIDARG;
    core_.setFilter(static_cast<uint32_t>(pParameters->Type), pParameters->Frequency,
                    pParameters->OneOverQ, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetFilterParameters(XAUDIO2_FILTER_PARAMETERS* pParameters) override {
    if (!pParameters) return;
    const XaFilterState f = core_.getFilter();
    pParameters->Type = static_cast<XAUDIO2_FILTER_TYPE>(f.type);
    pParameters->Frequency = f.frequency;
    pParameters->OneOverQ = f.oneOverQ;
  }
  HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(IXAudio2Voice* dst,
                                                      const XAUDIO2_FILTER_PARAMETERS* pParameters,
                                                      UINT32 OperationSet) override {
    if (!pParameters) return E_INVALIDARG;
    core_.setOutputFilter(dst ? voiceRegistry().find(dst) : nullptr,
                          static_cast<uint32_t>(pParameters->Type), pParameters->Frequency,
                          pParameters->OneOverQ, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE
  GetOutputFilterParameters(IXAudio2Voice* dst, XAUDIO2_FILTER_PARAMETERS* pParameters) override {
    if (!pParameters) return;
    const XaFilterState f = core_.getOutputFilter(dst ? voiceRegistry().find(dst) : nullptr);
    pParameters->Type = static_cast<XAUDIO2_FILTER_TYPE>(f.type);
    pParameters->Frequency = f.frequency;
    pParameters->OneOverQ = f.oneOverQ;
  }
  HRESULT STDMETHODCALLTYPE SetVolume(float Volume, UINT32 OperationSet) override {
    core_.setVolume(Volume, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetVolume(float* pVolume) override {
    if (pVolume) *pVolume = core_.getVolume();
  }
  HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 Channels, const float* pVolumes,
                                              UINT32 OperationSet) override {
    if (!dxca::generated::xa2_guards::validateXa2ChannelVolumes(pVolumes != nullptr, Channels,
                                                                core_.inputChannels())) {
      return E_INVALIDARG;
    }
    core_.setChannelVolumes(Channels, pVolumes, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetChannelVolumes(UINT32 Channels, float* pVolumes) override {
    core_.getChannelVolumes(Channels, pVolumes);
  }
  HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXAudio2Voice* dst, UINT32 SourceChannels,
                                            UINT32 DestinationChannels, const float* pLevelMatrix,
                                            UINT32 OperationSet) override {
    if (!dxca::generated::xa2_guards::validateXa2OutputMatrix(
            pLevelMatrix != nullptr, SourceChannels, DestinationChannels)) {
      return E_INVALIDARG;
    }
    core_.setOutputMatrix(dst ? voiceRegistry().find(dst) : nullptr, SourceChannels,
                          DestinationChannels, pLevelMatrix, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice* dst, UINT32 SourceChannels,
                                         UINT32 DestinationChannels, float* pLevelMatrix) override {
    core_.getOutputMatrix(dst ? voiceRegistry().find(dst) : nullptr, SourceChannels,
                          DestinationChannels, pLevelMatrix);
  }
  void STDMETHODCALLTYPE DestroyVoice() override {
    voiceRegistry().remove(static_cast<IXAudio2Voice*>(this));
    delete this;
  }

  HRESULT STDMETHODCALLTYPE Start(UINT32, UINT32 OperationSet) override {
    return core_.start(OperationSet);
  }
  HRESULT STDMETHODCALLTYPE Stop(UINT32 Flags, UINT32 OperationSet) override {
    return core_.stop(Flags, OperationSet);
  }
  HRESULT STDMETHODCALLTYPE SubmitSourceBuffer(const XAUDIO2_BUFFER* pBuffer,
                                               const XAUDIO2_BUFFER_WMA* pBufferWMA) override {
    if (!pBuffer) return E_INVALIDARG;
    XwmaBufferMeta wmaMeta{};
    const XwmaBufferMeta* wmaPtr = nullptr;
    if (pBufferWMA) {
      wmaMeta.decodedPacketCumulativeBytes = pBufferWMA->pDecodedPacketCumulativeBytes;
      wmaMeta.packetCount = pBufferWMA->PacketCount;
      wmaPtr = &wmaMeta;
    }
    return core_.submitBuffer(pBuffer->Flags, pBuffer->AudioBytes, pBuffer->pAudioData,
                              pBuffer->PlayBegin, pBuffer->PlayLength, pBuffer->LoopBegin,
                              pBuffer->LoopLength, pBuffer->LoopCount, pBuffer->pContext, wmaPtr);
  }
  HRESULT STDMETHODCALLTYPE FlushSourceBuffers() override { return core_.flushBuffers(); }
  HRESULT STDMETHODCALLTYPE Discontinuity() override { return core_.discontinuity(); }
  HRESULT STDMETHODCALLTYPE ExitLoop(UINT32 OperationSet) override {
    return core_.exitLoop(OperationSet);
  }
  void STDMETHODCALLTYPE GetState(XAUDIO2_VOICE_STATE* pVoiceState, UINT32 Flags) override {
    if (!pVoiceState) return;
    core_.getStateZeroSyscall(Flags, &pVoiceState->pCurrentBufferContext,
                              &pVoiceState->BuffersQueued, &pVoiceState->SamplesPlayed);
  }
  HRESULT STDMETHODCALLTYPE SetFrequencyRatio(float Ratio, UINT32 OperationSet) override {
    return core_.setFrequencyRatio(Ratio, OperationSet);
  }
  void STDMETHODCALLTYPE GetFrequencyRatio(float* pRatio) override {
    if (pRatio) *pRatio = core_.getFrequencyRatio();
  }
  HRESULT STDMETHODCALLTYPE SetSourceSampleRate(UINT32 NewSourceSampleRate) override {
    return core_.setSourceSampleRate(NewSourceSampleRate);
  }

private:
  std::shared_ptr<EngineCore> engine_;
  VoiceCallbackBridge cbBridge_;
  SourceVoiceCore core_;
  HRESULT initHr_ = S_OK;
};

class Xa9SubmixVoice final : public IXAudio2SubmixVoice {
public:
  Xa9SubmixVoice(std::shared_ptr<EngineCore> engine, UINT32 ch, UINT32 rate, UINT32 flags,
                 UINT32 processingStage, const XAUDIO2_VOICE_SENDS* sendList,
                 const XAUDIO2_EFFECT_CHAIN* effectChain)
      : engine_(std::move(engine)),
        core_(*engine_, VoiceCore::Kind::Submix, ch, rate, flags, processingStage) {
    engine_->registerVoice(&core_);
    voiceRegistry().add(static_cast<IXAudio2Voice*>(this), &core_);
    if (sendList) {
      if (!sendsDescriptorValid(sendList)) {
        initHr_ = E_INVALIDARG;
      } else {
        initHr_ = core_.setSends(translateSends(sendList), false);
      }
    }
    if (SUCCEEDED(initHr_) && effectChain) {
      if (effectChain->EffectCount > 0u && !effectChain->pEffectDescriptors) {
        initHr_ = E_INVALIDARG;
      } else {
        applyInitialEffectChain(core_, effectChain);
      }
    }
  }
  HRESULT initHr() const { return initHr_; }

  void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO2_VOICE_DETAILS* pVoiceDetails) override {
    if (!pVoiceDetails) return;
    pVoiceDetails->CreationFlags = core_.creationFlags();
    pVoiceDetails->ActiveFlags = core_.creationFlags();
    pVoiceDetails->InputChannels = core_.inputChannels();
    pVoiceDetails->InputSampleRate = core_.inputSampleRate();
  }
  HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO2_VOICE_SENDS* pSendList) override {
    if (!pSendList) return core_.setSends({}, true);
    if (!sendsDescriptorValid(pSendList)) return E_INVALIDARG;
    return core_.setSends(translateSends(pSendList), false);
  }
  HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO2_EFFECT_CHAIN* pEffectChain) override {
    return voiceSetEffectChainCommon<IXAudio2SubmixVoice>(core_, pEffectChain);
  }
  HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) override {
    return core_.enableEffect(EffectIndex, true, OperationSet);
  }
  HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) override {
    return core_.enableEffect(EffectIndex, false, OperationSet);
  }
  void STDMETHODCALLTYPE GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) override {
    if (pEnabled) *pEnabled = core_.getEffectState(EffectIndex) ? TRUE : FALSE;
  }
  HRESULT STDMETHODCALLTYPE SetEffectParameters(UINT32 EffectIndex, const void* pParameters,
                                                UINT32 ParametersByteSize,
                                                UINT32 OperationSet) override {
    return core_.setEffectParameters(EffectIndex, pParameters, ParametersByteSize, OperationSet);
  }
  HRESULT STDMETHODCALLTYPE GetEffectParameters(UINT32 EffectIndex, void* pParameters,
                                                UINT32 ParametersByteSize) override {
    return core_.getEffectParameters(EffectIndex, pParameters, ParametersByteSize);
  }
  HRESULT STDMETHODCALLTYPE SetFilterParameters(const XAUDIO2_FILTER_PARAMETERS* pParameters,
                                                UINT32 OperationSet) override {
    if (!pParameters) return E_INVALIDARG;
    core_.setFilter(static_cast<uint32_t>(pParameters->Type), pParameters->Frequency,
                    pParameters->OneOverQ, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetFilterParameters(XAUDIO2_FILTER_PARAMETERS* pParameters) override {
    if (!pParameters) return;
    const XaFilterState f = core_.getFilter();
    pParameters->Type = static_cast<XAUDIO2_FILTER_TYPE>(f.type);
    pParameters->Frequency = f.frequency;
    pParameters->OneOverQ = f.oneOverQ;
  }
  HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(IXAudio2Voice* dst,
                                                      const XAUDIO2_FILTER_PARAMETERS* pParameters,
                                                      UINT32 OperationSet) override {
    if (!pParameters) return E_INVALIDARG;
    core_.setOutputFilter(dst ? voiceRegistry().find(dst) : nullptr,
                          static_cast<uint32_t>(pParameters->Type), pParameters->Frequency,
                          pParameters->OneOverQ, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE
  GetOutputFilterParameters(IXAudio2Voice* dst, XAUDIO2_FILTER_PARAMETERS* pParameters) override {
    if (!pParameters) return;
    const XaFilterState f = core_.getOutputFilter(dst ? voiceRegistry().find(dst) : nullptr);
    pParameters->Type = static_cast<XAUDIO2_FILTER_TYPE>(f.type);
    pParameters->Frequency = f.frequency;
    pParameters->OneOverQ = f.oneOverQ;
  }
  HRESULT STDMETHODCALLTYPE SetVolume(float Volume, UINT32 OperationSet) override {
    core_.setVolume(Volume, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetVolume(float* pVolume) override {
    if (pVolume) *pVolume = core_.getVolume();
  }
  HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 Channels, const float* pVolumes,
                                              UINT32 OperationSet) override {
    if (!dxca::generated::xa2_guards::validateXa2ChannelVolumes(pVolumes != nullptr, Channels,
                                                                core_.inputChannels())) {
      return E_INVALIDARG;
    }
    core_.setChannelVolumes(Channels, pVolumes, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetChannelVolumes(UINT32 Channels, float* pVolumes) override {
    core_.getChannelVolumes(Channels, pVolumes);
  }
  HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXAudio2Voice* dst, UINT32 SourceChannels,
                                            UINT32 DestinationChannels, const float* pLevelMatrix,
                                            UINT32 OperationSet) override {
    if (!dxca::generated::xa2_guards::validateXa2OutputMatrix(
            pLevelMatrix != nullptr, SourceChannels, DestinationChannels)) {
      return E_INVALIDARG;
    }
    core_.setOutputMatrix(dst ? voiceRegistry().find(dst) : nullptr, SourceChannels,
                          DestinationChannels, pLevelMatrix, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice* dst, UINT32 SourceChannels,
                                         UINT32 DestinationChannels, float* pLevelMatrix) override {
    core_.getOutputMatrix(dst ? voiceRegistry().find(dst) : nullptr, SourceChannels,
                          DestinationChannels, pLevelMatrix);
  }
  void STDMETHODCALLTYPE DestroyVoice() override {
    voiceRegistry().remove(static_cast<IXAudio2Voice*>(this));
    delete this;
  }

private:
  std::shared_ptr<EngineCore> engine_;
  VoiceCore core_;
  HRESULT initHr_ = S_OK;
};

class Xa9MasteringVoice final : public IXAudio2MasteringVoice {
public:
  Xa9MasteringVoice(std::shared_ptr<EngineCore> engine, UINT32 ch, UINT32 rate, UINT32 flags,
                    const XAUDIO2_EFFECT_CHAIN* effectChain)
      : engine_(std::move(engine)), core_(*engine_, VoiceCore::Kind::Mastering, ch, rate, flags) {
    engine_->registerVoice(&core_);
    engine_->registerMasteringVoice(&core_, ch, rate);
    voiceRegistry().add(static_cast<IXAudio2Voice*>(this), &core_);
    if (effectChain) {
      applyInitialEffectChain(core_, effectChain);
    }
  }

  void STDMETHODCALLTYPE GetVoiceDetails(XAUDIO2_VOICE_DETAILS* pVoiceDetails) override {
    if (!pVoiceDetails) return;
    pVoiceDetails->CreationFlags = core_.creationFlags();
    pVoiceDetails->ActiveFlags = core_.creationFlags();
    pVoiceDetails->InputChannels = core_.inputChannels();
    pVoiceDetails->InputSampleRate = core_.inputSampleRate();
  }
  HRESULT STDMETHODCALLTYPE SetOutputVoices(const XAUDIO2_VOICE_SENDS*) override {
    return kXaErrInvalidCall;
  }
  HRESULT STDMETHODCALLTYPE SetEffectChain(const XAUDIO2_EFFECT_CHAIN* pEffectChain) override {
    return voiceSetEffectChainCommon<IXAudio2MasteringVoice>(core_, pEffectChain);
  }
  HRESULT STDMETHODCALLTYPE EnableEffect(UINT32 EffectIndex, UINT32 OperationSet) override {
    return core_.enableEffect(EffectIndex, true, OperationSet);
  }
  HRESULT STDMETHODCALLTYPE DisableEffect(UINT32 EffectIndex, UINT32 OperationSet) override {
    return core_.enableEffect(EffectIndex, false, OperationSet);
  }
  void STDMETHODCALLTYPE GetEffectState(UINT32 EffectIndex, BOOL* pEnabled) override {
    if (pEnabled) *pEnabled = core_.getEffectState(EffectIndex) ? TRUE : FALSE;
  }
  HRESULT STDMETHODCALLTYPE SetEffectParameters(UINT32 EffectIndex, const void* pParameters,
                                                UINT32 ParametersByteSize,
                                                UINT32 OperationSet) override {
    return core_.setEffectParameters(EffectIndex, pParameters, ParametersByteSize, OperationSet);
  }
  HRESULT STDMETHODCALLTYPE GetEffectParameters(UINT32 EffectIndex, void* pParameters,
                                                UINT32 ParametersByteSize) override {
    return core_.getEffectParameters(EffectIndex, pParameters, ParametersByteSize);
  }
  HRESULT STDMETHODCALLTYPE SetFilterParameters(const XAUDIO2_FILTER_PARAMETERS* pParameters,
                                                UINT32 OperationSet) override {
    if (!pParameters) return E_INVALIDARG;
    core_.setFilter(static_cast<uint32_t>(pParameters->Type), pParameters->Frequency,
                    pParameters->OneOverQ, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetFilterParameters(XAUDIO2_FILTER_PARAMETERS* pParameters) override {
    if (!pParameters) return;
    const XaFilterState f = core_.getFilter();
    pParameters->Type = static_cast<XAUDIO2_FILTER_TYPE>(f.type);
    pParameters->Frequency = f.frequency;
    pParameters->OneOverQ = f.oneOverQ;
  }
  HRESULT STDMETHODCALLTYPE SetOutputFilterParameters(IXAudio2Voice*,
                                                      const XAUDIO2_FILTER_PARAMETERS*,
                                                      UINT32) override {
    return kXaErrInvalidCall;
  }
  void STDMETHODCALLTYPE GetOutputFilterParameters(IXAudio2Voice*,
                                                   XAUDIO2_FILTER_PARAMETERS*) override {}
  HRESULT STDMETHODCALLTYPE SetVolume(float Volume, UINT32 OperationSet) override {
    core_.setVolume(Volume, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetVolume(float* pVolume) override {
    if (pVolume) *pVolume = core_.getVolume();
  }
  HRESULT STDMETHODCALLTYPE SetChannelVolumes(UINT32 Channels, const float* pVolumes,
                                              UINT32 OperationSet) override {
    if (!dxca::generated::xa2_guards::validateXa2ChannelVolumes(pVolumes != nullptr, Channels,
                                                                core_.inputChannels())) {
      return E_INVALIDARG;
    }
    core_.setChannelVolumes(Channels, pVolumes, OperationSet);
    return S_OK;
  }
  void STDMETHODCALLTYPE GetChannelVolumes(UINT32 Channels, float* pVolumes) override {
    core_.getChannelVolumes(Channels, pVolumes);
  }
  HRESULT STDMETHODCALLTYPE SetOutputMatrix(IXAudio2Voice*, UINT32, UINT32, const float*,
                                            UINT32) override {
    return kXaErrInvalidCall;
  }
  void STDMETHODCALLTYPE GetOutputMatrix(IXAudio2Voice*, UINT32, UINT32, float*) override {}
  void STDMETHODCALLTYPE DestroyVoice() override {
    voiceRegistry().remove(static_cast<IXAudio2Voice*>(this));
    engine_->unregisterMasteringVoice(&core_);
    delete this;
  }
  HRESULT STDMETHODCALLTYPE GetChannelMask(DWORD* pChannelMask) override {
    if (!pChannelMask) return E_POINTER;
    *pChannelMask = dxca::generated::xa2_guards::xa2MasteringChannelMask(core_.inputChannels());
    return S_OK;
  }

private:
  std::shared_ptr<EngineCore> engine_;
  VoiceCore core_;
};

class Xa9Engine final : public IXAudio2, public IXAudio2Extension {
public:
  explicit Xa9Engine(XAUDIO2_PROCESSOR proc)
      : engine_(std::make_shared<EngineCore>()),
        processor_(proc ? proc : static_cast<XAUDIO2_PROCESSOR>(1)) {}

  bool initialize() { return engine_->init(); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
    if (!ppvObject) return E_POINTER;
#if defined(DXCA_XAUDIO2_IS_28) && DXCA_XAUDIO2_IS_28
    static constexpr GUID kIidIXAudio2_28 = {
        0x60d8dac8u, 0x5aa1u, 0x4e8eu, {0xb5u, 0x97u, 0x2fu, 0x5eu, 0x28u, 0x83u, 0xd4u, 0x84u}};
    const bool matchMain = IsEqualGUID(riid, kIidIXAudio2_28);
#else
    const bool matchMain = IsEqualGUID(riid, kIidIXAudio2_29);
#endif
    if (IsEqualGUID(riid, IID_IUnknown) || matchMain) {
      *ppvObject = static_cast<IXAudio2*>(this);
      AddRef();
      return S_OK;
    }
#if !(defined(DXCA_XAUDIO2_IS_28) && DXCA_XAUDIO2_IS_28)
    if (IsEqualGUID(riid, kIidIXAudio2Extension)) {
      *ppvObject = static_cast<IXAudio2Extension*>(this);
      AddRef();
      return S_OK;
    }
#endif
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
      std::vector<EngineCallbackBridge*> toUnregister;
      {
        dxca::protocol::ScopedHierarchicalLock lock(engCbMu_, dxca::protocol::LockLevel::Voice);
        toUnregister.swap(engCallbacks_);
      }
      for (auto* b : toUnregister) {
        engine_->unregisterEngineCallback(b);
        delete b;
      }
      engine_->shutdown();
      if (st0 == dxca::protocol::ComObjState::Destroying &&
          dxca::protocol::comLifecycleNextState("Destroying", "FinishDestroy", false, true) ==
              dxca::protocol::ComObjState::Freed) {
        delete this;
      }
      return 0;
    }
    return static_cast<ULONG>(next);
  }

  HRESULT STDMETHODCALLTYPE RegisterForCallbacks(IXAudio2EngineCallback* pCallback) override {
    if (!pCallback) return E_INVALIDARG;
    auto* bridge = new EngineCallbackBridge(pCallback);
    {
      dxca::protocol::ScopedHierarchicalLock lock(engCbMu_, dxca::protocol::LockLevel::Voice);
      engCallbacks_.push_back(bridge);
    }
    engine_->registerEngineCallback(bridge);
    return S_OK;
  }

  void STDMETHODCALLTYPE UnregisterForCallbacks(IXAudio2EngineCallback* pCallback) override {
    EngineCallbackBridge* victim = nullptr;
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

  HRESULT STDMETHODCALLTYPE CreateSourceVoice(IXAudio2SourceVoice** ppSourceVoice,
                                              const WAVEFORMATEX* pSourceFormat, UINT32 Flags,
                                              float MaxFrequencyRatio,
                                              IXAudio2VoiceCallback* pCallback,
                                              const XAUDIO2_VOICE_SENDS* pSendList,
                                              const XAUDIO2_EFFECT_CHAIN* pEffectChain) override {
    if (!ppSourceVoice || !pSourceFormat) return E_INVALIDARG;
    auto* voice = new Xa9SourceVoice(engine_, *pSourceFormat, Flags, MaxFrequencyRatio, pCallback,
                                     pSendList, pEffectChain);
    if (!voice->isValid()) {
      const HRESULT hr = FAILED(voice->initHr()) ? voice->initHr() : kXaErrInvalidCall;
      voice->DestroyVoice();
      return hr;
    }
    *ppSourceVoice = voice;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE CreateSubmixVoice(IXAudio2SubmixVoice** ppSubmixVoice,
                                              UINT32 InputChannels, UINT32 InputSampleRate,
                                              UINT32 Flags, UINT32 ProcessingStage,
                                              const XAUDIO2_VOICE_SENDS* pSendList,
                                              const XAUDIO2_EFFECT_CHAIN* pEffectChain) override {
    if (!ppSubmixVoice ||
        !dxca::generated::xa2_guards::validateXa2SubmixCreate(InputChannels, InputSampleRate)) {
      return E_INVALIDARG;
    }
    auto* voice = new Xa9SubmixVoice(engine_, InputChannels, InputSampleRate, Flags,
                                     ProcessingStage, pSendList, pEffectChain);
    if (FAILED(voice->initHr())) {
      const HRESULT hr = voice->initHr();
      voice->DestroyVoice();
      return hr;
    }
    *ppSubmixVoice = voice;
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE CreateMasteringVoice(IXAudio2MasteringVoice** ppMasteringVoice,
                                                 UINT32 InputChannels, UINT32 InputSampleRate,
                                                 UINT32 Flags, LPCWSTR,
                                                 const XAUDIO2_EFFECT_CHAIN* pEffectChain,
                                                 AUDIO_STREAM_CATEGORY) override {
    if (!ppMasteringVoice) return E_INVALIDARG;
    if (pEffectChain && pEffectChain->EffectCount > 0u && !pEffectChain->pEffectDescriptors) {
      return E_INVALIDARG;
    }
    if (engine_->masteringVoice() != nullptr) return kXaErrInvalidCall;
    const uint32_t ch = InputChannels == 0u ? 2u : InputChannels;
    const uint32_t rate = InputSampleRate == 0u ? 48000u : InputSampleRate;
    *ppMasteringVoice = new Xa9MasteringVoice(engine_, ch, rate, Flags, pEffectChain);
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
  void STDMETHODCALLTYPE GetPerformanceData(XAUDIO2_PERFORMANCE_DATA* pPerfData) override {
    if (!pPerfData) return;
    std::memset(pPerfData, 0, sizeof(*pPerfData));
    uint32_t actSrc = 0u, totSrc = 0u, actSub = 0u, latSamp = 480u;
    engine_->getPerformanceCounts(actSrc, totSrc, actSub, latSamp);
    pPerfData->ActiveSourceVoiceCount = actSrc;
    pPerfData->TotalSourceVoiceCount = totSrc;
    pPerfData->ActiveSubmixVoiceCount = actSub;
    pPerfData->CurrentLatencyInSamples = latSamp;
  }
  void STDMETHODCALLTYPE SetDebugConfiguration(const XAUDIO2_DEBUG_CONFIGURATION*, void*) override {
  }

  void STDMETHODCALLTYPE GetProcessingQuantum(UINT32* qn, UINT32* qd) override {
    if (qn) *qn = XAUDIO2_QUANTUM_NUMERATOR;
    if (qd) *qd = XAUDIO2_QUANTUM_DENOMINATOR;
  }
  void STDMETHODCALLTYPE GetProcessor(XAUDIO2_PROCESSOR* processor) override {
    if (processor) *processor = processor_;
  }

private:
  ~Xa9Engine() = default;

  std::shared_ptr<EngineCore> engine_;
  std::atomic<LONG> refCount_{1};
  XAUDIO2_PROCESSOR processor_;
  std::mutex engCbMu_;
  std::vector<EngineCallbackBridge*> engCallbacks_;
};

}  // namespace

extern "C" {

HRESULT WINAPI XAudio2Create(IXAudio2** ppXAudio2, UINT32, XAUDIO2_PROCESSOR processor) {
  if (!ppXAudio2) {
    return E_INVALIDARG;
  }
  auto* eng = new Xa9Engine(processor);
  if (!eng->initialize()) {
    eng->Release();
    return kXaErrInvalidCall;
  }
  *ppXAudio2 = static_cast<IXAudio2*>(eng);
  return S_OK;
}

HRESULT WINAPI XAudio2CreateWithVersionInfo(IXAudio2** ppXAudio2, UINT32 flags,
                                            XAUDIO2_PROCESSOR processor, DWORD) {
  return XAudio2Create(ppXAudio2, flags, processor);
}

HRESULT __stdcall CreateAudioReverb(IUnknown** out) {
  if (!out) {
    return E_INVALIDARG;
  }
  auto* obj = new DxcaXapoObject(DxcaXapoObject::Kind::Reverb, kClsidAudioReverb_29);
  *out = static_cast<IXAPO*>(obj);
  return S_OK;
}

HRESULT __stdcall CreateAudioVolumeMeter(IUnknown** out) {
  if (!out) {
    return E_INVALIDARG;
  }
  auto* obj = new DxcaXapoObject(DxcaXapoObject::Kind::VolumeMeter, kClsidAudioVolumeMeter_29);
  *out = static_cast<IXAPO*>(obj);
  return S_OK;
}

HRESULT __cdecl CreateFX(REFCLSID clsid, IUnknown** pEffect, const void* pInitDat,
                         UINT32 initDataByteSize) {
  return dxca::xaudio2::createDxcaFxObject(clsid, pEffect, pInitDat, initDataByteSize);
}

HRESULT CDECL X3DAudioInitialize(UINT32 SpeakerChannelMask, float SpeedOfSound,
                                 X3DAUDIO_HANDLE Instance) {
  return dxca::xaudio2::x3dAudioInitializeImpl(SpeakerChannelMask, SpeedOfSound, Instance);
}

void CDECL X3DAudioCalculate(const X3DAUDIO_HANDLE Instance, const X3DAUDIO_LISTENER* pListener,
                             const X3DAUDIO_EMITTER* pEmitter, UINT32 Flags,
                             X3DAUDIO_DSP_SETTINGS* pDSPSettings) {
  dxca::xaudio2::x3dAudioCalculateImpl(Instance, pListener, pEmitter, Flags, pDSPSettings);
}

BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) {
  return TRUE;
}

}  // extern "C"
