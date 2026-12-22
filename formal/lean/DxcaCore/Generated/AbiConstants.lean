/-!
# Generated External Windows SDK / Khronos PE ABI Constants (`DxcaCore.Generated.AbiConstants`)

DO NOT EDIT BY HAND.
Generated from `formal/specs/abi_constants.toml` by `formal/generator/gen_abi_constants.py`.
Every SDK-backed constant is compile-time `static_assert`-verified against real Windows SDK /
PE headers via `src/dxca/generated/abi_constants_check.generated.hpp`.
-/

namespace DxcaCore.Generated.AbiConstants

/-! ## dsound -/
abbrev DSBCAPS_PRIMARYBUFFER : Nat := 1
abbrev DSBCAPS_STATIC : Nat := 2
abbrev DSBCAPS_LOCHARDWARE : Nat := 4
abbrev DSBCAPS_LOCSOFTWARE : Nat := 8
abbrev DSBCAPS_CTRL3D : Nat := 0x0010
abbrev DSBCAPS_CTRLFREQUENCY : Nat := 0x0020
abbrev DSBCAPS_CTRLPAN : Nat := 0x0040
abbrev DSBCAPS_CTRLVOLUME : Nat := 0x0080
abbrev DSBCAPS_CTRLPOSITIONNOTIFY : Nat := 0x0100
abbrev DSBCAPS_CTRLFX : Nat := 0x0200
abbrev DSBCAPS_STICKYFOCUS : Nat := 0x4000
abbrev DSBCAPS_GLOBALFOCUS : Nat := 0x8000
abbrev DSBCAPS_GETCURRENTPOSITION2 : Nat := 0x10000
abbrev DSBCAPS_MUTE3DATMAXDISTANCE : Nat := 0x20000
abbrev DSBCAPS_LOCDEFER : Nat := 0x40000
abbrev DSBCAPS_PRIMARY_ILLEGAL : Nat := 0x7C322
abbrev DSBCAPS_LOC_BOTH : Nat := 12
abbrev DSBCAPS_CTRL3D_AND_PAN : Nat := 0x0050
abbrev DSBCAPS_STATIC_OR_LOCHARDWARE : Nat := 6
abbrev DSBPLAY_LOOPING : Nat := 1
abbrev DSBPLAY_LOCHARDWARE : Nat := 2
abbrev DSBPLAY_LOCSOFTWARE : Nat := 4
abbrev DSBPLAY_LOC_BOTH : Nat := 6
abbrev DSBPLAY_TERMINATEBY_MASK : Nat := 0x0038
abbrev DSBPLAY_ALL_VALID : Nat := 0x003F
abbrev DSBSTATUS_PLAYING : Nat := 1
abbrev DSBSTATUS_LOOPING : Nat := 4
abbrev DSBSTATUS_PLAYING_LOOPING : Nat := 5
abbrev DSBLOCK_FROMWRITECURSOR : Nat := 1
abbrev DSBLOCK_ENTIREBUFFER : Nat := 2
abbrev DSBLOCK_VALID_MASK : Nat := 3
abbrev DSBSIZE_MIN : Nat := 4
abbrev DSBSIZE_MAX : Nat := 0xFFFFFFF
abbrev DSBSIZE_FX_MIN_MS : Nat := 0x0096
abbrev DSBFREQUENCY_MIN : Nat := 0x0064
abbrev DSBFREQUENCY_MAX_DX8 : Nat := 0x30D40
abbrev DSBPN_OFFSETSTOP : Nat := 0xFFFFFFFF
abbrev DSSCL_NORMAL : Nat := 1
abbrev DSSCL_PRIORITY : Nat := 2
abbrev DSSCL_EXCLUSIVE : Nat := 3
abbrev DSSCL_WRITEPRIMARY : Nat := 4
abbrev DS3D_IMMEDIATE : Nat := 0
abbrev DS3D_DEFERRED : Nat := 1
abbrev DS3DMODE_NORMAL : Nat := 0
abbrev DS3DMODE_HEADRELATIVE : Nat := 1
abbrev DS3DMODE_DISABLE : Nat := 2
abbrev DSFX_LOCHARDWARE : Nat := 1
abbrev DSFX_LOCSOFTWARE : Nat := 2
abbrev DSCBCAPS_WAVEMAPPED : Nat := 0x80000000
abbrev DSCBCAPS_CTRLFX : Nat := 0x0200
abbrev DSCBLOCK_ENTIREBUFFER : Nat := 1
abbrev DSCBSTART_LOOPING : Nat := 1
abbrev DSCBSTATUS_CAPTURING : Nat := 1
abbrev DSCBSTATUS_LOOPING : Nat := 2
abbrev DSCBSTATUS_CAPTURING_LOOPING : Nat := 3
abbrev DSSPEAKER_5POINT1_SURROUND : Nat := 9
abbrev DSSPEAKER_GEOMETRY_MIN : Nat := 5
abbrev DSSPEAKER_GEOMETRY_MAX : Nat := 0x00B4

/-! ## ksmedia -/
abbrev SPEAKER_MASK_MONO : Nat := 4
abbrev SPEAKER_MASK_STEREO : Nat := 3
abbrev SPEAKER_MASK_QUAD : Nat := 0x0033
abbrev SPEAKER_MASK_5POINT1 : Nat := 0x003F
abbrev SPEAKER_MASK_6POINT1 : Nat := 0x013F
abbrev SPEAKER_MASK_7POINT1 : Nat := 0x063F
abbrev WAVE_FORMAT_PCM : Nat := 1
abbrev WAVE_FORMAT_ADPCM : Nat := 2
abbrev WAVE_FORMAT_IEEE_FLOAT : Nat := 3
abbrev WAVE_FORMAT_EXTENSIBLE : Nat := 0xFFFE

/-! ## x3daudio -/
abbrev X3DAUDIO_CALCULATE_MATRIX : Nat := 1
abbrev X3DAUDIO_CALCULATE_DELAY : Nat := 2
abbrev X3DAUDIO_CALCULATE_LPF_DIRECT : Nat := 4
abbrev X3DAUDIO_CALCULATE_LPF_REVERB : Nat := 8
abbrev X3DAUDIO_CALCULATE_REVERB : Nat := 0x0010
abbrev X3DAUDIO_CALCULATE_DOPPLER : Nat := 0x0020
abbrev X3DAUDIO_CALCULATE_EMITTER_ANGLE : Nat := 0x0040
abbrev X3DAUDIO_CALCULATE_ZEROCENTER : Nat := 0x10000
abbrev X3DAUDIO_CALCULATE_REDIRECT_TO_LFE : Nat := 0x20000

/-! ## xaudio2 -/
abbrev XAUDIO2_VOICE_NOPITCH : Nat := 2
abbrev XAUDIO2_VOICE_NOSRC : Nat := 4
abbrev XAUDIO2_MAX_LOOP_COUNT : Nat := 0x00FE
abbrev XAUDIO2_LOOP_INFINITE : Nat := 0x00FF
abbrev XAUDIO2_MAX_AUDIO_CHANNELS : Nat := 0x0040
abbrev XAUDIO2_MIN_SAMPLE_RATE : Nat := 0x03E8
abbrev XAUDIO2_MAX_SAMPLE_RATE : Nat := 0x30D40

/-! ## openal -/
abbrev AL_INITIAL : Nat := 0x1011
abbrev AL_PLAYING : Nat := 0x1012
abbrev AL_PAUSED : Nat := 0x1013
abbrev AL_STOPPED : Nat := 0x1014
abbrev AL_INVERSE_DISTANCE : Nat := 0xD001
abbrev AL_INVERSE_DISTANCE_CLAMPED : Nat := 0xD002
abbrev AL_LINEAR_DISTANCE : Nat := 0xD003
abbrev AL_LINEAR_DISTANCE_CLAMPED : Nat := 0xD004
abbrev AL_EXPONENT_DISTANCE : Nat := 0xD005
abbrev AL_EXPONENT_DISTANCE_CLAMPED : Nat := 0xD006
abbrev ALC_BYTE_SOFT : Nat := 0x1400
abbrev ALC_FLOAT_SOFT : Nat := 0x1406
abbrev ALC_MONO_SOFT : Nat := 0x1500
abbrev ALC_STEREO_SOFT : Nat := 0x1501
abbrev ALC_QUAD_SOFT : Nat := 0x1503
abbrev ALC_5POINT1_SOFT : Nat := 0x1504
abbrev ALC_6POINT1_SOFT : Nat := 0x1505
abbrev ALC_7POINT1_SOFT : Nat := 0x1506
abbrev AL_EFFECT_NULL : Nat := 0
abbrev AL_EFFECT_REVERB : Nat := 1
abbrev AL_EFFECT_CHORUS : Nat := 2
abbrev AL_EFFECT_DISTORTION : Nat := 3
abbrev AL_EFFECT_ECHO : Nat := 4
abbrev AL_EFFECT_FLANGER : Nat := 5
abbrev AL_EFFECT_FREQUENCY_SHIFTER : Nat := 6
abbrev AL_EFFECT_VOCAL_MORPHER : Nat := 7
abbrev AL_EFFECT_PITCH_SHIFTER : Nat := 8
abbrev AL_EFFECT_RING_MODULATOR : Nat := 9
abbrev AL_EFFECT_AUTOWAH : Nat := 10
abbrev AL_EFFECT_COMPRESSOR : Nat := 11
abbrev AL_EFFECT_EQUALIZER : Nat := 12
abbrev AL_EFFECT_EAXREVERB : Nat := 0x8000
abbrev AL_EFFECT_DEDICATED_LFE : Nat := 0x9000
abbrev AL_EFFECT_DEDICATED_DIALOGUE : Nat := 0x9001

/-! ## asio -/
abbrev ASIO_FUTURE_SET_IO_FORMAT : Nat := 0x23111961
abbrev ASIO_FUTURE_GET_IO_FORMAT : Nat := 0x23111983
abbrev ASIO_FUTURE_CAN_DO_IO_FORMAT : Nat := 0x23112004

/-! ## xact -/
abbrev XACTINDEX_INVALID : Nat := 0xFFFF

end DxcaCore.Generated.AbiConstants
