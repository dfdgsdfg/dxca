// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BRG-1.4, F-OAL-1.1, F-DS-1.1, F-WASAPI-1.1, F-XA2-1.2, F-XACT-1.1, F-ASIO-1.1, F-SAPI-1.1, F-DMUS-1.1 | lean: DxcaCore.IdSpace, DxcaCore.OpenAlAndDspBounds
#pragma once

#include <stdint.h>

// Single-source-of-truth (SSOT) global resource ID partitioning across all dxca PE frontends
// sharing a single Unix AudioSession / MixerRt instance.
//
// Formally proved pairwise-disjoint and strictly within [1, kMax) in
// formal/lean/DxcaCore/IdSpace.lean.

#define DXCA_ID_MAX_VOICES 256u
#define DXCA_ID_MAX_BUFFERS 4096u
#define DXCA_ID_MAX_VOICE_QUEUE 128u
#define DXCA_ID_MAX_EFX_EFFECTS 64u
#define DXCA_ID_MAX_EFX_FILTERS 64u
#define DXCA_ID_MAX_AUX_SLOTS 4u

// Voices: exact pairwise-disjoint partition of [1, 255] (sum = 255).
#define DXCA_OPENAL_VOICE_BASE 1u
#define DXCA_OPENAL_VOICE_COUNT 64u     // [1, 64]
#define DXCA_DSOUND_VOICE_BASE 65u
#define DXCA_DSOUND_VOICE_COUNT 64u     // [65, 128]
#define DXCA_XAUDIO2_VOICE_BASE 129u
#define DXCA_XAUDIO2_VOICE_COUNT 64u    // [129, 192]
#define DXCA_XACT_VOICE_BASE 193u
#define DXCA_XACT_VOICE_COUNT 32u       // [193, 224]
#define DXCA_WASAPI_VOICE_BASE 225u
#define DXCA_WASAPI_VOICE_COUNT 16u     // [225, 240]
#define DXCA_SAPI_VOICE_BASE 241u
#define DXCA_SAPI_VOICE_COUNT 7u        // [241, 247]
#define DXCA_ASIO_VOICE_BASE 248u
#define DXCA_ASIO_VOICE_COUNT 6u        // [248, 253]
#define DXCA_DMUS_VOICE_BASE 254u
#define DXCA_DMUS_VOICE_COUNT 2u        // [254, 255]

// Buffers: exact pairwise-disjoint partition of [1, 4095] (sum = 4095).
#define DXCA_OPENAL_BUFFER_BASE 1u
#define DXCA_OPENAL_BUFFER_COUNT 1535u   // [1, 1535]
#define DXCA_DSOUND_BUFFER_BASE 1536u
#define DXCA_DSOUND_BUFFER_COUNT 512u    // [1536, 2047]
#define DXCA_XAUDIO2_BUFFER_BASE 2048u
#define DXCA_XAUDIO2_BUFFER_COUNT 1504u  // [2048, 3551]
#define DXCA_XACT_BUFFER_BASE 3552u
#define DXCA_XACT_BUFFER_COUNT 200u      // [3552, 3751]
#define DXCA_DMUS_BUFFER_BASE 3752u
#define DXCA_DMUS_BUFFER_COUNT 8u        // [3752, 3759]
#define DXCA_ASIO_BUFFER_BASE 3760u
#define DXCA_ASIO_BUFFER_COUNT 40u       // [3760, 3799] (ASIO uses 32-slot pool [3760, 3791])
#define DXCA_WASAPI_BUFFER_BASE 3800u
#define DXCA_WASAPI_BUFFER_COUNT 232u    // [3800, 4031]
#define DXCA_SAPI_BUFFER_BASE 4032u
#define DXCA_SAPI_BUFFER_COUNT 64u       // [4032, 4095] (SAPI uses 32-slot ring [4032, 4063])

// EFX / EAX Effects: pairwise-disjoint within [1, 63].
#define DXCA_OPENAL_EFFECT_BASE 1u
#define DXCA_OPENAL_EFFECT_COUNT 51u      // [1, 51]
#define DXCA_DSOUND_FX_EFFECT_BASE 52u
#define DXCA_DSOUND_FX_EFFECT_COUNT 4u    // [52, 55] (DirectSound SetFX 4 slots)
#define DXCA_DSOUND_EAX_EFFECT_BASE 56u
#define DXCA_DSOUND_EAX_EFFECT_COUNT 4u   // [56, 59] (EAX 4.0/5.0 4 slots)
#define DXCA_OPENAL_EAX20_EFFECT_ID 60u   // [60, 60]
#define DXCA_XAUDIO2_FX_EFFECT_ID 61u     // [61, 61]
#define DXCA_XAUDIO2_REVERB_EFFECT_ID 62u // [62, 62]

// EFX Filters: exact pairwise-disjoint partition of [1, 63] (sum = 63).
#define DXCA_OPENAL_FILTER_BASE 1u
#define DXCA_OPENAL_FILTER_COUNT 47u   // [1, 47]
#define DXCA_XAUDIO2_FILTER_BASE 48u
#define DXCA_XAUDIO2_FILTER_COUNT 16u  // [48, 63]
