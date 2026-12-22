// Layer 2: DirectSound EAX 1.0-5.0 property sets (IKsPropertySet) and deferred commit lowering.
#include "dsound_objects.hpp"

namespace dxca::dsound::detail {

namespace {

void applyEax20EnvironmentPreset(Eax20ListenerProps& dst, uint32_t env) noexcept {
  const auto p = dxca::efx_ir::lookupEaxEnvPreset(env);
  dst.dwEnvironment = env;
  dst.lRoom = static_cast<int32_t>(p.roomMb);
  dst.lRoomHF = static_cast<int32_t>(p.roomHfMb);
  dst.flDecayTime = static_cast<float>(p.decayTimeMs) * 0.001f;
  dst.flDecayHFRatio = static_cast<float>(p.decayHfRatioMilli) * 0.001f;
  dst.lReflections = static_cast<int32_t>(p.reflMb);
  dst.flReflectionsDelay = static_cast<float>(p.reflDelayUs) * 1.0e-6f;
  dst.lReverb = static_cast<int32_t>(p.reverbMb);
  dst.flReverbDelay = static_cast<float>(p.reverbDelayUs) * 1.0e-6f;
  dst.flEnvironmentSize = static_cast<float>(p.envSizeMilli) * 0.001f;
  dst.flEnvironmentDiffusion = static_cast<float>(p.diffusionMilli) * 0.001f;
  dst.flAirAbsorptionHF = static_cast<float>(p.airAbsMb);
}

void initEax45EffectDefaults(Eax45SlotProps& sl) noexcept {
  sl.fxRawWords.fill(0u);
  auto putF32 = [&sl](size_t idx, float v) noexcept {
    std::memcpy(&sl.fxRawWords[idx], &v, sizeof(float));
  };
  auto putI32 = [&sl](size_t idx, int32_t v) noexcept {
    std::memcpy(&sl.fxRawWords[idx], &v, sizeof(int32_t));
  };
  auto putU32 = [&sl](size_t idx, uint32_t v) noexcept { sl.fxRawWords[idx] = v; };
  switch (mapEaxEffectGuid(sl.guidLoadEffect)) {
    case DXCA_EFX_EFFECT_ECHO:
      putF32(0u, 0.1f);
      putF32(1u, 0.1f);
      putF32(2u, 0.5f);
      putF32(3u, 0.5f);
      putF32(4u, -1.0f);
      break;
    case DXCA_EFX_EFFECT_CHORUS:
      putU32(0u, 1u);
      putI32(1u, 90);
      putF32(2u, 1.1f);
      putF32(3u, 0.1f);
      putF32(4u, 0.25f);
      putF32(5u, 0.016f);
      break;
    case DXCA_EFX_EFFECT_FLANGER:
      putU32(0u, 1u);
      putI32(1u, 0);
      putF32(2u, 0.27f);
      putF32(3u, 1.0f);
      putF32(4u, -0.5f);
      putF32(5u, 0.002f);
      break;
    case DXCA_EFX_EFFECT_DISTORTION:
      putF32(0u, 0.2f);
      putI32(1u, -2600);
      putF32(2u, 8000.0f);
      putF32(3u, 3600.0f);
      putF32(4u, 3600.0f);
      break;
    case DXCA_EFX_EFFECT_EQUALIZER:
      putI32(0u, 0);
      putF32(1u, 200.0f);
      putI32(2u, 0);
      putF32(3u, 500.0f);
      putF32(4u, 1.0f);
      putI32(5u, 0);
      putF32(6u, 3000.0f);
      putF32(7u, 1.0f);
      putI32(8u, 0);
      putF32(9u, 6000.0f);
      break;
    case DXCA_EFX_EFFECT_COMPRESSOR:
      putU32(0u, 1u);
      break;
    case DXCA_EFX_EFFECT_AUTOWAH:
      putF32(0u, 0.06f);
      putF32(1u, 0.06f);
      putI32(2u, 6000);
      putI32(3u, 2100);
      break;
    case DXCA_EFX_EFFECT_RING_MODULATOR:
      putF32(0u, 440.0f);
      putF32(1u, 800.0f);
      putU32(2u, 0u);
      break;
    case DXCA_EFX_EFFECT_FREQUENCY_SHIFTER:
      putF32(0u, 0.0f);
      putU32(1u, 0u);
      putU32(2u, 0u);
      break;
    case DXCA_EFX_EFFECT_VOCAL_MORPHER:
      putU32(0u, 0u);
      putI32(1u, 0);
      putU32(2u, 10u);
      putI32(3u, 0);
      putU32(4u, 0u);
      putF32(5u, 1.41f);
      break;
    case DXCA_EFX_EFFECT_PITCH_SHIFTER:
      putI32(0u, 12);
      putI32(1u, 0);
      break;
    default:
      break;
  }
}

}  // namespace

void DxcaDirectSound::commitEaxListenerToUnix() {
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  if (cfg && cfg->eaxEnabled == 0u) {
    return;
  }
  // Canonical Lean-extracted EAX 2.0 reverb lowering (identical to openal32.dll).
  const auto ir = dxca::efx_ir::lowerEaxReverbIr(
      eaxCommitted_.lRoom, eaxCommitted_.lRoomHF, 0, eaxCommitted_.lReflections,
      eaxCommitted_.lReverb,
      static_cast<int32_t>(
          dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flAirAbsorptionHF, 1.0, -5)),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flEnvironmentSize, 1000.0, 7500),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flEnvironmentDiffusion, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flDecayTime, 1000.0, 1490),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flDecayHFRatio, 1000.0, 830),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flReflectionsDelay, 1.0e6, 7000),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flReverbDelay, 1.0e6, 11000),
      dxca::efx_ir::quantizeFiniteI64(eaxCommitted_.flRoomRolloffFactor, 1000.0, 0),
      eaxCommitted_.dwFlags, true, 1000);
  DxcaBatchGuard batch;
  const DxcaCmdEfxEffectPayload eff =
      dxca::efx_ir::packReverbPayload(kEaxEffectId, DXCA_EFX_EFFECT_EAXREVERB, ir);
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);

  DxcaCmdEfxSlotPayload slot{kEaxAuxSlotId, kEaxEffectId, 1.0f, 1u};
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
  const uint8_t prevVer = activeListenerEaxVersion_.exchange(2u, std::memory_order_acq_rel);
  if (prevVer != 2u) {
    refresh3DBuffers();
  }
}

void DxcaDirectSound::commitEax10ToUnix() {
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  if (cfg && cfg->eaxEnabled == 0u) {
    return;
  }
  DxcaBatchGuard batch;
  const DxcaCmdEfxEffectPayload eff = dxca::dsound::lowerEax10ToEfx(
      kEaxEffectId, eax10Committed_.environment, eax10Committed_.fVolume,
      eax10Committed_.fDecayTime_sec, eax10Committed_.fDamping);
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);
  DxcaCmdEfxSlotPayload slot{kEaxAuxSlotId, kEaxEffectId, 1.0f, 1u};
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
  const uint8_t prevVer = activeListenerEaxVersion_.exchange(1u, std::memory_order_acq_rel);
  if (prevVer != 1u) {
    refresh3DBuffers();
  }
}

void DxcaDirectSound::commitEax30ToUnix() {
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  if (cfg && cfg->eaxEnabled == 0u) {
    return;
  }
  DxcaBatchGuard batch;
  const auto ir = dxca::efx_ir::lowerEax30ReverbIr(
      eax30Committed_.lRoom, eax30Committed_.lRoomHF, eax30Committed_.lRoomLF,
      eax30Committed_.lReflections, eax30Committed_.lReverb,
      static_cast<int32_t>(
          dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flAirAbsorptionHF, 1.0, -5)),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flEnvironmentSize, 1000.0, 7500),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flEnvironmentDiffusion, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flDecayTime, 1000.0, 1490),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flDecayHFRatio, 1000.0, 830),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flDecayLFRatio, 1000.0, 1000),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flReflectionsDelay, 1.0e6, 7000),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flReverbDelay, 1.0e6, 11000),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flEchoDepth, 1000.0, 0),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flModulationDepth, 1000.0, 0),
      dxca::efx_ir::quantizeFiniteI64(eax30Committed_.flRoomRolloffFactor, 1000.0, 0),
      eax30Committed_.ulFlags);
  const DxcaCmdEfxEffectPayload eff =
      dxca::efx_ir::packReverbPayload(kEaxEffectId, DXCA_EFX_EFFECT_EAXREVERB, ir);
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);
  DxcaCmdEfxSlotPayload slot{kEaxAuxSlotId, kEaxEffectId, 1.0f, 1u};
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
  const uint8_t prevVer = activeListenerEaxVersion_.exchange(3u, std::memory_order_acq_rel);
  if (prevVer != 3u) {
    refresh3DBuffers();
  }
}

void DxcaDirectSound::commitEax45SlotToUnix(uint32_t slotIdx) {
  if (slotIdx >= 4u) {
    return;
  }
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  if (cfg && cfg->eaxEnabled == 0u) {
    return;
  }
  const auto& st = eax45Slots_[slotIdx];
  const uint32_t effId = kEaxEffectId + slotIdx;
  const uint32_t auxSlot = kEaxAuxSlotId + slotIdx;
  const uint32_t effType = mapEaxEffectGuid(st.guidLoadEffect);
  DxcaCmdEfxEffectPayload eff{};
  if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB) {
    const auto ir = dxca::efx_ir::lowerEax30ReverbIr(
        st.reverb.lRoom, st.reverb.lRoomHF, st.reverb.lRoomLF, st.reverb.lReflections,
        st.reverb.lReverb,
        static_cast<int32_t>(dxca::efx_ir::quantizeFiniteI64(st.reverb.flAirAbsorptionHF, 1.0, -5)),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flEnvironmentSize, 1000.0, 7500),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flEnvironmentDiffusion, 1000.0, 1000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flDecayTime, 1000.0, 1490),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flDecayHFRatio, 1000.0, 830),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flDecayLFRatio, 1000.0, 1000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flReflectionsDelay, 1.0e6, 7000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flReverbDelay, 1.0e6, 11000),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flEchoDepth, 1000.0, 0),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flModulationDepth, 1000.0, 0),
        dxca::efx_ir::quantizeFiniteI64(st.reverb.flRoomRolloffFactor, 1000.0, 0),
        st.reverb.ulFlags);
    eff = dxca::efx_ir::packReverbPayload(effId, effType, ir);
  } else {
    eff.effectId = effId;
    eff.effectType = effType;
    const auto readFxF32 = [&st](size_t idx, float def) noexcept -> float {
      float v = 0.0f;
      std::memcpy(&v, &st.fxRawWords[idx], sizeof(float));
      return std::isfinite(v) ? v : def;
    };
    const auto readFxI32 = [&st](size_t idx) noexcept -> int32_t {
      int32_t v = 0;
      std::memcpy(&v, &st.fxRawWords[idx], sizeof(int32_t));
      return v;
    };
    const auto readFxU32 = [&st](size_t idx) noexcept -> uint32_t { return st.fxRawWords[idx]; };
    switch (effType) {
      case DXCA_EFX_EFFECT_ECHO: {
        // EAX Echo: [0]=flDelay, [1]=flLRDelay, [2]=flDamping, [3]=flFeedback, [4]=flSpread
        const auto ir = dxca::efx_ir::sanitizeEchoIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.1f), 1.0e6, 100000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 0.1f), 1.0e6, 100000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 0.5f), 1000.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 0.5f), 1000.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, -1.0f), 1000.0, -1000), 1000);
        eff = dxca::efx_ir::packEchoPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_CHORUS:
      case DXCA_EFX_EFFECT_FLANGER: {
        // EAX Chorus/Flanger: [0]=ulWaveform(u32), [1]=lPhase(i32), [2]=flRate, [3]=flDepth, [4]=flFeedback, [5]=flDelay
        const bool isFlanger = (effType == DXCA_EFX_EFFECT_FLANGER);
        const auto ir = dxca::efx_ir::sanitizeModIr(
            isFlanger, (readFxU32(0u) != 0u) ? 1u : 0u, readFxI32(1u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, isFlanger ? 0.27f : 1.1f), 1000.0,
                                            isFlanger ? 270 : 1100),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, isFlanger ? 1.0f : 0.1f), 1000.0,
                                            isFlanger ? 1000 : 100),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 0.0f), 1000.0, 0),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(5u, isFlanger ? 0.002f : 0.016f), 1.0e6,
                                            isFlanger ? 2000 : 16000),
            1000);
        eff = dxca::efx_ir::packModPayload(effId, isFlanger, ir);
        break;
      }
      case DXCA_EFX_EFFECT_DISTORTION: {
        // EAX Distortion: [0]=flEdge, [1]=lGain(i32 mB), [2]=flLowPassCutOff, [3]=flEQCenter, [4]=flEQBandWidth
        const uint32_t gainMilli = dxca::efx_ir::mbToGainMilli(readFxI32(1u), 1000u);
        const auto ir = dxca::efx_ir::sanitizeDistortionIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.2f), 1000.0, 200),
            static_cast<int64_t>(gainMilli),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(2u, 8000.0f), 1.0, 8000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 3600.0f), 1.0, 3600),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 3600.0f), 1.0, 3600));
        eff = dxca::efx_ir::packDistortionPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_EQUALIZER: {
        // EAX Equalizer: [0]=lLowGain(mB), [1]=flLowCutOff, [2]=lMid1Gain(mB), [3]=flMid1Center,
        //   [4]=flMid1Width, [5]=lMid2Gain(mB), [6]=flMid2Center, [7]=flMid2Width, [8]=lHighGain(mB), [9]=flHighCutOff
        const auto ir = dxca::efx_ir::lowerEaxEqualizerIr(
            readFxI32(0u), dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 200.0f), 1.0, 200),
            readFxI32(2u), dxca::efx_ir::quantizeFiniteI64(readFxF32(3u, 500.0f), 1.0, 500),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(4u, 1.0f), 1000.0, 1000), readFxI32(5u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(6u, 3000.0f), 1.0, 3000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(7u, 1.0f), 1000.0, 1000), readFxI32(8u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(9u, 6000.0f), 1.0, 6000));
        eff = dxca::efx_ir::packEqualizerPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_COMPRESSOR: {
        const auto ir = dxca::efx_ir::sanitizeCompressorIr((readFxU32(0u) != 0u) ? 1u : 0u, 10000,
                                                           200000, -1200, 300, 1000);
        eff = dxca::efx_ir::packCompressorPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_AUTOWAH: {
        // EAX AutoWah: [0]=flAttackTime, [1]=flReleaseTime, [2]=lResonance(mB in [200, 6000]), [3]=lPeakLevel(mB)
        const auto ir = dxca::efx_ir::lowerEaxAutoWahIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.06f), 1.0e6, 60000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 0.06f), 1.0e6, 60000), readFxI32(2u),
            readFxI32(3u));
        eff = dxca::efx_ir::packAutoWahPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_RING_MODULATOR: {
        // EAX RingMod: [0]=flFrequency, [1]=flHighPassCutOff, [2]=ulWaveform(u32)
        const auto ir = dxca::efx_ir::lowerEaxRingModIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 440.0f), 1000.0, 440000),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(1u, 800.0f), 1.0, 800), readFxU32(2u));
        eff = dxca::efx_ir::packRingModPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_FREQUENCY_SHIFTER: {
        const auto ir = dxca::efx_ir::lowerEaxFreqShifterIr(
            dxca::efx_ir::quantizeFiniteI64(readFxF32(0u, 0.0f), 1000.0, 0), readFxU32(1u),
            readFxU32(2u));
        eff = dxca::efx_ir::packFreqShifterPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_VOCAL_MORPHER: {
        const auto ir = dxca::efx_ir::sanitizeVocalMorphIr(
            readFxU32(0u), readFxU32(2u), readFxU32(4u),
            dxca::efx_ir::quantizeFiniteI64(readFxF32(5u, 1.41f), 1000.0, 1410));
        eff = dxca::efx_ir::packVocalMorphPayload(effId, ir);
        break;
      }
      case DXCA_EFX_EFFECT_PITCH_SHIFTER: {
        const auto ir = dxca::efx_ir::sanitizePitchShiftIr(readFxI32(0u), readFxI32(1u));
        eff = dxca::efx_ir::packPitchShiftPayload(effId, ir);
        break;
      }
      default:
        eff.gain = 0.5f;
        break;
    }
  }
  DxcaBatchGuard batch;
  winedxca_submit_packet(DXCA_CMD_EFX_EFFECT_SET, 0u, &eff, sizeof(eff), 1, nullptr);

  DxcaCmdEfxSlotPayload slot{};
  slot.slotId = auxSlot;
  slot.effectId = (effType == DXCA_EFX_EFFECT_NULL) ? 0u : effId;
  slot.gain =
      static_cast<float>(dxca::efx_ir::computeEax45SlotGainMilli(st.lVolume, st.lOcclusion)) *
      0.001f;
  slot.auxSendAuto = (st.ulFlags & 1u) ? 1u : 0u;
  winedxca_submit_packet(DXCA_CMD_EFX_SLOT_SET, 0u, &slot, sizeof(slot), 1, nullptr);
}

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::QueryInterface(REFIID riid, void** ppv) {
  return owner_->QueryInterface(riid, ppv);
}
ULONG WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::AddRef() {
  return owner_->addRefInterface(owner_->refKs_);
}
ULONG WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::Release() {
  return owner_->releaseInterface(owner_->refKs_);
}

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::QuerySupport(REFGUID guidPropSet,
                                                                      ULONG dwPropID,
                                                                      ULONG* pTypeSupport) {
  if (!pTypeSupport) {
    return DSERR_INVALIDPARAM;
  }
  const uint32_t prop = dwPropID & ~kEaxDeferredFlag;
  uint32_t propSetKind = 99u;
  if (IsEqualGUID(guidPropSet, kDsPropSetVoiceManagerGuid))
    propSetKind = 0u;
  else if (IsEqualGUID(guidPropSet, kEax10ListenerGuid))
    propSetKind = 1u;
  else if (IsEqualGUID(guidPropSet, kEax10BufferGuid))
    propSetKind = 2u;
  else if (IsEqualGUID(guidPropSet, kEax20ListenerGuid))
    propSetKind = 3u;
  else if (IsEqualGUID(guidPropSet, kEax20BufferGuid))
    propSetKind = 4u;
  else if (IsEqualGUID(guidPropSet, kEax30ListenerGuid))
    propSetKind = 5u;
  else if (IsEqualGUID(guidPropSet, kEax30BufferGuid))
    propSetKind = 6u;
  else if (IsEqualGUID(guidPropSet, kEax40ContextGuid) ||
           IsEqualGUID(guidPropSet, kEax50ContextGuid))
    propSetKind = 7u;
  else if (matchEax45SlotGuid(guidPropSet) < 4u)
    propSetKind = 8u;
  else if (IsEqualGUID(guidPropSet, kEax40SourceGuid) || IsEqualGUID(guidPropSet, kEax50SourceGuid))
    propSetKind = 9u;
  const uint32_t sup = dxca::dsound::queryEaxPropSupport(propSetKind, prop);
  *pTypeSupport = sup;
  return (sup != 0u) ? DS_OK : DSERR_UNSUPPORTED;
}

namespace {

HRESULT readEax30ListenerProp(const Eax30ListenerProps& p, uint32_t prop, LPVOID pPropData,
                              ULONG cbPropData, ULONG* pcbReturned) {
  auto retVal = [&](const void* src, ULONG sz) -> HRESULT {
    if (cbPropData < sz) return DSERR_INVALIDPARAM;
    std::memcpy(pPropData, src, sz);
    if (pcbReturned) *pcbReturned = sz;
    return DS_OK;
  };
  switch (prop) {
    case 1u:
      return retVal(&p, sizeof(p));
    case 2u:
      return retVal(&p.ulEnvironment, sizeof(uint32_t));
    case 3u:
      return retVal(&p.flEnvironmentSize, sizeof(float));
    case 4u:
      return retVal(&p.flEnvironmentDiffusion, sizeof(float));
    case 5u:
      return retVal(&p.lRoom, sizeof(int32_t));
    case 6u:
      return retVal(&p.lRoomHF, sizeof(int32_t));
    case 7u:
      return retVal(&p.lRoomLF, sizeof(int32_t));
    case 8u:
      return retVal(&p.flDecayTime, sizeof(float));
    case 9u:
      return retVal(&p.flDecayHFRatio, sizeof(float));
    case 10u:
      return retVal(&p.flDecayLFRatio, sizeof(float));
    case 11u:
      return retVal(&p.lReflections, sizeof(int32_t));
    case 12u:
      return retVal(&p.flReflectionsDelay, sizeof(float));
    case 13u:
      return retVal(p.vReflectionsPan, sizeof(p.vReflectionsPan));
    case 14u:
      return retVal(&p.lReverb, sizeof(int32_t));
    case 15u:
      return retVal(&p.flReverbDelay, sizeof(float));
    case 16u:
      return retVal(p.vReverbPan, sizeof(p.vReverbPan));
    case 17u:
      return retVal(&p.flEchoTime, sizeof(float));
    case 18u:
      return retVal(&p.flEchoDepth, sizeof(float));
    case 19u:
      return retVal(&p.flModulationTime, sizeof(float));
    case 20u:
      return retVal(&p.flModulationDepth, sizeof(float));
    case 21u:
      return retVal(&p.flAirAbsorptionHF, sizeof(float));
    case 22u:
      return retVal(&p.flHFReference, sizeof(float));
    case 23u:
      return retVal(&p.flLFReference, sizeof(float));
    case 24u:
      return retVal(&p.flRoomRolloffFactor, sizeof(float));
    case 25u:
      return retVal(&p.ulFlags, sizeof(uint32_t));
    default:
      return DSERR_UNSUPPORTED;
  }
}

HRESULT writeEax30ListenerProp(Eax30ListenerProps& dst, uint32_t prop, const void* pPropData,
                               ULONG cbPropData) {
  if (dxca::dsound::eaxPropMinPayloadBytes(5u, prop) == 0u) return DSERR_UNSUPPORTED;
  if (!dxca::dsound::validateEaxPropPayloadSize(5u, prop, cbPropData)) return DSERR_INVALIDPARAM;
  switch (prop) {
    case 1u:
      if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
      std::memcpy(&dst, pPropData, sizeof(dst));
      return DS_OK;
    case 2u: {
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.ulEnvironment, pPropData, 4u);
      const auto p = dxca::efx_ir::lookupEaxEnvPreset(dst.ulEnvironment);
      dst.flEnvironmentSize = static_cast<float>(p.envSizeMilli) * 0.001f;
      dst.flEnvironmentDiffusion = static_cast<float>(p.diffusionMilli) * 0.001f;
      dst.lRoom = static_cast<int32_t>(p.roomMb);
      dst.lRoomHF = static_cast<int32_t>(p.roomHfMb);
      dst.flDecayTime = static_cast<float>(p.decayTimeMs) * 0.001f;
      dst.flDecayHFRatio = static_cast<float>(p.decayHfRatioMilli) * 0.001f;
      dst.lReflections = static_cast<int32_t>(p.reflMb);
      dst.flReflectionsDelay = static_cast<float>(p.reflDelayUs) * 1.0e-6f;
      dst.lReverb = static_cast<int32_t>(p.reverbMb);
      dst.flReverbDelay = static_cast<float>(p.reverbDelayUs) * 1.0e-6f;
      dst.flAirAbsorptionHF = static_cast<float>(p.airAbsMb);
      return DS_OK;
    }
    case 3u: {
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      float newSize = dst.flEnvironmentSize;
      std::memcpy(&newSize, pPropData, 4u);
      const auto scaled = dxca::efx_ir::scaleEaxReverbByEnvSize(
          dxca::efx_ir::quantizeFiniteI64(dst.flEnvironmentSize, 1000.0, 7500),
          dxca::efx_ir::quantizeFiniteI64(newSize, 1000.0, 7500),
          dxca::efx_ir::quantizeFiniteI64(dst.flDecayTime, 1000.0, 1490),
          dxca::efx_ir::quantizeFiniteI64(dst.flReflectionsDelay, 1.0e6, 7000),
          dxca::efx_ir::quantizeFiniteI64(dst.flReverbDelay, 1.0e6, 11000), dst.lReflections,
          dst.lReverb, dst.ulFlags);
      dst.flEnvironmentSize = newSize;
      dst.flDecayTime = static_cast<float>(scaled.decayTimeMs) * 0.001f;
      dst.flReflectionsDelay = static_cast<float>(scaled.reflDelayUs) * 1.0e-6f;
      dst.flReverbDelay = static_cast<float>(scaled.reverbDelayUs) * 1.0e-6f;
      dst.lReflections = static_cast<int32_t>(scaled.reflMb);
      dst.lReverb = static_cast<int32_t>(scaled.reverbMb);
      return DS_OK;
    }
    case 4u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flEnvironmentDiffusion, pPropData, 4u);
      return DS_OK;
    case 5u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.lRoom, pPropData, 4u);
      return DS_OK;
    case 6u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.lRoomHF, pPropData, 4u);
      return DS_OK;
    case 7u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.lRoomLF, pPropData, 4u);
      return DS_OK;
    case 8u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flDecayTime, pPropData, 4u);
      return DS_OK;
    case 9u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flDecayHFRatio, pPropData, 4u);
      return DS_OK;
    case 10u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flDecayLFRatio, pPropData, 4u);
      return DS_OK;
    case 11u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.lReflections, pPropData, 4u);
      return DS_OK;
    case 12u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flReflectionsDelay, pPropData, 4u);
      return DS_OK;
    case 13u:
      if (cbPropData < 12u) return DSERR_INVALIDPARAM;
      std::memcpy(dst.vReflectionsPan, pPropData, 12u);
      return DS_OK;
    case 14u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.lReverb, pPropData, 4u);
      return DS_OK;
    case 15u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flReverbDelay, pPropData, 4u);
      return DS_OK;
    case 16u:
      if (cbPropData < 12u) return DSERR_INVALIDPARAM;
      std::memcpy(dst.vReverbPan, pPropData, 12u);
      return DS_OK;
    case 17u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flEchoTime, pPropData, 4u);
      return DS_OK;
    case 18u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flEchoDepth, pPropData, 4u);
      return DS_OK;
    case 19u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flModulationTime, pPropData, 4u);
      return DS_OK;
    case 20u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flModulationDepth, pPropData, 4u);
      return DS_OK;
    case 21u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flAirAbsorptionHF, pPropData, 4u);
      return DS_OK;
    case 22u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flHFReference, pPropData, 4u);
      return DS_OK;
    case 23u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flLFReference, pPropData, 4u);
      return DS_OK;
    case 24u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.flRoomRolloffFactor, pPropData, 4u);
      return DS_OK;
    case 25u:
      if (cbPropData < 4u) return DSERR_INVALIDPARAM;
      std::memcpy(&dst.ulFlags, pPropData, 4u);
      return DS_OK;
    default:
      return DSERR_UNSUPPORTED;
  }
}

}  // namespace

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::Get(REFGUID guidPropSet, ULONG dwPropID,
                                                             LPVOID, ULONG, LPVOID pPropData,
                                                             ULONG cbPropData, ULONG* pcbReturned) {
  if (!pPropData) {
    return DSERR_INVALIDPARAM;
  }
  const uint32_t prop = dwPropID & ~kEaxDeferredFlag;
  auto retVal = [&](const void* src, ULONG sz) -> HRESULT {
    if (cbPropData < sz) return DSERR_INVALIDPARAM;
    std::memcpy(pPropData, src, sz);
    if (pcbReturned) *pcbReturned = sz;
    return DS_OK;
  };

  const bool isDevProp =
      IsEqualGUID(guidPropSet, kEax10ListenerGuid) ||
      IsEqualGUID(guidPropSet, kEax20ListenerGuid) ||
      IsEqualGUID(guidPropSet, kEax30ListenerGuid) || IsEqualGUID(guidPropSet, kEax40ContextGuid) ||
      IsEqualGUID(guidPropSet, kEax50ContextGuid) || (matchEax45SlotGuid(guidPropSet) < 4u);
  dxca::protocol::ScopedHierarchicalCs ksLock(
      isDevProp ? (owner_->device_ ? &owner_->device_->cs_ : nullptr) : &owner_->cs_,
      isDevProp ? dxca::protocol::LockLevel::Lifecycle : dxca::protocol::LockLevel::Voice);

  if (IsEqualGUID(guidPropSet, kEax10ListenerGuid) && owner_->device_) {
    const auto& p = owner_->device_->eax10Committed_;
    switch (prop) {
      case 0u:
        return retVal(&p, sizeof(p));
      case 1u:
        return retVal(&p.environment, sizeof(uint32_t));
      case 2u:
        return retVal(&p.fVolume, sizeof(float));
      case 3u:
        return retVal(&p.fDecayTime_sec, sizeof(float));
      case 4u:
        return retVal(&p.fDamping, sizeof(float));
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kEax10BufferGuid)) {
    switch (prop) {
      case 0u:
      case 1u:
        return retVal(&owner_->eax10ReverbMix_, sizeof(float));
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kDsPropSetVoiceManagerGuid)) {
    switch (prop) {
      case 0u:
        return retVal(&owner_->voiceManagerMode_, sizeof(uint32_t));
      case 1u:
        return retVal(&owner_->voiceManagerPriority_, sizeof(uint32_t));
      case 2u: {
        const uint32_t state = 0u;  // DSVOICE_STATE_PLAYING_IN_SOFTWARE
        return retVal(&state, sizeof(uint32_t));
      }
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kEax20ListenerGuid) && owner_->device_) {
    const auto& p = owner_->device_->eaxCommitted_;
    switch (prop) {
      case 1u:
        return retVal(&p, sizeof(p));
      case 2u:
        return retVal(&p.lRoom, sizeof(int32_t));
      case 3u:
        return retVal(&p.lRoomHF, sizeof(int32_t));
      case 4u:
        return retVal(&p.flRoomRolloffFactor, sizeof(float));
      case 5u:
        return retVal(&p.flDecayTime, sizeof(float));
      case 6u:
        return retVal(&p.flDecayHFRatio, sizeof(float));
      case 7u:
        return retVal(&p.lReflections, sizeof(int32_t));
      case 8u:
        return retVal(&p.flReflectionsDelay, sizeof(float));
      case 9u:
        return retVal(&p.lReverb, sizeof(int32_t));
      case 10u:
        return retVal(&p.flReverbDelay, sizeof(float));
      case 11u:
        return retVal(&p.dwEnvironment, sizeof(uint32_t));
      case 12u:
        return retVal(&p.flEnvironmentSize, sizeof(float));
      case 13u:
        return retVal(&p.flEnvironmentDiffusion, sizeof(float));
      case 14u:
        return retVal(&p.flAirAbsorptionHF, sizeof(float));
      case 15u:
        return retVal(&p.dwFlags, sizeof(uint32_t));
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kEax20BufferGuid)) {
    const auto& p = owner_->eaxBufCommitted_;
    switch (prop) {
      case 1u:
        return retVal(&p, sizeof(p));
      case 2u:
        return retVal(&p.lDirect, sizeof(int32_t));
      case 3u:
        return retVal(&p.lDirectHF, sizeof(int32_t));
      case 4u:
        return retVal(&p.lRoom, sizeof(int32_t));
      case 5u:
        return retVal(&p.lRoomHF, sizeof(int32_t));
      case 6u:
        return retVal(&p.flRoomRolloffFactor, sizeof(float));
      case 7u:
        return retVal(&p.lObstruction, sizeof(int32_t));
      case 8u:
        return retVal(&p.flObstructionLFRatio, sizeof(float));
      case 9u:
        return retVal(&p.lOcclusion, sizeof(int32_t));
      case 10u:
        return retVal(&p.flOcclusionLFRatio, sizeof(float));
      case 11u:
        return retVal(&p.flOcclusionRoomRatio, sizeof(float));
      case 12u:
        return retVal(&p.lOutsideVolumeHF, sizeof(int32_t));
      case 13u:
        return retVal(&p.flAirAbsorptionFactor, sizeof(float));
      case 14u:
        return retVal(&p.dwFlags, sizeof(uint32_t));
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  if (IsEqualGUID(guidPropSet, kEax30ListenerGuid) && owner_->device_) {
    return readEax30ListenerProp(owner_->device_->eax30Committed_, prop, pPropData, cbPropData,
                                 pcbReturned);
  }
  if (IsEqualGUID(guidPropSet, kEax30BufferGuid)) {
    const auto& p = owner_->eax30BufCommitted_;
    switch (prop) {
      case 1u:
        return retVal(&p, sizeof(p));
      case 2u:
        return retVal(&p.lObstruction, sizeof(int32_t) + sizeof(float));
      case 3u:
        return retVal(&p.lOcclusion, sizeof(int32_t) + 3u * sizeof(float));
      case 4u:
        return retVal(&p.lExclusion, sizeof(int32_t) + sizeof(float));
      case 5u:
        return retVal(&p.lDirect, sizeof(int32_t));
      case 6u:
        return retVal(&p.lDirectHF, sizeof(int32_t));
      case 7u:
        return retVal(&p.lRoom, sizeof(int32_t));
      case 8u:
        return retVal(&p.lRoomHF, sizeof(int32_t));
      case 9u:
        return retVal(&p.lObstruction, sizeof(int32_t));
      case 10u:
        return retVal(&p.flObstructionLFRatio, sizeof(float));
      case 11u:
        return retVal(&p.lOcclusion, sizeof(int32_t));
      case 12u:
        return retVal(&p.flOcclusionLFRatio, sizeof(float));
      case 13u:
        return retVal(&p.flOcclusionRoomRatio, sizeof(float));
      case 14u:
        return retVal(&p.flOcclusionDirectRatio, sizeof(float));
      case 15u:
        return retVal(&p.lExclusion, sizeof(int32_t));
      case 16u:
        return retVal(&p.flExclusionLFRatio, sizeof(float));
      case 17u:
        return retVal(&p.lOutsideVolumeHF, sizeof(int32_t));
      case 18u:
        return retVal(&p.flDopplerFactor, sizeof(float));
      case 19u:
        return retVal(&p.flRolloffFactor, sizeof(float));
      case 20u:
        return retVal(&p.flRoomRolloffFactor, sizeof(float));
      case 21u:
        return retVal(&p.flAirAbsorptionFactor, sizeof(float));
      case 22u:
        return retVal(&p.ulFlags, sizeof(uint32_t));
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  if ((IsEqualGUID(guidPropSet, kEax40ContextGuid) ||
       IsEqualGUID(guidPropSet, kEax50ContextGuid)) &&
      owner_->device_) {
    const bool is50 = IsEqualGUID(guidPropSet, kEax50ContextGuid);
    const auto& ctx = owner_->device_->eax45Context_;
    switch (prop) {
      case 1u:
        if (is50) {
          Eax50ContextWire w{ctx.guidPrimaryFXSlotID, ctx.flDistanceFactor, ctx.flAirAbsorptionHF,
                             ctx.flHFReference, ctx.flMacroFXFactor};
          return retVal(&w, sizeof(w));
        } else {
          Eax40ContextWire w{ctx.guidPrimaryFXSlotID, ctx.flDistanceFactor, ctx.flAirAbsorptionHF,
                             ctx.flHFReference};
          return retVal(&w, sizeof(w));
        }
      case 2u:
        return retVal(&ctx.guidPrimaryFXSlotID, sizeof(GUID));
      case 3u:
        return retVal(&ctx.flDistanceFactor, sizeof(float));
      case 4u:
        return retVal(&ctx.flAirAbsorptionHF, sizeof(float));
      case 5u:
        return retVal(&ctx.flHFReference, sizeof(float));
      case 6u:
        return retVal(&ctx.lastError, sizeof(int32_t));
      case 7u:
        return retVal(&ctx.speakerConfig, sizeof(uint32_t));
      case 8u: {
        EaxSessionWire sess{ctx.ulEAXVersion, ctx.ulMaxActiveSends};
        return retVal(&sess, sizeof(sess));
      }
      case 9u:
        return retVal(&ctx.flMacroFXFactor, sizeof(float));
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  const uint32_t slotIdx = matchEax45SlotGuid(guidPropSet);
  if (slotIdx < 4u && owner_->device_) {
    const auto& sl = owner_->device_->eax45Slots_[slotIdx];
    if (prop >= 0x10000u) {
      const uint32_t sub = prop & 0xFFFFu;
      switch (sub) {
        case 1u: {
          const ULONG maxSz = static_cast<ULONG>(sizeof(GUID) + 20u);
          const ULONG cpy = dxca::dsound::boundedOutCopyBytes(cbPropData, maxSz);
          if (cpy < static_cast<ULONG>(sizeof(GUID) + 12u)) return DSERR_INVALIDPARAM;
          return retVal(&sl, cpy);
        }
        case 2u:
          return retVal(&sl.guidLoadEffect, sizeof(GUID));
        case 3u:
          return retVal(&sl.lVolume, sizeof(int32_t));
        case 4u:
          return retVal(&sl.lLock, sizeof(int32_t));
        case 5u:
          return retVal(&sl.ulFlags, sizeof(uint32_t));
        case 6u:
          return retVal(&sl.lOcclusion, sizeof(int32_t));
        case 7u:
          return retVal(&sl.flOcclusionLFRatio, sizeof(float));
        default:
          return DSERR_UNSUPPORTED;
      }
    }
    const uint32_t effType = mapEaxEffectGuid(sl.guidLoadEffect);
    if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB ||
        effType == DXCA_EFX_EFFECT_NULL) {
      return readEax30ListenerProp(sl.reverb, prop, pPropData, cbPropData, pcbReturned);
    }
    if (prop == 1u) {
      const ULONG cpy = dxca::dsound::boundedOutCopyBytes(
          cbPropData, static_cast<uint32_t>(sizeof(sl.fxRawWords)));
      if (cpy < sizeof(uint32_t)) return DSERR_INVALIDPARAM;
      return retVal(sl.fxRawWords.data(), cpy);
    }
    if (dxca::dsound::validateEax45FxPropIndex(prop)) {
      return retVal(&sl.fxRawWords[prop - 2u], sizeof(uint32_t));
    }
    return DSERR_UNSUPPORTED;
  }
  if (IsEqualGUID(guidPropSet, kEax40SourceGuid) || IsEqualGUID(guidPropSet, kEax50SourceGuid)) {
    const bool is50 = IsEqualGUID(guidPropSet, kEax50SourceGuid);
    const auto& src = owner_->eax45Source_;
    const GUID* slotGuids = is50 ? kEax50SlotGuids : kEax40SlotGuids;
    switch (prop) {
      case 1u:
        if (is50 && cbPropData >= sizeof(Eax50SourceAllWire)) {
          Eax50SourceAllWire w{src.base, src.flMacroFXFactor};
          return retVal(&w, sizeof(w));
        }
        return retVal(&src.base, dxca::dsound::boundedOutCopyBytes(
                                     cbPropData, static_cast<uint32_t>(sizeof(src.base))));
      case 2u:
        return retVal(&src.base.lObstruction, sizeof(int32_t) + sizeof(float));
      case 3u:
        return retVal(&src.base.lOcclusion, sizeof(int32_t) + 3u * sizeof(float));
      case 4u:
        return retVal(&src.base.lExclusion, sizeof(int32_t) + sizeof(float));
      case 5u:
        return retVal(&src.base.lDirect, sizeof(int32_t));
      case 6u:
        return retVal(&src.base.lDirectHF, sizeof(int32_t));
      case 7u:
        return retVal(&src.base.lRoom, sizeof(int32_t));
      case 8u:
        return retVal(&src.base.lRoomHF, sizeof(int32_t));
      case 9u:
        return retVal(&src.base.lObstruction, sizeof(int32_t));
      case 10u:
        return retVal(&src.base.flObstructionLFRatio, sizeof(float));
      case 11u:
        return retVal(&src.base.lOcclusion, sizeof(int32_t));
      case 12u:
        return retVal(&src.base.flOcclusionLFRatio, sizeof(float));
      case 13u:
        return retVal(&src.base.flOcclusionRoomRatio, sizeof(float));
      case 14u:
        return retVal(&src.base.flOcclusionDirectRatio, sizeof(float));
      case 15u:
        return retVal(&src.base.lExclusion, sizeof(int32_t));
      case 16u:
        return retVal(&src.base.flExclusionLFRatio, sizeof(float));
      case 17u:
        return retVal(&src.base.lOutsideVolumeHF, sizeof(int32_t));
      case 18u:
        return retVal(&src.base.flDopplerFactor, sizeof(float));
      case 19u:
        return retVal(&src.base.flRolloffFactor, sizeof(float));
      case 20u:
        return retVal(&src.base.flRoomRolloffFactor, sizeof(float));
      case 21u:
        return retVal(&src.base.flAirAbsorptionFactor, sizeof(float));
      case 22u:
        return retVal(&src.base.ulFlags, sizeof(uint32_t));
      case 23u: {
        const uint32_t n = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceSendWire)), 4u);
        if (n == 0u) return DSERR_INVALIDPARAM;
        auto* out = static_cast<uint8_t*>(pPropData);
        for (uint32_t i = 0u; i < n; ++i) {
          Eax45SourceSendWire wire{};
          wire.guidReceivingFXSlotID = slotGuids[i];
          wire.lSend = src.sendGain[i];
          wire.lSendHF = src.sendHf[i];
          std::memcpy(out + i * sizeof(wire), &wire, sizeof(wire));
        }
        if (pcbReturned) *pcbReturned = n * static_cast<ULONG>(sizeof(Eax45SourceSendWire));
        return DS_OK;
      }
      case 24u: {
        const uint32_t n = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceAllSendWire)), 4u);
        if (n == 0u) return DSERR_INVALIDPARAM;
        auto* out = static_cast<uint8_t*>(pPropData);
        for (uint32_t i = 0u; i < n; ++i) {
          Eax45SourceAllSendWire wire{};
          wire.guidReceivingFXSlotID = slotGuids[i];
          wire.lSend = src.sendGain[i];
          wire.lSendHF = src.sendHf[i];
          wire.lOcclusion = src.sendOcclusion[i];
          wire.flOcclusionLFRatio = src.sendOcclusionLfRatio[i];
          wire.flOcclusionRoomRatio = src.sendOcclusionRoomRatio[i];
          wire.flOcclusionDirectRatio = src.sendOcclusionDirectRatio[i];
          wire.lExclusion = src.sendExclusion[i];
          wire.flExclusionLFRatio = src.sendExclusionLfRatio[i];
          std::memcpy(out + i * sizeof(wire), &wire, sizeof(wire));
        }
        if (pcbReturned) {
          *pcbReturned = n * static_cast<ULONG>(sizeof(Eax45SourceAllSendWire));
        }
        return DS_OK;
      }
      case 25u: {
        const uint32_t n = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceOcclusionSendWire)), 4u);
        if (n == 0u) return DSERR_INVALIDPARAM;
        auto* out = static_cast<uint8_t*>(pPropData);
        for (uint32_t i = 0u; i < n; ++i) {
          Eax45SourceOcclusionSendWire wire{};
          wire.guidReceivingFXSlotID = slotGuids[i];
          wire.lOcclusion = src.sendOcclusion[i];
          wire.flOcclusionLFRatio = src.sendOcclusionLfRatio[i];
          wire.flOcclusionRoomRatio = src.sendOcclusionRoomRatio[i];
          wire.flOcclusionDirectRatio = src.sendOcclusionDirectRatio[i];
          std::memcpy(out + i * sizeof(wire), &wire, sizeof(wire));
        }
        if (pcbReturned) {
          *pcbReturned = n * static_cast<ULONG>(sizeof(Eax45SourceOcclusionSendWire));
        }
        return DS_OK;
      }
      case 26u: {
        const uint32_t n = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceExclusionSendWire)), 4u);
        if (n == 0u) return DSERR_INVALIDPARAM;
        auto* out = static_cast<uint8_t*>(pPropData);
        for (uint32_t i = 0u; i < n; ++i) {
          Eax45SourceExclusionSendWire wire{};
          wire.guidReceivingFXSlotID = slotGuids[i];
          wire.lExclusion = src.sendExclusion[i];
          wire.flExclusionLFRatio = src.sendExclusionLfRatio[i];
          std::memcpy(out + i * sizeof(wire), &wire, sizeof(wire));
        }
        if (pcbReturned) {
          *pcbReturned = n * static_cast<ULONG>(sizeof(Eax45SourceExclusionSendWire));
        }
        return DS_OK;
      }
      case 27u: {
        const uint32_t n =
            dxca::dsound::eax4SendArrayCount(cbPropData, static_cast<uint32_t>(sizeof(GUID)), 4u);
        if (n == 0u) return DSERR_INVALIDPARAM;
        const ULONG bytes = n * static_cast<ULONG>(sizeof(GUID));
        std::memcpy(pPropData, src.activeSlots, bytes);
        if (pcbReturned) *pcbReturned = bytes;
        return DS_OK;
      }
      case 28u:
        return retVal(&src.flMacroFXFactor, sizeof(float));
      case 29u: {
        if (cbPropData < sizeof(Eax45SourceSpeakerLevelWire)) return DSERR_INVALIDPARAM;
        Eax45SourceSpeakerLevelWire wire{};
        std::memcpy(&wire, pPropData, sizeof(wire));
        const uint32_t idx = dxca::dsound::clampEax45SpeakerIdx(wire.lSpeakerID);
        wire.lLevel = src.speakerLevels[idx];
        return retVal(&wire, sizeof(wire));
      }
      case 30u: {
        Eax45Source2dWire w{src.base.lDirect, src.base.lDirectHF, src.base.lRoom, src.base.lRoomHF,
                            src.base.ulFlags};
        return retVal(&w, sizeof(w));
      }
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  return DSERR_UNSUPPORTED;
}

HRESULT WINAPI DxcaDirectSoundBuffer::KsPropertyTearoff::Set(REFGUID guidPropSet, ULONG dwPropID,
                                                             LPVOID, ULONG, LPVOID pPropData,
                                                             ULONG cbPropData) {
  const bool deferred = (dwPropID & kEaxDeferredFlag) != 0u;
  const uint32_t prop = dwPropID & ~kEaxDeferredFlag;
  if (IsEqualGUID(guidPropSet, kDsPropSetVoiceManagerGuid)) {
    if (dxca::dsound::eaxPropMinPayloadBytes(0u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!pPropData || !dxca::dsound::validateEaxPropPayloadSize(0u, prop, cbPropData)) {
      return DSERR_INVALIDPARAM;
    }
    dxca::protocol::ScopedHierarchicalCs vmLock(&owner_->cs_, dxca::protocol::LockLevel::Voice);
    switch (prop) {
      case 0u:
        std::memcpy(&owner_->voiceManagerMode_, pPropData, 4u);
        return DS_OK;
      case 1u:
        std::memcpy(&owner_->voiceManagerPriority_, pPropData, 4u);
        return DS_OK;
      default:
        return DSERR_UNSUPPORTED;
    }
  }
  const bool isDevProp =
      IsEqualGUID(guidPropSet, kEax10ListenerGuid) ||
      IsEqualGUID(guidPropSet, kEax20ListenerGuid) ||
      IsEqualGUID(guidPropSet, kEax30ListenerGuid) || IsEqualGUID(guidPropSet, kEax40ContextGuid) ||
      IsEqualGUID(guidPropSet, kEax50ContextGuid) || (matchEax45SlotGuid(guidPropSet) < 4u);
  uint32_t cachedPriFxSlotIdx = 0u;
  if (!isDevProp && owner_->device_ &&
      (IsEqualGUID(guidPropSet, kEax40SourceGuid) || IsEqualGUID(guidPropSet, kEax50SourceGuid))) {
    dxca::protocol::ScopedHierarchicalCs priLock(&owner_->device_->cs_,
                                                 dxca::protocol::LockLevel::Lifecycle);
    cachedPriFxSlotIdx =
        resolvePrimaryFxSlotIdx(owner_->device_->eax45Context_.guidPrimaryFXSlotID);
  }
  dxca::protocol::ScopedHierarchicalCs ksLock(
      isDevProp ? (owner_->device_ ? &owner_->device_->cs_ : nullptr) : &owner_->cs_,
      isDevProp ? dxca::protocol::LockLevel::Lifecycle : dxca::protocol::LockLevel::Voice);

  if (IsEqualGUID(guidPropSet, kEax10ListenerGuid) && owner_->device_) {
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(1u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(1u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto* ds = owner_->device_;
    auto& dst = ds->eax10Deferred_;
    switch (prop) {
      case 0u:
        if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
        std::memcpy(&dst, pPropData, sizeof(dst));
        break;
      case 1u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.environment, pPropData, 4u);
        dst.fDecayTime_sec = dxca::dsound::eax10PresetDecaySeconds(dst.environment);
        break;
      case 2u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.fVolume, pPropData, 4u);
        break;
      case 3u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.fDecayTime_sec, pPropData, 4u);
        break;
      case 4u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.fDamping, pPropData, 4u);
        break;
      default:
        return DSERR_UNSUPPORTED;
    }
    const auto tr =
        dxca::efx_ir::stepEaxDeferred(ds->eax10Dirty_, deferred ? "SetDeferred" : "SetImmediate");
    ds->eax10Dirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      ds->eax10Committed_ = dst;
      ksLock.unlock();
      ds->commitEax10ToUnix();
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax10BufferGuid)) {
    if (dxca::dsound::eaxPropMinPayloadBytes(2u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!pPropData || !dxca::dsound::validateEaxPropPayloadSize(2u, prop, cbPropData)) {
      return DSERR_INVALIDPARAM;
    }
    std::memcpy(&owner_->eax10ReverbMix_, pPropData, 4u);
    ksLock.unlock();
    owner_->pushVoiceParams();
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax20ListenerGuid) && owner_->device_) {
    auto* ds = owner_->device_;
    if (prop == 0u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax20Dirty_, "Commit");
        ds->eax20Dirty_ = tr.nextDirty;
        if (tr.publishesLive) {
          ds->eaxCommitted_ = ds->eaxDeferred_;
          ksLock.unlock();
          ds->commitEaxListenerToUnix();
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(3u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(3u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto& dst = ds->eaxDeferred_;
    switch (prop) {
      case 1u:
        if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
        std::memcpy(&dst, pPropData, sizeof(dst));
        break;
      case 2u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lRoom, pPropData, 4u);
        break;
      case 3u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lRoomHF, pPropData, 4u);
        break;
      case 4u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flRoomRolloffFactor, pPropData, 4u);
        break;
      case 5u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flDecayTime, pPropData, 4u);
        break;
      case 6u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flDecayHFRatio, pPropData, 4u);
        break;
      case 7u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lReflections, pPropData, 4u);
        break;
      case 8u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flReflectionsDelay, pPropData, 4u);
        break;
      case 9u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lReverb, pPropData, 4u);
        break;
      case 10u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flReverbDelay, pPropData, 4u);
        break;
      case 11u: {
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        uint32_t env = 0u;
        std::memcpy(&env, pPropData, 4u);
        applyEax20EnvironmentPreset(dst, env);
        break;
      }
      case 12u: {
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        float newSize = dst.flEnvironmentSize;
        std::memcpy(&newSize, pPropData, 4u);
        const auto scaled = dxca::efx_ir::scaleEaxReverbByEnvSize(
            dxca::efx_ir::quantizeFiniteI64(dst.flEnvironmentSize, 1000.0, 7500),
            dxca::efx_ir::quantizeFiniteI64(newSize, 1000.0, 7500),
            dxca::efx_ir::quantizeFiniteI64(dst.flDecayTime, 1000.0, 1490),
            dxca::efx_ir::quantizeFiniteI64(dst.flReflectionsDelay, 1.0e6, 7000),
            dxca::efx_ir::quantizeFiniteI64(dst.flReverbDelay, 1.0e6, 11000), dst.lReflections,
            dst.lReverb, dst.dwFlags);
        dst.flEnvironmentSize = newSize;
        dst.flDecayTime = static_cast<float>(scaled.decayTimeMs) * 0.001f;
        dst.flReflectionsDelay = static_cast<float>(scaled.reflDelayUs) * 1.0e-6f;
        dst.flReverbDelay = static_cast<float>(scaled.reverbDelayUs) * 1.0e-6f;
        dst.lReflections = static_cast<int32_t>(scaled.reflMb);
        dst.lReverb = static_cast<int32_t>(scaled.reverbMb);
        break;
      }
      case 13u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flEnvironmentDiffusion, pPropData, 4u);
        break;
      case 14u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flAirAbsorptionHF, pPropData, 4u);
        break;
      case 15u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.dwFlags, pPropData, 4u);
        break;
      default:
        return DSERR_UNSUPPORTED;
    }
    const auto tr =
        dxca::efx_ir::stepEaxDeferred(ds->eax20Dirty_, deferred ? "SetDeferred" : "SetImmediate");
    ds->eax20Dirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      ds->eaxCommitted_ = dst;
      ksLock.unlock();
      ds->commitEaxListenerToUnix();
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax20BufferGuid)) {
    if (prop == 0u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eaxBufDirty_, "Commit");
        owner_->eaxBufDirty_ = tr.nextDirty;
        if (tr.publishesLive) {
          owner_->eaxBufCommitted_ = owner_->eaxBufDeferred_;
          owner_->activeEaxVersion_ = 2u;
          ksLock.unlock();
          owner_->pushVoiceParams();
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(4u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(4u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto& dst = owner_->eaxBufDeferred_;
    switch (prop) {
      case 1u:
        if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
        std::memcpy(&dst, pPropData, sizeof(dst));
        break;
      case 2u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lDirect, pPropData, 4u);
        break;
      case 3u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lDirectHF, pPropData, 4u);
        break;
      case 4u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lRoom, pPropData, 4u);
        break;
      case 5u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lRoomHF, pPropData, 4u);
        break;
      case 6u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flRoomRolloffFactor, pPropData, 4u);
        break;
      case 7u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lObstruction, pPropData, 4u);
        break;
      case 8u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flObstructionLFRatio, pPropData, 4u);
        break;
      case 9u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lOcclusion, pPropData, 4u);
        break;
      case 10u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flOcclusionLFRatio, pPropData, 4u);
        break;
      case 11u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flOcclusionRoomRatio, pPropData, 4u);
        break;
      case 12u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lOutsideVolumeHF, pPropData, 4u);
        break;
      case 13u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flAirAbsorptionFactor, pPropData, 4u);
        break;
      case 14u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.dwFlags, pPropData, 4u);
        break;
      default:
        return DSERR_UNSUPPORTED;
    }
    const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eaxBufDirty_,
                                                  deferred ? "SetDeferred" : "SetImmediate");
    owner_->eaxBufDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      owner_->eaxBufCommitted_ = dst;
      owner_->activeEaxVersion_ = 2u;
      ksLock.unlock();
      owner_->pushVoiceParams();
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax30ListenerGuid) && owner_->device_) {
    auto* ds = owner_->device_;
    if (prop == 0u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax30Dirty_, "Commit");
        ds->eax30Dirty_ = tr.nextDirty;
        if (tr.publishesLive) {
          ds->eax30Committed_ = ds->eax30Deferred_;
          ksLock.unlock();
          ds->commitEax30ToUnix();
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    const HRESULT hr = writeEax30ListenerProp(ds->eax30Deferred_, prop, pPropData, cbPropData);
    if (FAILED(hr)) return hr;
    const auto tr =
        dxca::efx_ir::stepEaxDeferred(ds->eax30Dirty_, deferred ? "SetDeferred" : "SetImmediate");
    ds->eax30Dirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      ds->eax30Committed_ = ds->eax30Deferred_;
      ksLock.unlock();
      ds->commitEax30ToUnix();
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax30BufferGuid)) {
    if (prop == 0u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eax30BufDirty_, "Commit");
        owner_->eax30BufDirty_ = tr.nextDirty;
        if (tr.publishesLive) {
          owner_->eax30BufCommitted_ = owner_->eax30BufDeferred_;
          owner_->activeEaxVersion_ = 3u;
          ksLock.unlock();
          owner_->pushVoiceParams();
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(6u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(6u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto& dst = owner_->eax30BufDeferred_;
    switch (prop) {
      case 1u:
        if (cbPropData < sizeof(dst)) return DSERR_INVALIDPARAM;
        std::memcpy(&dst, pPropData, sizeof(dst));
        break;
      case 2u:
        if (cbPropData < 8u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lObstruction, pPropData, 8u);
        break;
      case 3u:
        if (cbPropData < 16u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lOcclusion, pPropData, 16u);
        break;
      case 4u:
        if (cbPropData < 8u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lExclusion, pPropData, 8u);
        break;
      case 5u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lDirect, pPropData, 4u);
        break;
      case 6u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lDirectHF, pPropData, 4u);
        break;
      case 7u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lRoom, pPropData, 4u);
        break;
      case 8u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lRoomHF, pPropData, 4u);
        break;
      case 9u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lObstruction, pPropData, 4u);
        break;
      case 10u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flObstructionLFRatio, pPropData, 4u);
        break;
      case 11u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lOcclusion, pPropData, 4u);
        break;
      case 12u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flOcclusionLFRatio, pPropData, 4u);
        break;
      case 13u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flOcclusionRoomRatio, pPropData, 4u);
        break;
      case 14u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flOcclusionDirectRatio, pPropData, 4u);
        break;
      case 15u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lExclusion, pPropData, 4u);
        break;
      case 16u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flExclusionLFRatio, pPropData, 4u);
        break;
      case 17u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.lOutsideVolumeHF, pPropData, 4u);
        break;
      case 18u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flDopplerFactor, pPropData, 4u);
        break;
      case 19u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flRolloffFactor, pPropData, 4u);
        break;
      case 20u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flRoomRolloffFactor, pPropData, 4u);
        break;
      case 21u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.flAirAbsorptionFactor, pPropData, 4u);
        break;
      case 22u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&dst.ulFlags, pPropData, 4u);
        break;
      default:
        return DSERR_UNSUPPORTED;
    }
    const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eax30BufDirty_,
                                                  deferred ? "SetDeferred" : "SetImmediate");
    owner_->eax30BufDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      owner_->eax30BufCommitted_ = dst;
      owner_->activeEaxVersion_ = 3u;
      ksLock.unlock();
      owner_->pushVoiceParams();
    }
    return DS_OK;
  }
  if ((IsEqualGUID(guidPropSet, kEax40ContextGuid) ||
       IsEqualGUID(guidPropSet, kEax50ContextGuid)) &&
      owner_->device_) {
    auto* ds = owner_->device_;
    if (prop == 0u) {
      if (!deferred) {
        bool pubSlots[4] = {false, false, false, false};
        if (const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax45ContextDirty_, "Commit");
            tr.publishesLive) {
          ds->eax45Context_ = ds->eax45ContextDeferred_;
          ds->eax45ContextDirty_ = tr.nextDirty;
        }
        for (uint32_t s = 0u; s < 4u; ++s) {
          if (const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax45SlotDirty_[s], "Commit");
              tr.publishesLive) {
            ds->eax45Slots_[s] = ds->eax45SlotsDeferred_[s];
            ds->eax45SlotDirty_[s] = tr.nextDirty;
            pubSlots[s] = true;
          }
        }
        ksLock.unlock();
        for (uint32_t s = 0u; s < 4u; ++s) {
          if (pubSlots[s]) ds->commitEax45SlotToUnix(s);
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(7u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(7u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto& ctx = ds->eax45ContextDeferred_;
    switch (prop) {
      case 1u: {
        if (cbPropData < sizeof(Eax40ContextWire)) return DSERR_INVALIDPARAM;
        Eax40ContextWire w40{};
        std::memcpy(&w40, pPropData, sizeof(w40));
        ctx.guidPrimaryFXSlotID = w40.guidPrimaryFXSlotID;
        ctx.flDistanceFactor = w40.flDistanceFactor;
        ctx.flAirAbsorptionHF = w40.flAirAbsorptionHF;
        ctx.flHFReference = w40.flHFReference;
        if (cbPropData >= sizeof(Eax50ContextWire)) {
          std::memcpy(&ctx.flMacroFXFactor,
                      static_cast<const uint8_t*>(pPropData) + sizeof(Eax40ContextWire),
                      sizeof(float));
        }
        break;
      }
      case 2u:
        if (cbPropData < sizeof(GUID)) return DSERR_INVALIDPARAM;
        std::memcpy(&ctx.guidPrimaryFXSlotID, pPropData, sizeof(GUID));
        break;
      case 3u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&ctx.flDistanceFactor, pPropData, 4u);
        break;
      case 4u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&ctx.flAirAbsorptionHF, pPropData, 4u);
        break;
      case 5u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&ctx.flHFReference, pPropData, 4u);
        break;
      case 7u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&ctx.speakerConfig, pPropData, 4u);
        break;
      case 8u: {
        if (cbPropData < sizeof(EaxSessionWire)) return DSERR_INVALIDPARAM;
        EaxSessionWire sess{};
        std::memcpy(&sess, pPropData, sizeof(sess));
        const auto cfgSess = dxca::efx_ir::sanitizeEax45Session(
            static_cast<int64_t>(sess.ulEAXVersion), static_cast<int64_t>(sess.ulMaxActiveSends),
            dxca::efx_ir::quantizeFiniteI64(ctx.flMacroFXFactor, 1000.0, 0));
        if (!cfgSess.valid) return DSERR_INVALIDPARAM;
        ctx.ulEAXVersion = static_cast<uint32_t>(cfgSess.version);
        ctx.ulMaxActiveSends = static_cast<uint32_t>(cfgSess.maxActiveSends);
        ctx.flMacroFXFactor = static_cast<float>(cfgSess.macroFxMilli) * 0.001f;
        break;
      }
      case 9u: {
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        float rawMacro = 0.0f;
        std::memcpy(&rawMacro, pPropData, 4u);
        const auto cfgSess = dxca::efx_ir::sanitizeEax45Session(
            static_cast<int64_t>(ctx.ulEAXVersion), static_cast<int64_t>(ctx.ulMaxActiveSends),
            dxca::efx_ir::quantizeFiniteI64(rawMacro, 1000.0, 0));
        ctx.flMacroFXFactor = static_cast<float>(cfgSess.macroFxMilli) * 0.001f;
        break;
      }
      default:
        return DSERR_UNSUPPORTED;
    }
    const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax45ContextDirty_,
                                                  deferred ? "SetDeferred" : "SetImmediate");
    ds->eax45ContextDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      ds->eax45Context_ = ctx;
    }
    return DS_OK;
  }
  const uint32_t slotIdx = matchEax45SlotGuid(guidPropSet);
  if (slotIdx < 4u && owner_->device_) {
    auto* ds = owner_->device_;
    auto& sl = ds->eax45SlotsDeferred_[slotIdx];
    if (prop == 0u || prop == 0x10000u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax45SlotDirty_[slotIdx], "Commit");
        ds->eax45SlotDirty_[slotIdx] = tr.nextDirty;
        if (tr.publishesLive) {
          ds->eax45Slots_[slotIdx] = sl;
          ksLock.unlock();
          ds->commitEax45SlotToUnix(slotIdx);
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (prop >= 0x10000u) {
      if (dxca::dsound::eaxPropMinPayloadBytes(8u, prop) == 0u) return DSERR_UNSUPPORTED;
      if (!dxca::dsound::validateEaxPropPayloadSize(8u, prop, cbPropData)) {
        return DSERR_INVALIDPARAM;
      }
      const uint32_t sub = prop & 0xFFFFu;
      switch (sub) {
        case 1u: {
          if (cbPropData < sizeof(GUID) + 12u) return DSERR_INVALIDPARAM;
          GUID newEffect{};
          std::memcpy(&newEffect, pPropData, sizeof(GUID));
          const bool sameEffect = IsEqualGUID(newEffect, sl.guidLoadEffect);
          if (!dxca::efx_ir::eax45SlotWriteAllowed(sl.lLock != 0, sameEffect)) {
            return DSERR_ACCESSDENIED;
          }
          sl.guidLoadEffect = newEffect;
          if (!sameEffect) {
            initEax45EffectDefaults(sl);
          }
          std::memcpy(&sl.lVolume, static_cast<const uint8_t*>(pPropData) + sizeof(GUID), 12u);
          if (cbPropData >= sizeof(GUID) + 20u) {
            std::memcpy(&sl.lOcclusion, static_cast<const uint8_t*>(pPropData) + sizeof(GUID) + 12u,
                        8u);
          }
          break;
        }
        case 2u:
          if (cbPropData < sizeof(GUID)) return DSERR_INVALIDPARAM;
          if (!dxca::efx_ir::eax45SlotWriteAllowed(sl.lLock != 0, false)) {
            return DSERR_ACCESSDENIED;
          }
          std::memcpy(&sl.guidLoadEffect, pPropData, sizeof(GUID));
          initEax45EffectDefaults(sl);
          break;
        case 3u:
          if (cbPropData < 4u) return DSERR_INVALIDPARAM;
          std::memcpy(&sl.lVolume, pPropData, 4u);
          break;
        case 4u:
          if (cbPropData < 4u) return DSERR_INVALIDPARAM;
          if (!dxca::efx_ir::eax45SlotWriteAllowed(sl.lLock != 0, true)) {
            return DSERR_ACCESSDENIED;
          }
          std::memcpy(&sl.lLock, pPropData, 4u);
          break;
        case 5u:
          if (cbPropData < 4u) return DSERR_INVALIDPARAM;
          std::memcpy(&sl.ulFlags, pPropData, 4u);
          break;
        case 6u:
          if (cbPropData < 4u) return DSERR_INVALIDPARAM;
          std::memcpy(&sl.lOcclusion, pPropData, 4u);
          break;
        case 7u:
          if (cbPropData < 4u) return DSERR_INVALIDPARAM;
          std::memcpy(&sl.flOcclusionLFRatio, pPropData, 4u);
          break;
        default:
          return DSERR_UNSUPPORTED;
      }
    } else {
      const uint32_t effType = mapEaxEffectGuid(sl.guidLoadEffect);
      if (effType == DXCA_EFX_EFFECT_EAXREVERB || effType == DXCA_EFX_EFFECT_REVERB ||
          effType == DXCA_EFX_EFFECT_NULL) {
        const HRESULT hr = writeEax30ListenerProp(sl.reverb, prop, pPropData, cbPropData);
        if (FAILED(hr)) return hr;
      } else if (prop == 1u) {
        const ULONG cpy = dxca::dsound::boundedOutCopyBytes(
            cbPropData, static_cast<uint32_t>(sizeof(sl.fxRawWords)));
        if (cpy < sizeof(uint32_t)) return DSERR_INVALIDPARAM;
        std::memcpy(sl.fxRawWords.data(), pPropData, cpy);
      } else if (dxca::dsound::validateEax45FxPropIndex(prop)) {
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&sl.fxRawWords[prop - 2u], pPropData, 4u);
      } else {
        return DSERR_UNSUPPORTED;
      }
    }
    const auto tr = dxca::efx_ir::stepEaxDeferred(ds->eax45SlotDirty_[slotIdx],
                                                  deferred ? "SetDeferred" : "SetImmediate");
    ds->eax45SlotDirty_[slotIdx] = tr.nextDirty;
    if (tr.publishesLive) {
      ds->eax45Slots_[slotIdx] = sl;
      ksLock.unlock();
      ds->commitEax45SlotToUnix(slotIdx);
    }
    return DS_OK;
  }
  if (IsEqualGUID(guidPropSet, kEax40SourceGuid) || IsEqualGUID(guidPropSet, kEax50SourceGuid)) {
    if (prop == 0u) {
      if (!deferred) {
        const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eax45SourceDirty_, "Commit");
        owner_->eax45SourceDirty_ = tr.nextDirty;
        if (tr.publishesLive) {
          owner_->eax45Source_ = owner_->eax45SourceDeferred_;
          owner_->activeEaxVersion_ = 4u;
          ksLock.unlock();
          owner_->pushVoiceParams();
        }
      }
      return DS_OK;
    }
    if (!pPropData) return DSERR_INVALIDPARAM;
    if (dxca::dsound::eaxPropMinPayloadBytes(9u, prop) == 0u) return DSERR_UNSUPPORTED;
    if (!dxca::dsound::validateEaxPropPayloadSize(9u, prop, cbPropData)) return DSERR_INVALIDPARAM;
    auto& src = owner_->eax45SourceDeferred_;
    switch (prop) {
      case 1u: {
        const uint32_t cpy =
            dxca::dsound::boundedOutCopyBytes(cbPropData, static_cast<uint32_t>(sizeof(src.base)));
        if (cpy < sizeof(int32_t)) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base, pPropData, cpy);
        if (cbPropData >= sizeof(Eax50SourceAllWire)) {
          std::memcpy(&src.flMacroFXFactor,
                      static_cast<const uint8_t*>(pPropData) + sizeof(src.base), sizeof(float));
        }
        break;
      }
      case 2u:
        if (cbPropData < 8u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lObstruction, pPropData, 8u);
        break;
      case 3u:
        if (cbPropData < 16u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lOcclusion, pPropData, 16u);
        break;
      case 4u:
        if (cbPropData < 8u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lExclusion, pPropData, 8u);
        break;
      case 5u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lDirect, pPropData, 4u);
        break;
      case 6u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lDirectHF, pPropData, 4u);
        break;
      case 7u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lRoom, pPropData, 4u);
        break;
      case 8u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lRoomHF, pPropData, 4u);
        break;
      case 9u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lObstruction, pPropData, 4u);
        break;
      case 10u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.flObstructionLFRatio, pPropData, 4u);
        break;
      case 11u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lOcclusion, pPropData, 4u);
        break;
      case 12u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.flOcclusionLFRatio, pPropData, 4u);
        break;
      case 13u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.flOcclusionRoomRatio, pPropData, 4u);
        break;
      case 14u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.flOcclusionDirectRatio, pPropData, 4u);
        break;
      case 15u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lExclusion, pPropData, 4u);
        break;
      case 16u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.flExclusionLFRatio, pPropData, 4u);
        break;
      case 17u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.lOutsideVolumeHF, pPropData, 4u);
        break;
      case 18u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.flDopplerFactor, pPropData, 4u);
        break;
      case 19u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.flRolloffFactor, pPropData, 4u);
        break;
      case 20u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.flRoomRolloffFactor, pPropData, 4u);
        break;
      case 21u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.flAirAbsorptionFactor, pPropData, 4u);
        break;
      case 22u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.base.ulFlags, pPropData, 4u);
        break;
      case 23u: {
        const uint32_t nSends = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceSendWire)), 4u);
        if (nSends == 0u) return DSERR_INVALIDPARAM;
        const uint32_t priIdx = cachedPriFxSlotIdx;
        for (uint32_t i = 0u; i < nSends; ++i) {
          Eax45SourceSendWire es{};
          std::memcpy(&es, static_cast<const uint8_t*>(pPropData) + i * sizeof(es), sizeof(es));
          const uint32_t slotIdxMatched = matchEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
          if (slotIdxMatched < 4u) {
            src.sendGain[slotIdxMatched] = es.lSend;
            src.sendHf[slotIdxMatched] = es.lSendHF;
          }
        }
        break;
      }
      case 24u: {
        const uint32_t nSends = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceAllSendWire)), 4u);
        if (nSends == 0u) return DSERR_INVALIDPARAM;
        const uint32_t priIdx = cachedPriFxSlotIdx;
        for (uint32_t i = 0u; i < nSends; ++i) {
          Eax45SourceAllSendWire es{};
          std::memcpy(&es, static_cast<const uint8_t*>(pPropData) + i * sizeof(es), sizeof(es));
          const uint32_t slotIdxMatched = matchEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
          if (slotIdxMatched < 4u) {
            src.sendGain[slotIdxMatched] = es.lSend;
            src.sendHf[slotIdxMatched] = es.lSendHF;
            src.sendOcclusion[slotIdxMatched] = es.lOcclusion;
            src.sendOcclusionLfRatio[slotIdxMatched] = es.flOcclusionLFRatio;
            src.sendOcclusionRoomRatio[slotIdxMatched] = es.flOcclusionRoomRatio;
            src.sendOcclusionDirectRatio[slotIdxMatched] = es.flOcclusionDirectRatio;
            src.sendExclusion[slotIdxMatched] = es.lExclusion;
            src.sendExclusionLfRatio[slotIdxMatched] = es.flExclusionLFRatio;
          }
        }
        break;
      }
      case 25u: {
        const uint32_t nSends = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceOcclusionSendWire)), 4u);
        if (nSends == 0u) return DSERR_INVALIDPARAM;
        const uint32_t priIdx = cachedPriFxSlotIdx;
        for (uint32_t i = 0u; i < nSends; ++i) {
          Eax45SourceOcclusionSendWire es{};
          std::memcpy(&es, static_cast<const uint8_t*>(pPropData) + i * sizeof(es), sizeof(es));
          const uint32_t slotIdxMatched = matchEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
          if (slotIdxMatched < 4u) {
            src.sendOcclusion[slotIdxMatched] = es.lOcclusion;
            src.sendOcclusionLfRatio[slotIdxMatched] = es.flOcclusionLFRatio;
            src.sendOcclusionRoomRatio[slotIdxMatched] = es.flOcclusionRoomRatio;
            src.sendOcclusionDirectRatio[slotIdxMatched] = es.flOcclusionDirectRatio;
          }
        }
        break;
      }
      case 26u: {
        const uint32_t nSends = dxca::dsound::eax4SendArrayCount(
            cbPropData, static_cast<uint32_t>(sizeof(Eax45SourceExclusionSendWire)), 4u);
        if (nSends == 0u) return DSERR_INVALIDPARAM;
        const uint32_t priIdx = cachedPriFxSlotIdx;
        for (uint32_t i = 0u; i < nSends; ++i) {
          Eax45SourceExclusionSendWire es{};
          std::memcpy(&es, static_cast<const uint8_t*>(pPropData) + i * sizeof(es), sizeof(es));
          const uint32_t slotIdxMatched = matchEax45SlotGuid(es.guidReceivingFXSlotID, priIdx);
          if (slotIdxMatched < 4u) {
            src.sendExclusion[slotIdxMatched] = es.lExclusion;
            src.sendExclusionLfRatio[slotIdxMatched] = es.flExclusionLFRatio;
          }
        }
        break;
      }
      case 27u: {
        const uint32_t nGuids =
            dxca::dsound::eax4SendArrayCount(cbPropData, static_cast<uint32_t>(sizeof(GUID)), 4u);
        if (nGuids == 0u) return DSERR_INVALIDPARAM;
        for (uint32_t i = 0u; i < nGuids; ++i) {
          std::memcpy(&src.activeSlots[i],
                      static_cast<const uint8_t*>(pPropData) + i * sizeof(GUID), sizeof(GUID));
        }
        for (uint32_t i = nGuids; i < 4u; ++i) {
          src.activeSlots[i] = GUID_NULL;
        }
        break;
      }
      case 28u:
        if (cbPropData < 4u) return DSERR_INVALIDPARAM;
        std::memcpy(&src.flMacroFXFactor, pPropData, 4u);
        break;
      case 29u: {
        if (cbPropData < sizeof(Eax45SourceSpeakerLevelWire)) return DSERR_INVALIDPARAM;
        Eax45SourceSpeakerLevelWire wire{};
        std::memcpy(&wire, pPropData, sizeof(wire));
        if (dxca::dsound::validateEax45SpeakerId(wire.lSpeakerID)) {
          src.speakerLevels[static_cast<uint32_t>(wire.lSpeakerID)] = wire.lLevel;
          src.hasCustomSpeakerLevels = true;
        }
        break;
      }
      case 30u: {
        if (cbPropData < sizeof(Eax45Source2dWire)) return DSERR_INVALIDPARAM;
        Eax45Source2dWire w{};
        std::memcpy(&w, pPropData, sizeof(w));
        src.base.lDirect = w.lDirect;
        src.base.lDirectHF = w.lDirectHF;
        src.base.lRoom = w.lRoom;
        src.base.lRoomHF = w.lRoomHF;
        src.base.ulFlags = w.ulFlags;
        break;
      }
      default:
        return DSERR_UNSUPPORTED;
    }
    const auto tr = dxca::efx_ir::stepEaxDeferred(owner_->eax45SourceDirty_,
                                                  deferred ? "SetDeferred" : "SetImmediate");
    owner_->eax45SourceDirty_ = tr.nextDirty;
    if (tr.publishesLive) {
      owner_->eax45Source_ = src;
      owner_->activeEaxVersion_ = 4u;
      ksLock.unlock();
      owner_->pushVoiceParams();
    }
    return DS_OK;
  }
  return DSERR_UNSUPPORTED;
}

}  // namespace dxca::dsound::detail
