// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-DS-1.1, F-WASAPI-1.1, F-XA2-1.1, F-OAL-1.1, F-ASIO-1.1, F-XACT-1.1 | lean: DxcaCore.DsoundRuntime, DxcaCore.WasapiGuards, DxcaCore.Xa2Guards, DxcaCore.FrontendGuards, DxcaCore.OpenAlGuards, DxcaCore.PeripheralGuards
// DO NOT EDIT BY HAND.
// Generated from formal/specs/abi_constants.toml by formal/generator/gen_abi_constants.py.
// Include after Windows SDK / PE headers with the matching DXCA_ABI_CHECK_<DOMAIN> macro defined.
#pragma once

#include <cstdint>

#ifdef DXCA_ABI_CHECK_DSOUND
static_assert(static_cast<std::uint64_t>(DSBCAPS_PRIMARYBUFFER) == 1ull,
              "Lean ABI constant mismatch for DSBCAPS_PRIMARYBUFFER (expected 1)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_STATIC) == 2ull,
              "Lean ABI constant mismatch for DSBCAPS_STATIC (expected 2)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_LOCHARDWARE) == 4ull,
              "Lean ABI constant mismatch for DSBCAPS_LOCHARDWARE (expected 4)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_LOCSOFTWARE) == 8ull,
              "Lean ABI constant mismatch for DSBCAPS_LOCSOFTWARE (expected 8)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_CTRL3D) == 0x0010ull,
              "Lean ABI constant mismatch for DSBCAPS_CTRL3D (expected 0x0010)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_CTRLFREQUENCY) == 0x0020ull,
              "Lean ABI constant mismatch for DSBCAPS_CTRLFREQUENCY (expected 0x0020)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_CTRLPAN) == 0x0040ull,
              "Lean ABI constant mismatch for DSBCAPS_CTRLPAN (expected 0x0040)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_CTRLVOLUME) == 0x0080ull,
              "Lean ABI constant mismatch for DSBCAPS_CTRLVOLUME (expected 0x0080)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_CTRLPOSITIONNOTIFY) == 0x0100ull,
              "Lean ABI constant mismatch for DSBCAPS_CTRLPOSITIONNOTIFY (expected 0x0100)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_CTRLFX) == 0x0200ull,
              "Lean ABI constant mismatch for DSBCAPS_CTRLFX (expected 0x0200)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_STICKYFOCUS) == 0x4000ull,
              "Lean ABI constant mismatch for DSBCAPS_STICKYFOCUS (expected 0x4000)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_GLOBALFOCUS) == 0x8000ull,
              "Lean ABI constant mismatch for DSBCAPS_GLOBALFOCUS (expected 0x8000)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_GETCURRENTPOSITION2) == 0x10000ull,
              "Lean ABI constant mismatch for DSBCAPS_GETCURRENTPOSITION2 (expected 0x10000)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_MUTE3DATMAXDISTANCE) == 0x20000ull,
              "Lean ABI constant mismatch for DSBCAPS_MUTE3DATMAXDISTANCE (expected 0x20000)");
static_assert(static_cast<std::uint64_t>(DSBCAPS_LOCDEFER) == 0x40000ull,
              "Lean ABI constant mismatch for DSBCAPS_LOCDEFER (expected 0x40000)");
static_assert(static_cast<std::uint64_t>((DSBCAPS_STATIC | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_CTRLFX | DSBCAPS_STICKYFOCUS | DSBCAPS_GLOBALFOCUS | DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_MUTE3DATMAXDISTANCE | DSBCAPS_LOCDEFER)) == 0x7C322ull,
              "Lean ABI constant mismatch for DSBCAPS_PRIMARY_ILLEGAL (expected 0x7C322)");
static_assert(static_cast<std::uint64_t>((DSBCAPS_LOCHARDWARE | DSBCAPS_LOCSOFTWARE)) == 12ull,
              "Lean ABI constant mismatch for DSBCAPS_LOC_BOTH (expected 12)");
static_assert(static_cast<std::uint64_t>((DSBCAPS_CTRL3D | DSBCAPS_CTRLPAN)) == 0x0050ull,
              "Lean ABI constant mismatch for DSBCAPS_CTRL3D_AND_PAN (expected 0x0050)");
static_assert(static_cast<std::uint64_t>((DSBCAPS_STATIC | DSBCAPS_LOCHARDWARE)) == 6ull,
              "Lean ABI constant mismatch for DSBCAPS_STATIC_OR_LOCHARDWARE (expected 6)");
static_assert(static_cast<std::uint64_t>(DSBPLAY_LOOPING) == 1ull,
              "Lean ABI constant mismatch for DSBPLAY_LOOPING (expected 1)");
static_assert(static_cast<std::uint64_t>(DSBPLAY_LOCHARDWARE) == 2ull,
              "Lean ABI constant mismatch for DSBPLAY_LOCHARDWARE (expected 2)");
static_assert(static_cast<std::uint64_t>(DSBPLAY_LOCSOFTWARE) == 4ull,
              "Lean ABI constant mismatch for DSBPLAY_LOCSOFTWARE (expected 4)");
static_assert(static_cast<std::uint64_t>((DSBPLAY_LOCHARDWARE | DSBPLAY_LOCSOFTWARE)) == 6ull,
              "Lean ABI constant mismatch for DSBPLAY_LOC_BOTH (expected 6)");
static_assert(static_cast<std::uint64_t>((DSBPLAY_TERMINATEBY_TIME | DSBPLAY_TERMINATEBY_DISTANCE | DSBPLAY_TERMINATEBY_PRIORITY)) == 0x0038ull,
              "Lean ABI constant mismatch for DSBPLAY_TERMINATEBY_MASK (expected 0x0038)");
static_assert(static_cast<std::uint64_t>((DSBPLAY_LOOPING | DSBPLAY_LOCHARDWARE | DSBPLAY_LOCSOFTWARE | DSBPLAY_TERMINATEBY_TIME | DSBPLAY_TERMINATEBY_DISTANCE | DSBPLAY_TERMINATEBY_PRIORITY)) == 0x003Full,
              "Lean ABI constant mismatch for DSBPLAY_ALL_VALID (expected 0x003F)");
static_assert(static_cast<std::uint64_t>(DSBSTATUS_PLAYING) == 1ull,
              "Lean ABI constant mismatch for DSBSTATUS_PLAYING (expected 1)");
static_assert(static_cast<std::uint64_t>(DSBSTATUS_LOOPING) == 4ull,
              "Lean ABI constant mismatch for DSBSTATUS_LOOPING (expected 4)");
static_assert(static_cast<std::uint64_t>((DSBSTATUS_PLAYING | DSBSTATUS_LOOPING)) == 5ull,
              "Lean ABI constant mismatch for DSBSTATUS_PLAYING_LOOPING (expected 5)");
static_assert(static_cast<std::uint64_t>(DSBLOCK_FROMWRITECURSOR) == 1ull,
              "Lean ABI constant mismatch for DSBLOCK_FROMWRITECURSOR (expected 1)");
static_assert(static_cast<std::uint64_t>(DSBLOCK_ENTIREBUFFER) == 2ull,
              "Lean ABI constant mismatch for DSBLOCK_ENTIREBUFFER (expected 2)");
static_assert(static_cast<std::uint64_t>((DSBLOCK_FROMWRITECURSOR | DSBLOCK_ENTIREBUFFER)) == 3ull,
              "Lean ABI constant mismatch for DSBLOCK_VALID_MASK (expected 3)");
static_assert(static_cast<std::uint64_t>(DSBSIZE_MIN) == 4ull,
              "Lean ABI constant mismatch for DSBSIZE_MIN (expected 4)");
static_assert(static_cast<std::uint64_t>(DSBSIZE_MAX) == 0xFFFFFFFull,
              "Lean ABI constant mismatch for DSBSIZE_MAX (expected 0xFFFFFFF)");
static_assert(static_cast<std::uint64_t>(DSBSIZE_FX_MIN) == 0x0096ull,
              "Lean ABI constant mismatch for DSBSIZE_FX_MIN_MS (expected 0x0096)");
static_assert(static_cast<std::uint64_t>(DSBFREQUENCY_MIN) == 0x0064ull,
              "Lean ABI constant mismatch for DSBFREQUENCY_MIN (expected 0x0064)");
static_assert(static_cast<std::uint64_t>(200000u) == 0x30D40ull,
              "Lean ABI constant mismatch for DSBFREQUENCY_MAX_DX8 (expected 0x30D40)");
static_assert(static_cast<std::uint64_t>(static_cast<DWORD>(DSBPN_OFFSETSTOP)) == 0xFFFFFFFFull,
              "Lean ABI constant mismatch for DSBPN_OFFSETSTOP (expected 0xFFFFFFFF)");
static_assert(static_cast<std::uint64_t>(DSSCL_NORMAL) == 1ull,
              "Lean ABI constant mismatch for DSSCL_NORMAL (expected 1)");
static_assert(static_cast<std::uint64_t>(DSSCL_PRIORITY) == 2ull,
              "Lean ABI constant mismatch for DSSCL_PRIORITY (expected 2)");
static_assert(static_cast<std::uint64_t>(DSSCL_EXCLUSIVE) == 3ull,
              "Lean ABI constant mismatch for DSSCL_EXCLUSIVE (expected 3)");
static_assert(static_cast<std::uint64_t>(DSSCL_WRITEPRIMARY) == 4ull,
              "Lean ABI constant mismatch for DSSCL_WRITEPRIMARY (expected 4)");
static_assert(static_cast<std::uint64_t>(DS3D_IMMEDIATE) == 0ull,
              "Lean ABI constant mismatch for DS3D_IMMEDIATE (expected 0)");
static_assert(static_cast<std::uint64_t>(DS3D_DEFERRED) == 1ull,
              "Lean ABI constant mismatch for DS3D_DEFERRED (expected 1)");
static_assert(static_cast<std::uint64_t>(DS3DMODE_NORMAL) == 0ull,
              "Lean ABI constant mismatch for DS3DMODE_NORMAL (expected 0)");
static_assert(static_cast<std::uint64_t>(DS3DMODE_HEADRELATIVE) == 1ull,
              "Lean ABI constant mismatch for DS3DMODE_HEADRELATIVE (expected 1)");
static_assert(static_cast<std::uint64_t>(DS3DMODE_DISABLE) == 2ull,
              "Lean ABI constant mismatch for DS3DMODE_DISABLE (expected 2)");
static_assert(static_cast<std::uint64_t>(DSFX_LOCHARDWARE) == 1ull,
              "Lean ABI constant mismatch for DSFX_LOCHARDWARE (expected 1)");
static_assert(static_cast<std::uint64_t>(DSFX_LOCSOFTWARE) == 2ull,
              "Lean ABI constant mismatch for DSFX_LOCSOFTWARE (expected 2)");
static_assert(static_cast<std::uint64_t>(DSCBCAPS_WAVEMAPPED) == 0x80000000ull,
              "Lean ABI constant mismatch for DSCBCAPS_WAVEMAPPED (expected 0x80000000)");
static_assert(static_cast<std::uint64_t>(DSCBCAPS_CTRLFX) == 0x0200ull,
              "Lean ABI constant mismatch for DSCBCAPS_CTRLFX (expected 0x0200)");
static_assert(static_cast<std::uint64_t>(DSCBLOCK_ENTIREBUFFER) == 1ull,
              "Lean ABI constant mismatch for DSCBLOCK_ENTIREBUFFER (expected 1)");
static_assert(static_cast<std::uint64_t>(DSCBSTART_LOOPING) == 1ull,
              "Lean ABI constant mismatch for DSCBSTART_LOOPING (expected 1)");
static_assert(static_cast<std::uint64_t>(DSCBSTATUS_CAPTURING) == 1ull,
              "Lean ABI constant mismatch for DSCBSTATUS_CAPTURING (expected 1)");
static_assert(static_cast<std::uint64_t>(DSCBSTATUS_LOOPING) == 2ull,
              "Lean ABI constant mismatch for DSCBSTATUS_LOOPING (expected 2)");
static_assert(static_cast<std::uint64_t>((DSCBSTATUS_CAPTURING | DSCBSTATUS_LOOPING)) == 3ull,
              "Lean ABI constant mismatch for DSCBSTATUS_CAPTURING_LOOPING (expected 3)");
static_assert(static_cast<std::uint64_t>(DSSPEAKER_5POINT1_SURROUND) == 9ull,
              "Lean ABI constant mismatch for DSSPEAKER_5POINT1_SURROUND (expected 9)");
static_assert(static_cast<std::uint64_t>(DSSPEAKER_GEOMETRY_MIN) == 5ull,
              "Lean ABI constant mismatch for DSSPEAKER_GEOMETRY_MIN (expected 5)");
static_assert(static_cast<std::uint64_t>(DSSPEAKER_GEOMETRY_MAX) == 0x00B4ull,
              "Lean ABI constant mismatch for DSSPEAKER_GEOMETRY_MAX (expected 0x00B4)");
#endif  // DXCA_ABI_CHECK_DSOUND

#ifdef DXCA_ABI_CHECK_KSMEDIA
static_assert(static_cast<std::uint64_t>(SPEAKER_FRONT_CENTER) == 4ull,
              "Lean ABI constant mismatch for SPEAKER_MASK_MONO (expected 4)");
static_assert(static_cast<std::uint64_t>((SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT)) == 3ull,
              "Lean ABI constant mismatch for SPEAKER_MASK_STEREO (expected 3)");
static_assert(static_cast<std::uint64_t>((SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT)) == 0x0033ull,
              "Lean ABI constant mismatch for SPEAKER_MASK_QUAD (expected 0x0033)");
static_assert(static_cast<std::uint64_t>((SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT)) == 0x003Full,
              "Lean ABI constant mismatch for SPEAKER_MASK_5POINT1 (expected 0x003F)");
static_assert(static_cast<std::uint64_t>((SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT | SPEAKER_BACK_CENTER)) == 0x013Full,
              "Lean ABI constant mismatch for SPEAKER_MASK_6POINT1 (expected 0x013F)");
static_assert(static_cast<std::uint64_t>((SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT | SPEAKER_FRONT_CENTER | SPEAKER_LOW_FREQUENCY | SPEAKER_BACK_LEFT | SPEAKER_BACK_RIGHT | SPEAKER_SIDE_LEFT | SPEAKER_SIDE_RIGHT)) == 0x063Full,
              "Lean ABI constant mismatch for SPEAKER_MASK_7POINT1 (expected 0x063F)");
static_assert(static_cast<std::uint64_t>(WAVE_FORMAT_PCM) == 1ull,
              "Lean ABI constant mismatch for WAVE_FORMAT_PCM (expected 1)");
static_assert(static_cast<std::uint64_t>(WAVE_FORMAT_ADPCM) == 2ull,
              "Lean ABI constant mismatch for WAVE_FORMAT_ADPCM (expected 2)");
static_assert(static_cast<std::uint64_t>(WAVE_FORMAT_IEEE_FLOAT) == 3ull,
              "Lean ABI constant mismatch for WAVE_FORMAT_IEEE_FLOAT (expected 3)");
static_assert(static_cast<std::uint64_t>(WAVE_FORMAT_EXTENSIBLE) == 0xFFFEull,
              "Lean ABI constant mismatch for WAVE_FORMAT_EXTENSIBLE (expected 0xFFFE)");
#endif  // DXCA_ABI_CHECK_KSMEDIA

#ifdef DXCA_ABI_CHECK_X3DAUDIO
static_assert(static_cast<std::uint64_t>(X3DAUDIO_CALCULATE_MATRIX) == 1ull,
              "Lean ABI constant mismatch for X3DAUDIO_CALCULATE_MATRIX (expected 1)");
static_assert(static_cast<std::uint64_t>(X3DAUDIO_CALCULATE_DELAY) == 2ull,
              "Lean ABI constant mismatch for X3DAUDIO_CALCULATE_DELAY (expected 2)");
static_assert(static_cast<std::uint64_t>(X3DAUDIO_CALCULATE_LPF_DIRECT) == 4ull,
              "Lean ABI constant mismatch for X3DAUDIO_CALCULATE_LPF_DIRECT (expected 4)");
static_assert(static_cast<std::uint64_t>(X3DAUDIO_CALCULATE_LPF_REVERB) == 8ull,
              "Lean ABI constant mismatch for X3DAUDIO_CALCULATE_LPF_REVERB (expected 8)");
static_assert(static_cast<std::uint64_t>(X3DAUDIO_CALCULATE_REVERB) == 0x0010ull,
              "Lean ABI constant mismatch for X3DAUDIO_CALCULATE_REVERB (expected 0x0010)");
static_assert(static_cast<std::uint64_t>(X3DAUDIO_CALCULATE_DOPPLER) == 0x0020ull,
              "Lean ABI constant mismatch for X3DAUDIO_CALCULATE_DOPPLER (expected 0x0020)");
static_assert(static_cast<std::uint64_t>(X3DAUDIO_CALCULATE_EMITTER_ANGLE) == 0x0040ull,
              "Lean ABI constant mismatch for X3DAUDIO_CALCULATE_EMITTER_ANGLE (expected 0x0040)");
static_assert(static_cast<std::uint64_t>(X3DAUDIO_CALCULATE_ZEROCENTER) == 0x10000ull,
              "Lean ABI constant mismatch for X3DAUDIO_CALCULATE_ZEROCENTER (expected 0x10000)");
static_assert(static_cast<std::uint64_t>(X3DAUDIO_CALCULATE_REDIRECT_TO_LFE) == 0x20000ull,
              "Lean ABI constant mismatch for X3DAUDIO_CALCULATE_REDIRECT_TO_LFE (expected 0x20000)");
#endif  // DXCA_ABI_CHECK_X3DAUDIO

#ifdef DXCA_ABI_CHECK_XAUDIO2
static_assert(static_cast<std::uint64_t>(0x0002u) == 2ull,
              "Lean ABI constant mismatch for XAUDIO2_VOICE_NOPITCH (expected 2)");
static_assert(static_cast<std::uint64_t>(0x0004u) == 4ull,
              "Lean ABI constant mismatch for XAUDIO2_VOICE_NOSRC (expected 4)");
static_assert(static_cast<std::uint64_t>(254u) == 0x00FEull,
              "Lean ABI constant mismatch for XAUDIO2_MAX_LOOP_COUNT (expected 0x00FE)");
static_assert(static_cast<std::uint64_t>(255u) == 0x00FFull,
              "Lean ABI constant mismatch for XAUDIO2_LOOP_INFINITE (expected 0x00FF)");
static_assert(static_cast<std::uint64_t>(64u) == 0x0040ull,
              "Lean ABI constant mismatch for XAUDIO2_MAX_AUDIO_CHANNELS (expected 0x0040)");
static_assert(static_cast<std::uint64_t>(1000u) == 0x03E8ull,
              "Lean ABI constant mismatch for XAUDIO2_MIN_SAMPLE_RATE (expected 0x03E8)");
static_assert(static_cast<std::uint64_t>(200000u) == 0x30D40ull,
              "Lean ABI constant mismatch for XAUDIO2_MAX_SAMPLE_RATE (expected 0x30D40)");
#endif  // DXCA_ABI_CHECK_XAUDIO2

#ifdef DXCA_ABI_CHECK_OPENAL
static_assert(static_cast<std::uint64_t>(AL_INITIAL) == 0x1011ull,
              "Lean ABI constant mismatch for AL_INITIAL (expected 0x1011)");
static_assert(static_cast<std::uint64_t>(AL_PLAYING) == 0x1012ull,
              "Lean ABI constant mismatch for AL_PLAYING (expected 0x1012)");
static_assert(static_cast<std::uint64_t>(AL_PAUSED) == 0x1013ull,
              "Lean ABI constant mismatch for AL_PAUSED (expected 0x1013)");
static_assert(static_cast<std::uint64_t>(AL_STOPPED) == 0x1014ull,
              "Lean ABI constant mismatch for AL_STOPPED (expected 0x1014)");
static_assert(static_cast<std::uint64_t>(AL_INVERSE_DISTANCE) == 0xD001ull,
              "Lean ABI constant mismatch for AL_INVERSE_DISTANCE (expected 0xD001)");
static_assert(static_cast<std::uint64_t>(AL_INVERSE_DISTANCE_CLAMPED) == 0xD002ull,
              "Lean ABI constant mismatch for AL_INVERSE_DISTANCE_CLAMPED (expected 0xD002)");
static_assert(static_cast<std::uint64_t>(AL_LINEAR_DISTANCE) == 0xD003ull,
              "Lean ABI constant mismatch for AL_LINEAR_DISTANCE (expected 0xD003)");
static_assert(static_cast<std::uint64_t>(AL_LINEAR_DISTANCE_CLAMPED) == 0xD004ull,
              "Lean ABI constant mismatch for AL_LINEAR_DISTANCE_CLAMPED (expected 0xD004)");
static_assert(static_cast<std::uint64_t>(AL_EXPONENT_DISTANCE) == 0xD005ull,
              "Lean ABI constant mismatch for AL_EXPONENT_DISTANCE (expected 0xD005)");
static_assert(static_cast<std::uint64_t>(AL_EXPONENT_DISTANCE_CLAMPED) == 0xD006ull,
              "Lean ABI constant mismatch for AL_EXPONENT_DISTANCE_CLAMPED (expected 0xD006)");
static_assert(static_cast<std::uint64_t>(ALC_BYTE_SOFT) == 0x1400ull,
              "Lean ABI constant mismatch for ALC_BYTE_SOFT (expected 0x1400)");
static_assert(static_cast<std::uint64_t>(ALC_FLOAT_SOFT) == 0x1406ull,
              "Lean ABI constant mismatch for ALC_FLOAT_SOFT (expected 0x1406)");
static_assert(static_cast<std::uint64_t>(ALC_MONO_SOFT) == 0x1500ull,
              "Lean ABI constant mismatch for ALC_MONO_SOFT (expected 0x1500)");
static_assert(static_cast<std::uint64_t>(ALC_STEREO_SOFT) == 0x1501ull,
              "Lean ABI constant mismatch for ALC_STEREO_SOFT (expected 0x1501)");
static_assert(static_cast<std::uint64_t>(ALC_QUAD_SOFT) == 0x1503ull,
              "Lean ABI constant mismatch for ALC_QUAD_SOFT (expected 0x1503)");
static_assert(static_cast<std::uint64_t>(ALC_5POINT1_SOFT) == 0x1504ull,
              "Lean ABI constant mismatch for ALC_5POINT1_SOFT (expected 0x1504)");
static_assert(static_cast<std::uint64_t>(ALC_6POINT1_SOFT) == 0x1505ull,
              "Lean ABI constant mismatch for ALC_6POINT1_SOFT (expected 0x1505)");
static_assert(static_cast<std::uint64_t>(ALC_7POINT1_SOFT) == 0x1506ull,
              "Lean ABI constant mismatch for ALC_7POINT1_SOFT (expected 0x1506)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_NULL) == 0ull,
              "Lean ABI constant mismatch for AL_EFFECT_NULL (expected 0)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_REVERB) == 1ull,
              "Lean ABI constant mismatch for AL_EFFECT_REVERB (expected 1)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_CHORUS) == 2ull,
              "Lean ABI constant mismatch for AL_EFFECT_CHORUS (expected 2)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_DISTORTION) == 3ull,
              "Lean ABI constant mismatch for AL_EFFECT_DISTORTION (expected 3)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_ECHO) == 4ull,
              "Lean ABI constant mismatch for AL_EFFECT_ECHO (expected 4)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_FLANGER) == 5ull,
              "Lean ABI constant mismatch for AL_EFFECT_FLANGER (expected 5)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_FREQUENCY_SHIFTER) == 6ull,
              "Lean ABI constant mismatch for AL_EFFECT_FREQUENCY_SHIFTER (expected 6)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_VOCAL_MORPHER) == 7ull,
              "Lean ABI constant mismatch for AL_EFFECT_VOCAL_MORPHER (expected 7)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_PITCH_SHIFTER) == 8ull,
              "Lean ABI constant mismatch for AL_EFFECT_PITCH_SHIFTER (expected 8)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_RING_MODULATOR) == 9ull,
              "Lean ABI constant mismatch for AL_EFFECT_RING_MODULATOR (expected 9)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_AUTOWAH) == 10ull,
              "Lean ABI constant mismatch for AL_EFFECT_AUTOWAH (expected 10)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_COMPRESSOR) == 11ull,
              "Lean ABI constant mismatch for AL_EFFECT_COMPRESSOR (expected 11)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_EQUALIZER) == 12ull,
              "Lean ABI constant mismatch for AL_EFFECT_EQUALIZER (expected 12)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_EAXREVERB) == 0x8000ull,
              "Lean ABI constant mismatch for AL_EFFECT_EAXREVERB (expected 0x8000)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT) == 0x9000ull,
              "Lean ABI constant mismatch for AL_EFFECT_DEDICATED_LFE (expected 0x9000)");
static_assert(static_cast<std::uint64_t>(AL_EFFECT_DEDICATED_DIALOGUE) == 0x9001ull,
              "Lean ABI constant mismatch for AL_EFFECT_DEDICATED_DIALOGUE (expected 0x9001)");
#endif  // DXCA_ABI_CHECK_OPENAL

#ifdef DXCA_ABI_CHECK_ASIO
static_assert(static_cast<std::uint64_t>(dxca::asio::kAsioFutureSetIoFormat) == 0x23111961ull,
              "Lean ABI constant mismatch for ASIO_FUTURE_SET_IO_FORMAT (expected 0x23111961)");
static_assert(static_cast<std::uint64_t>(dxca::asio::kAsioFutureGetIoFormat) == 0x23111983ull,
              "Lean ABI constant mismatch for ASIO_FUTURE_GET_IO_FORMAT (expected 0x23111983)");
static_assert(static_cast<std::uint64_t>(dxca::asio::kAsioFutureCanDoIoFormat) == 0x23112004ull,
              "Lean ABI constant mismatch for ASIO_FUTURE_CAN_DO_IO_FORMAT (expected 0x23112004)");
#endif  // DXCA_ABI_CHECK_ASIO

#ifdef DXCA_ABI_CHECK_XACT
static_assert(static_cast<std::uint64_t>(0xFFFFu) == 0xFFFFull,
              "Lean ABI constant mismatch for XACTINDEX_INVALID (expected 0xFFFF)");
#endif  // DXCA_ABI_CHECK_XACT
