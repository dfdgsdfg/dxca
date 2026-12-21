// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BRG-1.4, F-OAL-1.1, F-DS-1.1, F-WASAPI-1.1, F-XA2-1.2, F-XACT-1.1, F-ASIO-1.1, F-SAPI-1.1, F-DMUS-1.1 | lean: DxcaCore.IdSpace, DxcaCore.OpenAlAndDspBounds
#pragma once

#include "dxca/generated/id_space.generated.hpp"

// Single-source-of-truth (SSOT) global resource ID partitioning across all dxca PE frontends
// sharing a single Unix AudioSession / MixerRt instance.
//
// All values are derived directly from the Lean-generated header
// `src/dxca/generated/id_space.generated.hpp` (proved pairwise-disjoint and strictly
// within [1, kMax) in `formal/lean/DxcaCore/IdSpace.lean`).

#define DXCA_ID_MAX_VOICES (dxca::generated::id_space::kMaxVoices)
#define DXCA_ID_MAX_BUFFERS (dxca::generated::id_space::kMaxBuffers)
#define DXCA_ID_MAX_VOICE_QUEUE (dxca::generated::id_space::kMaxVoiceQueue)
#define DXCA_ID_MAX_EFX_EFFECTS (dxca::generated::id_space::kMaxEfxEffects)
#define DXCA_ID_MAX_EFX_FILTERS (dxca::generated::id_space::kMaxEfxFilters)
#define DXCA_ID_MAX_AUX_SLOTS (dxca::generated::id_space::kMaxAuxSlots)

// Voices: exact pairwise-disjoint partition of [1, 255].
#define DXCA_OPENAL_VOICE_BASE (dxca::generated::id_space::kOpenAlVoiceBase)
#define DXCA_OPENAL_VOICE_COUNT (dxca::generated::id_space::kOpenAlVoiceCount)
#define DXCA_DSOUND_VOICE_BASE (dxca::generated::id_space::kDsoundVoiceBase)
#define DXCA_DSOUND_VOICE_COUNT (dxca::generated::id_space::kDsoundVoiceCount)
#define DXCA_XAUDIO2_VOICE_BASE (dxca::generated::id_space::kXAudio2VoiceBase)
#define DXCA_XAUDIO2_VOICE_COUNT (dxca::generated::id_space::kXAudio2VoiceCount)
#define DXCA_XACT_VOICE_BASE (dxca::generated::id_space::kXactVoiceBase)
#define DXCA_XACT_VOICE_COUNT (dxca::generated::id_space::kXactVoiceCount)
#define DXCA_WASAPI_VOICE_BASE (dxca::generated::id_space::kWasapiVoiceBase)
#define DXCA_WASAPI_VOICE_COUNT (dxca::generated::id_space::kWasapiVoiceCount)
#define DXCA_SAPI_VOICE_BASE (dxca::generated::id_space::kSapiVoiceBase)
#define DXCA_SAPI_VOICE_COUNT (dxca::generated::id_space::kSapiVoiceCount)
#define DXCA_ASIO_VOICE_BASE (dxca::generated::id_space::kAsioVoiceBase)
#define DXCA_ASIO_VOICE_COUNT (dxca::generated::id_space::kAsioVoiceCount)
#define DXCA_DMUS_VOICE_BASE (dxca::generated::id_space::kDmusVoiceBase)
#define DXCA_DMUS_VOICE_COUNT (dxca::generated::id_space::kDmusVoiceCount)

// Buffers: exact pairwise-disjoint partition of [1, 4095].
#define DXCA_OPENAL_BUFFER_BASE (dxca::generated::id_space::kOpenAlBufferBase)
#define DXCA_OPENAL_BUFFER_COUNT (dxca::generated::id_space::kOpenAlBufferCount)
#define DXCA_DSOUND_BUFFER_BASE (dxca::generated::id_space::kDsoundBufferBase)
#define DXCA_DSOUND_BUFFER_COUNT (dxca::generated::id_space::kDsoundBufferCount)
#define DXCA_XAUDIO2_BUFFER_BASE (dxca::generated::id_space::kXAudio2BufferBase)
#define DXCA_XAUDIO2_BUFFER_COUNT (dxca::generated::id_space::kXAudio2BufferCount)
#define DXCA_XACT_BUFFER_BASE (dxca::generated::id_space::kXactBufferBase)
#define DXCA_XACT_BUFFER_COUNT (dxca::generated::id_space::kXactBufferCount)
#define DXCA_DMUS_BUFFER_BASE (dxca::generated::id_space::kDmusBufferBase)
#define DXCA_DMUS_BUFFER_COUNT (dxca::generated::id_space::kDmusBufferCount)
#define DXCA_ASIO_BUFFER_BASE (dxca::generated::id_space::kAsioBufferBase)
#define DXCA_ASIO_BUFFER_COUNT (dxca::generated::id_space::kAsioBufferCount)
#define DXCA_WASAPI_BUFFER_BASE (dxca::generated::id_space::kWasapiBufferBase)
#define DXCA_WASAPI_BUFFER_COUNT (dxca::generated::id_space::kWasapiBufferCount)
#define DXCA_SAPI_BUFFER_BASE (dxca::generated::id_space::kSapiBufferBase)
#define DXCA_SAPI_BUFFER_COUNT (dxca::generated::id_space::kSapiBufferCount)

// EFX / EAX Effects: pairwise-disjoint within [1, 63].
#define DXCA_OPENAL_EFFECT_BASE (dxca::generated::id_space::kOpenAlEffectBase)
#define DXCA_OPENAL_EFFECT_COUNT (dxca::generated::id_space::kOpenAlEffectCount)
#define DXCA_DSOUND_FX_EFFECT_BASE (dxca::generated::id_space::kDsoundFxEffectBase)
#define DXCA_DSOUND_FX_EFFECT_COUNT (dxca::generated::id_space::kDsoundFxEffectCount)
#define DXCA_DSOUND_EAX_EFFECT_BASE (dxca::generated::id_space::kDsoundEaxEffectBase)
#define DXCA_DSOUND_EAX_EFFECT_COUNT (dxca::generated::id_space::kDsoundEaxEffectCount)
#define DXCA_OPENAL_EAX20_EFFECT_ID (dxca::generated::id_space::kOpenAlEax20EffectId)
#define DXCA_OPENAL_EAX_EFFECT_BASE (dxca::generated::id_space::kOpenAlEaxEffectBase)
#define DXCA_OPENAL_EAX_EFFECT_COUNT (dxca::generated::id_space::kOpenAlEaxEffectCount)
#define DXCA_XAUDIO2_FX_EFFECT_ID (dxca::generated::id_space::kXAudio2FxEffectId)
#define DXCA_XAUDIO2_REVERB_EFFECT_ID (dxca::generated::id_space::kXAudio2ReverbEffectId)

// EFX Filters: exact pairwise-disjoint partition of [1, 63].
#define DXCA_OPENAL_FILTER_BASE (dxca::generated::id_space::kOpenAlFilterBase)
#define DXCA_OPENAL_FILTER_COUNT (dxca::generated::id_space::kOpenAlFilterCount)
#define DXCA_OPENAL_EAX_FILTER_BASE (dxca::generated::id_space::kOpenAlEaxFilterBase)
#define DXCA_OPENAL_EAX_FILTER_COUNT (dxca::generated::id_space::kOpenAlEaxFilterCount)
#define DXCA_DSOUND_EAX_FILTER_BASE (dxca::generated::id_space::kDsoundEaxFilterBase)
#define DXCA_DSOUND_EAX_FILTER_COUNT (dxca::generated::id_space::kDsoundEaxFilterCount)
#define DXCA_XAUDIO2_FILTER_BASE (dxca::generated::id_space::kXAudio2FilterBase)
#define DXCA_XAUDIO2_FILTER_COUNT (dxca::generated::id_space::kXAudio2FilterCount)

// AuxSlots: exact 1-based pairwise-disjoint partition of [1, 18].
#define DXCA_OPENAL_AUX_SLOT_BASE (dxca::generated::id_space::kOpenAlAuxSlotBase)
#define DXCA_OPENAL_AUX_SLOT_COUNT (dxca::generated::id_space::kOpenAlAuxSlotCount)
#define DXCA_OPENAL_EAX_AUX_SLOT_BASE (dxca::generated::id_space::kOpenAlEaxAuxSlotBase)
#define DXCA_OPENAL_EAX_AUX_SLOT_COUNT (dxca::generated::id_space::kOpenAlEaxAuxSlotCount)
#define DXCA_DSOUND_EAX_AUX_SLOT_BASE (dxca::generated::id_space::kDsoundEaxAuxSlotBase)
#define DXCA_DSOUND_EAX_AUX_SLOT_COUNT (dxca::generated::id_space::kDsoundEaxAuxSlotCount)
#define DXCA_DSOUND_FX_AUX_SLOT_BASE (dxca::generated::id_space::kDsoundFxAuxSlotBase)
#define DXCA_DSOUND_FX_AUX_SLOT_COUNT (dxca::generated::id_space::kDsoundFxAuxSlotCount)
#define DXCA_XAUDIO2_AUX_SLOT_BASE (dxca::generated::id_space::kXAudio2AuxSlotBase)
#define DXCA_XAUDIO2_AUX_SLOT_COUNT (dxca::generated::id_space::kXAudio2AuxSlotCount)
#define DXCA_XAUDIO2_REVERB_AUX_SLOT_ID (dxca::generated::id_space::kXAudio2AuxSlotBase)
#define DXCA_XAUDIO2_FX_AUX_SLOT_ID (dxca::generated::id_space::kXAudio2AuxSlotBase + 1u)
