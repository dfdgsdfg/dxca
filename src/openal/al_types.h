#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int8_t ALboolean;
typedef char ALchar;
typedef int8_t ALbyte;
typedef uint8_t ALubyte;
typedef int16_t ALshort;
typedef uint16_t ALushort;
typedef int32_t ALint;
typedef uint32_t ALuint;
typedef int32_t ALsizei;
typedef int32_t ALenum;
typedef float ALfloat;
typedef double ALdouble;
typedef int64_t ALint64SOFT;
typedef uint64_t ALuint64SOFT;
typedef void ALvoid;

typedef struct ALCdevice_struct ALCdevice;
typedef struct ALCcontext_struct ALCcontext;
typedef int8_t ALCboolean;
typedef char ALCchar;
typedef int32_t ALCint;
typedef uint32_t ALCuint;
typedef int32_t ALCsizei;
typedef int32_t ALCenum;
typedef void ALCvoid;

#define AL_FALSE 0
#define AL_TRUE 1
#define AL_NONE 0

#define AL_NO_ERROR 0
#define AL_INVALID_NAME 0xA001
#define AL_INVALID_ENUM 0xA002
#define AL_INVALID_VALUE 0xA003
#define AL_INVALID_OPERATION 0xA004
#define AL_OUT_OF_MEMORY 0xA005

#define AL_SOURCE_RELATIVE 0x0202
#define AL_CONE_INNER_ANGLE 0x1001
#define AL_CONE_OUTER_ANGLE 0x1002
#define AL_PITCH 0x1003
#define AL_POSITION 0x1004
#define AL_DIRECTION 0x1005
#define AL_VELOCITY 0x1006
#define AL_LOOPING 0x1007
#define AL_BUFFER 0x1009
#define AL_GAIN 0x100A
#define AL_MIN_GAIN 0x100D
#define AL_MAX_GAIN 0x100E
#define AL_ORIENTATION 0x100F
#define AL_SOURCE_STATE 0x1010
#define AL_INITIAL 0x1011
#define AL_PLAYING 0x1012
#define AL_PAUSED 0x1013
#define AL_STOPPED 0x1014
#define AL_BUFFERS_QUEUED 0x1015
#define AL_BUFFERS_PROCESSED 0x1016
#define AL_REFERENCE_DISTANCE 0x1020
#define AL_ROLLOFF_FACTOR 0x1021
#define AL_CONE_OUTER_GAIN 0x1022
#define AL_MAX_DISTANCE 0x1023
#define AL_SEC_OFFSET 0x1024
#define AL_SAMPLE_OFFSET 0x1025
#define AL_BYTE_OFFSET 0x1026
#define AL_SOURCE_TYPE 0x1027
#define AL_STATIC 0x1028
#define AL_STREAMING 0x1029
#define AL_UNDETERMINED 0x1030

#define AL_FORMAT_MONO8 0x1100
#define AL_FORMAT_MONO16 0x1101
#define AL_FORMAT_STEREO8 0x1102
#define AL_FORMAT_STEREO16 0x1103
#define AL_FORMAT_MONO_FLOAT32 0x10010
#define AL_FORMAT_STEREO_FLOAT32 0x10011

/* AL_EXT_MCFORMATS */
#define AL_FORMAT_QUAD8 0x1204
#define AL_FORMAT_QUAD16 0x1205
#define AL_FORMAT_QUAD32 0x1206
#define AL_FORMAT_REAR8 0x1207
#define AL_FORMAT_REAR16 0x1208
#define AL_FORMAT_REAR32 0x1209
#define AL_FORMAT_51CHN8 0x120A
#define AL_FORMAT_51CHN16 0x120B
#define AL_FORMAT_51CHN32 0x120C
#define AL_FORMAT_61CHN8 0x120D
#define AL_FORMAT_61CHN16 0x120E
#define AL_FORMAT_61CHN32 0x120F
#define AL_FORMAT_71CHN8 0x1210
#define AL_FORMAT_71CHN16 0x1211
#define AL_FORMAT_71CHN32 0x1212

#define AL_FREQUENCY 0x2001
#define AL_BITS 0x2002
#define AL_CHANNELS 0x2003
#define AL_SIZE 0x2004

#define AL_VENDOR 0xB001
#define AL_VERSION 0xB002
#define AL_RENDERER 0xB003
#define AL_EXTENSIONS 0xB004

#define AL_DOPPLER_FACTOR 0xC000
#define AL_DOPPLER_VELOCITY 0xC001
#define AL_SPEED_OF_SOUND 0xC003
#define AL_DISTANCE_MODEL 0xD000
#define AL_INVERSE_DISTANCE 0xD001
#define AL_INVERSE_DISTANCE_CLAMPED 0xD002
#define AL_LINEAR_DISTANCE 0xD003
#define AL_LINEAR_DISTANCE_CLAMPED 0xD004
#define AL_EXPONENT_DISTANCE 0xD005
#define AL_EXPONENT_DISTANCE_CLAMPED 0xD006

#define ALC_FALSE 0
#define ALC_TRUE 1
#define ALC_NO_ERROR 0
#define ALC_INVALID_DEVICE 0xA001
#define ALC_INVALID_CONTEXT 0xA002
#define ALC_INVALID_ENUM 0xA003
#define ALC_INVALID_VALUE 0xA004
#define ALC_OUT_OF_MEMORY 0xA005

#define ALC_MAJOR_VERSION 0x1000
#define ALC_MINOR_VERSION 0x1001
#define ALC_ATTRIBUTES_SIZE 0x1002
#define ALC_ALL_ATTRIBUTES 0x1003
#define ALC_DEFAULT_DEVICE_SPECIFIER 0x1004
#define ALC_DEVICE_SPECIFIER 0x1005
#define ALC_EXTENSIONS 0x1006
#define ALC_CAPTURE_DEVICE_SPECIFIER 0x310
#define ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER 0x311
#define ALC_CAPTURE_SAMPLES 0x312
#define ALC_DEFAULT_ALL_DEVICES_SPECIFIER 0x1012
#define ALC_ALL_DEVICES_SPECIFIER 0x1013
#define ALC_CONNECTED 0x0313

/* ALC_EXT_EFX */
#define ALC_EFX_MAJOR_VERSION 0x20001
#define ALC_EFX_MINOR_VERSION 0x20002
#define ALC_MAX_AUXILIARY_SENDS 0x20003

#define AL_METERS_PER_UNIT 0x20004
#define AL_DIRECT_FILTER 0x20005
#define AL_AUXILIARY_SEND_FILTER 0x20006
#define AL_AIR_ABSORPTION_FACTOR 0x20007
#define AL_ROOM_ROLLOFF_FACTOR 0x20008
#define AL_CONE_OUTER_GAINHF 0x20009
#define AL_DIRECT_FILTER_GAINHF_AUTO 0x2000A
#define AL_AUXILIARY_SEND_FILTER_GAIN_AUTO 0x2000B
#define AL_AUXILIARY_SEND_FILTER_GAINHF_AUTO 0x2000C

#define AL_FILTER_TYPE 0x8001
#define AL_FILTER_NULL 0x0000
#define AL_FILTER_LOWPASS 0x0001
#define AL_FILTER_HIGHPASS 0x0002
#define AL_FILTER_BANDPASS 0x0003

#define AL_LOWPASS_GAIN 0x0001
#define AL_LOWPASS_GAINHF 0x0002
#define AL_HIGHPASS_GAIN 0x0001
#define AL_HIGHPASS_GAINLF 0x0002
#define AL_BANDPASS_GAIN 0x0001
#define AL_BANDPASS_GAINLF 0x0002
#define AL_BANDPASS_GAINHF 0x0003

#define AL_EFFECT_TYPE 0x8001
#define AL_EFFECT_NULL 0x0000
#define AL_EFFECT_REVERB 0x0001
#define AL_EFFECT_CHORUS 0x0002
#define AL_EFFECT_DISTORTION 0x0003
#define AL_EFFECT_ECHO 0x0004
#define AL_EFFECT_FLANGER 0x0005
#define AL_EFFECT_RING_MODULATOR 0x0009
#define AL_EFFECT_AUTOWAH 0x000A
#define AL_EFFECT_COMPRESSOR 0x000B
#define AL_EFFECT_EQUALIZER 0x000C
#define AL_EFFECT_FREQUENCY_SHIFTER 0x0006
#define AL_EFFECT_VOCAL_MORPHER 0x0007
#define AL_EFFECT_PITCH_SHIFTER 0x0008
#define AL_EFFECT_DEDICATED_LOW_FREQUENCY_EFFECT 0x9000
#define AL_EFFECT_DEDICATED_DIALOGUE 0x9001
#define AL_EFFECT_EAXREVERB 0x8000

#define AL_FREQUENCY_SHIFTER_FREQUENCY 0x0001
#define AL_FREQUENCY_SHIFTER_LEFT_DIRECTION 0x0002
#define AL_FREQUENCY_SHIFTER_RIGHT_DIRECTION 0x0003
#define AL_VOCAL_MORPHER_PHONEMEA 0x0001
#define AL_VOCAL_MORPHER_PHONEMEA_COARSE_TUNING 0x0002
#define AL_VOCAL_MORPHER_PHONEMEB 0x0003
#define AL_VOCAL_MORPHER_PHONEMEB_COARSE_TUNING 0x0004
#define AL_VOCAL_MORPHER_WAVEFORM 0x0005
#define AL_VOCAL_MORPHER_RATE 0x0006
#define AL_PITCH_SHIFTER_COARSE_TUNE 0x0001
#define AL_PITCH_SHIFTER_FINE_TUNE 0x0002
#define AL_DEDICATED_GAIN 0x0001

#define AL_SAMPLE_OFFSET_LATENCY_SOFT 0x1200
#define AL_SEC_OFFSET_LATENCY_SOFT 0x1201

#define AL_FORMAT_MONO_IMA4 0x1300
#define AL_FORMAT_STEREO_IMA4 0x1301
#define AL_FORMAT_MONO_MSADPCM_SOFT 0x1302
#define AL_FORMAT_STEREO_MSADPCM_SOFT 0x1303

#define AL_BYTE_LENGTH_SOFT 0x2009
#define AL_SAMPLE_LENGTH_SOFT 0x200A
#define AL_SEC_LENGTH_SOFT 0x200B
#define AL_UNPACK_BLOCK_ALIGNMENT_SOFT 0x200C
#define AL_PACK_BLOCK_ALIGNMENT_SOFT 0x200D
#define AL_LOOP_POINTS_SOFT 0x2015
#define AL_SOURCE_DISTANCE_MODEL 0x0200

#define ALC_FREQUENCY 0x1007
#define ALC_REFRESH 0x1008
#define ALC_SYNC 0x1009
#define ALC_MONO_SOURCES 0x1010
#define ALC_STEREO_SOURCES 0x1011
#define ALC_FORMAT_CHANNELS_SOFT 0x1990
#define ALC_FORMAT_TYPE_SOFT 0x1991
#define ALC_BYTE_SOFT 0x1400
#define ALC_UNSIGNED_BYTE_SOFT 0x1401
#define ALC_SHORT_SOFT 0x1402
#define ALC_UNSIGNED_SHORT_SOFT 0x1403
#define ALC_INT_SOFT 0x1404
#define ALC_UNSIGNED_INT_SOFT 0x1405
#define ALC_FLOAT_SOFT 0x1406
#define ALC_MONO_SOFT 0x1500
#define ALC_STEREO_SOFT 0x1501
#define ALC_QUAD_SOFT 0x1503
#define ALC_5POINT1_SOFT 0x1504
#define ALC_6POINT1_SOFT 0x1505
#define ALC_7POINT1_SOFT 0x1506

#define AL_DIRECT_CHANNELS_SOFT 0x1033
#define AL_SOURCE_SPATIALIZE_SOFT 0x1214
#define AL_AUTO_SOFT 0x0002
#define AL_NUM_RESAMPLERS_SOFT 0x1210
#define AL_DEFAULT_RESAMPLER_SOFT 0x1211
#define AL_SOURCE_RESAMPLER_SOFT 0x1212
#define AL_RESAMPLER_NAME_SOFT 0x1213

#define ALC_HRTF_SOFT 0x1992
#define ALC_DONT_CARE_SOFT 0x0002
#define ALC_HRTF_STATUS_SOFT 0x1993
#define ALC_HRTF_DISABLED_SOFT 0x0000
#define ALC_HRTF_ENABLED_SOFT 0x0001
#define ALC_HRTF_DENIED_SOFT 0x0002
#define ALC_HRTF_REQUIRED_SOFT 0x0003
#define ALC_HRTF_HEADPHONES_DETECTED_SOFT 0x0004
#define ALC_HRTF_UNSUPPORTED_FORMAT_SOFT 0x0005
#define ALC_NUM_HRTF_SPECIFIERS_SOFT 0x1994
#define ALC_HRTF_SPECIFIER_SOFT 0x1995
#define ALC_HRTF_ID_SOFT 0x1996

#define AL_CHORUS_WAVEFORM 0x0001
#define AL_CHORUS_PHASE 0x0002
#define AL_CHORUS_RATE 0x0003
#define AL_CHORUS_DEPTH 0x0004
#define AL_CHORUS_FEEDBACK 0x0005
#define AL_CHORUS_DELAY 0x0006

#define AL_DISTORTION_EDGE 0x0001
#define AL_DISTORTION_GAIN 0x0002
#define AL_DISTORTION_LOWPASS_CUTOFF 0x0003
#define AL_DISTORTION_EQCENTER 0x0004
#define AL_DISTORTION_EQBANDWIDTH 0x0005

#define AL_ECHO_DELAY 0x0001
#define AL_ECHO_LRDELAY 0x0002
#define AL_ECHO_DAMPING 0x0003
#define AL_ECHO_FEEDBACK 0x0004
#define AL_ECHO_SPREAD 0x0005

#define AL_FLANGER_WAVEFORM 0x0001
#define AL_FLANGER_PHASE 0x0002
#define AL_FLANGER_RATE 0x0003
#define AL_FLANGER_DEPTH 0x0004
#define AL_FLANGER_FEEDBACK 0x0005
#define AL_FLANGER_DELAY 0x0006

#define AL_RING_MODULATOR_FREQUENCY 0x0001
#define AL_RING_MODULATOR_HIGHPASS_CUTOFF 0x0002
#define AL_RING_MODULATOR_WAVEFORM 0x0003

#define AL_AUTOWAH_ATTACK_TIME 0x0001
#define AL_AUTOWAH_RELEASE_TIME 0x0002
#define AL_AUTOWAH_RESONANCE 0x0003
#define AL_AUTOWAH_PEAK_GAIN 0x0004

#define AL_COMPRESSOR_ONOFF 0x0001

#define AL_EQUALIZER_LOW_GAIN 0x0001
#define AL_EQUALIZER_LOW_CUTOFF 0x0002
#define AL_EQUALIZER_MID1_GAIN 0x0003
#define AL_EQUALIZER_MID1_CENTER 0x0004
#define AL_EQUALIZER_MID1_WIDTH 0x0005
#define AL_EQUALIZER_MID2_GAIN 0x0006
#define AL_EQUALIZER_MID2_CENTER 0x0007
#define AL_EQUALIZER_MID2_WIDTH 0x0008
#define AL_EQUALIZER_HIGH_GAIN 0x0009
#define AL_EQUALIZER_HIGH_CUTOFF 0x000A

#define AL_EFFECTSLOT_EFFECT 0x0001
#define AL_EFFECTSLOT_GAIN 0x0002
#define AL_EFFECTSLOT_AUXILIARY_SEND_AUTO 0x0003
#define AL_EFFECTSLOT_NULL 0x0000

#define AL_REVERB_DENSITY 0x0001
#define AL_REVERB_DIFFUSION 0x0002
#define AL_REVERB_GAIN 0x0003
#define AL_REVERB_GAINHF 0x0004
#define AL_REVERB_DECAY_TIME 0x0005
#define AL_REVERB_DECAY_HFRATIO 0x0006
#define AL_REVERB_REFLECTIONS_GAIN 0x0007
#define AL_REVERB_REFLECTIONS_DELAY 0x0008
#define AL_REVERB_LATE_REVERB_GAIN 0x0009
#define AL_REVERB_LATE_REVERB_DELAY 0x000A
#define AL_REVERB_AIR_ABSORPTION_GAINHF 0x000B
#define AL_REVERB_ROOM_ROLLOFF_FACTOR 0x000C
#define AL_REVERB_DECAY_HFLIMIT 0x000D

#define AL_EAXREVERB_DENSITY 0x0001
#define AL_EAXREVERB_DIFFUSION 0x0002
#define AL_EAXREVERB_GAIN 0x0003
#define AL_EAXREVERB_GAINHF 0x0004
#define AL_EAXREVERB_GAINLF 0x0005
#define AL_EAXREVERB_DECAY_TIME 0x0006
#define AL_EAXREVERB_DECAY_HFRATIO 0x0007
#define AL_EAXREVERB_DECAY_LFRATIO 0x0008
#define AL_EAXREVERB_REFLECTIONS_GAIN 0x0009
#define AL_EAXREVERB_REFLECTIONS_DELAY 0x000A
#define AL_EAXREVERB_REFLECTIONS_PAN 0x000B
#define AL_EAXREVERB_LATE_REVERB_GAIN 0x000C
#define AL_EAXREVERB_LATE_REVERB_DELAY 0x000D
#define AL_EAXREVERB_LATE_REVERB_PAN 0x000E
#define AL_EAXREVERB_ECHO_TIME 0x000F
#define AL_EAXREVERB_ECHO_DEPTH 0x0010
#define AL_EAXREVERB_MODULATION_TIME 0x0011
#define AL_EAXREVERB_MODULATION_DEPTH 0x0012
#define AL_EAXREVERB_AIR_ABSORPTION_GAINHF 0x0013
#define AL_EAXREVERB_HFREFERENCE 0x0014
#define AL_EAXREVERB_LFREFERENCE 0x0015
#define AL_EAXREVERB_ROOM_ROLLOFF_FACTOR 0x0016
#define AL_EAXREVERB_DECAY_HFLIMIT 0x0017

/* ALC Core & Capture & TLS */
ALCdevice* __cdecl alcOpenDevice(const ALCchar* devicename);
ALCboolean __cdecl alcCloseDevice(ALCdevice* device);
ALCcontext* __cdecl alcCreateContext(ALCdevice* device, const ALCint* attrlist);
ALCboolean __cdecl alcMakeContextCurrent(ALCcontext* context);
void __cdecl alcProcessContext(ALCcontext* context);
void __cdecl alcSuspendContext(ALCcontext* context);
void __cdecl alcDestroyContext(ALCcontext* context);
ALCcontext* __cdecl alcGetCurrentContext(void);
ALCdevice* __cdecl alcGetContextsDevice(ALCcontext* context);
ALCenum __cdecl alcGetError(ALCdevice* device);
ALCboolean __cdecl alcIsExtensionPresent(ALCdevice* device, const ALCchar* extname);
void* __cdecl alcGetProcAddress(ALCdevice* device, const ALCchar* funcname);
ALCenum __cdecl alcGetEnumValue(ALCdevice* device, const ALCchar* enumname);
const ALCchar* __cdecl alcGetString(ALCdevice* device, ALCenum param);
void __cdecl alcGetIntegerv(ALCdevice* device, ALCenum param, ALCsizei size, ALCint* values);

ALCboolean __cdecl alcSetThreadContext(ALCcontext* context);
ALCcontext* __cdecl alcGetThreadContext(void);

ALCdevice* __cdecl alcCaptureOpenDevice(const ALCchar* devicename, ALCuint frequency,
                                        ALCenum format, ALCsizei buffersize);
ALCboolean __cdecl alcCaptureCloseDevice(ALCdevice* device);
void __cdecl alcCaptureStart(ALCdevice* device);
void __cdecl alcCaptureStop(ALCdevice* device);
void __cdecl alcCaptureSamples(ALCdevice* device, ALCvoid* buffer, ALCsizei samples);

/* AL Core */
ALenum __cdecl alGetError(void);
const ALchar* __cdecl alGetString(ALenum param);
ALboolean __cdecl alIsExtensionPresent(const ALchar* extname);
void* __cdecl alGetProcAddress(const ALchar* fname);
ALenum __cdecl alGetEnumValue(const ALchar* ename);

void __cdecl alEnable(ALenum capability);
void __cdecl alDisable(ALenum capability);
ALboolean __cdecl alIsEnabled(ALenum capability);
ALboolean __cdecl alGetBoolean(ALenum param);
ALint __cdecl alGetInteger(ALenum param);
ALfloat __cdecl alGetFloat(ALenum param);
ALdouble __cdecl alGetDouble(ALenum param);
void __cdecl alGetBooleanv(ALenum param, ALboolean* values);
void __cdecl alGetIntegerv(ALenum param, ALint* values);
void __cdecl alGetFloatv(ALenum param, ALfloat* values);
void __cdecl alGetDoublev(ALenum param, ALdouble* values);

void __cdecl alDistanceModel(ALenum distanceModel);
void __cdecl alDopplerFactor(ALfloat value);
void __cdecl alDopplerVelocity(ALfloat value);
void __cdecl alSpeedOfSound(ALfloat value);

void __cdecl alGenBuffers(ALsizei n, ALuint* buffers);
void __cdecl alDeleteBuffers(ALsizei n, const ALuint* buffers);
ALboolean __cdecl alIsBuffer(ALuint buffer);
void __cdecl alBufferData(ALuint buffer, ALenum format, const ALvoid* data, ALsizei size,
                          ALsizei freq);
void __cdecl alBufferDataStatic(ALuint buffer, ALenum format, ALvoid* data, ALsizei len,
                                ALsizei freq);
void __cdecl alGetBufferi(ALuint buffer, ALenum param, ALint* value);
void __cdecl alGetBufferf(ALuint buffer, ALenum param, ALfloat* value);

void __cdecl alGenSources(ALsizei n, ALuint* sources);
void __cdecl alDeleteSources(ALsizei n, const ALuint* sources);
ALboolean __cdecl alIsSource(ALuint source);
void __cdecl alSourcef(ALuint source, ALenum param, ALfloat value);
void __cdecl alSource3f(ALuint source, ALenum param, ALfloat v1, ALfloat v2, ALfloat v3);
void __cdecl alSourcefv(ALuint source, ALenum param, const ALfloat* values);
void __cdecl alSourcei(ALuint source, ALenum param, ALint value);
void __cdecl alSource3i(ALuint source, ALenum param, ALint v1, ALint v2, ALint v3);
void __cdecl alSourceiv(ALuint source, ALenum param, const ALint* values);
void __cdecl alGetSourcei(ALuint source, ALenum param, ALint* value);
void __cdecl alGetSource3i(ALuint source, ALenum param, ALint* v1, ALint* v2, ALint* v3);
void __cdecl alGetSourceiv(ALuint source, ALenum param, ALint* values);
void __cdecl alGetSourcef(ALuint source, ALenum param, ALfloat* value);
void __cdecl alGetSource3f(ALuint source, ALenum param, ALfloat* v1, ALfloat* v2, ALfloat* v3);
void __cdecl alGetSourcefv(ALuint source, ALenum param, ALfloat* values);

void __cdecl alSourcePlay(ALuint source);
void __cdecl alSourceStop(ALuint source);
void __cdecl alSourcePause(ALuint source);
void __cdecl alSourceRewind(ALuint source);
void __cdecl alSourcePlayv(ALsizei n, const ALuint* sources);
void __cdecl alSourceStopv(ALsizei n, const ALuint* sources);
void __cdecl alSourcePausev(ALsizei n, const ALuint* sources);
void __cdecl alSourceRewindv(ALsizei n, const ALuint* sources);
void __cdecl alSourceQueueBuffers(ALuint source, ALsizei nb, const ALuint* buffers);
void __cdecl alSourceUnqueueBuffers(ALuint source, ALsizei nb, ALuint* buffers);

void __cdecl alListenerf(ALenum param, ALfloat value);
void __cdecl alListener3f(ALenum param, ALfloat v1, ALfloat v2, ALfloat v3);
void __cdecl alListenerfv(ALenum param, const ALfloat* values);
void __cdecl alListeneri(ALenum param, ALint value);
void __cdecl alListener3i(ALenum param, ALint v1, ALint v2, ALint v3);
void __cdecl alListeneriv(ALenum param, const ALint* values);
void __cdecl alGetListenerf(ALenum param, ALfloat* value);
void __cdecl alGetListener3f(ALenum param, ALfloat* v1, ALfloat* v2, ALfloat* v3);
void __cdecl alGetListenerfv(ALenum param, ALfloat* values);
void __cdecl alGetListeneri(ALenum param, ALint* value);
void __cdecl alGetListener3i(ALenum param, ALint* v1, ALint* v2, ALint* v3);
void __cdecl alGetListeneriv(ALenum param, ALint* values);

/* EFX entry points */
void __cdecl alGenEffects(ALsizei n, ALuint* effects);
void __cdecl alDeleteEffects(ALsizei n, const ALuint* effects);
ALboolean __cdecl alIsEffect(ALuint effect);
void __cdecl alEffecti(ALuint effect, ALenum param, ALint iValue);
void __cdecl alEffectiv(ALuint effect, ALenum param, const ALint* piValues);
void __cdecl alEffectf(ALuint effect, ALenum param, ALfloat flValue);
void __cdecl alEffectfv(ALuint effect, ALenum param, const ALfloat* pflValues);
void __cdecl alGetEffecti(ALuint effect, ALenum param, ALint* piValue);
void __cdecl alGetEffectiv(ALuint effect, ALenum param, ALint* piValues);
void __cdecl alGetEffectf(ALuint effect, ALenum param, ALfloat* pflValue);
void __cdecl alGetEffectfv(ALuint effect, ALenum param, ALfloat* pflValues);

void __cdecl alGenFilters(ALsizei n, ALuint* filters);
void __cdecl alDeleteFilters(ALsizei n, const ALuint* filters);
ALboolean __cdecl alIsFilter(ALuint filter);
void __cdecl alFilteri(ALuint filter, ALenum param, ALint iValue);
void __cdecl alFilteriv(ALuint filter, ALenum param, const ALint* piValues);
void __cdecl alFilterf(ALuint filter, ALenum param, ALfloat flValue);
void __cdecl alFilterfv(ALuint filter, ALenum param, const ALfloat* pflValues);
void __cdecl alGetFilteri(ALuint filter, ALenum param, ALint* piValue);
void __cdecl alGetFilteriv(ALuint filter, ALenum param, ALint* piValues);
void __cdecl alGetFilterf(ALuint filter, ALenum param, ALfloat* pflValue);
void __cdecl alGetFilterfv(ALuint filter, ALenum param, ALfloat* pflValues);

void __cdecl alGenAuxiliaryEffectSlots(ALsizei n, ALuint* effectslots);
void __cdecl alDeleteAuxiliaryEffectSlots(ALsizei n, const ALuint* effectslots);
ALboolean __cdecl alIsAuxiliaryEffectSlot(ALuint effectslot);
void __cdecl alAuxiliaryEffectSloti(ALuint effectslot, ALenum param, ALint iValue);
void __cdecl alAuxiliaryEffectSlotiv(ALuint effectslot, ALenum param, const ALint* piValues);
void __cdecl alAuxiliaryEffectSlotf(ALuint effectslot, ALenum param, ALfloat flValue);
void __cdecl alAuxiliaryEffectSlotfv(ALuint effectslot, ALenum param, const ALfloat* pflValues);
void __cdecl alGetAuxiliaryEffectSloti(ALuint effectslot, ALenum param, ALint* piValue);
void __cdecl alGetAuxiliaryEffectSlotiv(ALuint effectslot, ALenum param, ALint* piValues);
void __cdecl alGetAuxiliaryEffectSlotf(ALuint effectslot, ALenum param, ALfloat* pflValue);
void __cdecl alGetAuxiliaryEffectSlotfv(ALuint effectslot, ALenum param, ALfloat* pflValues);

ALenum __cdecl EAXSet(const ALvoid* propertySetID, ALuint property, ALuint source, ALvoid* value,
                      ALuint size);
ALenum __cdecl EAXGet(const ALvoid* propertySetID, ALuint property, ALuint source, ALvoid* value,
                      ALuint size);

const ALchar* __cdecl alGetStringiSOFT(ALenum pname, ALsizei index);
const ALCchar* __cdecl alcGetStringiSOFT(ALCdevice* device, ALCenum paramName, ALCsizei index);
ALCboolean __cdecl alcResetDeviceSOFT(ALCdevice* device, const ALCint* attrList);

void __cdecl alBufferf(ALuint buffer, ALenum param, ALfloat value);
void __cdecl alBuffer3f(ALuint buffer, ALenum param, ALfloat v1, ALfloat v2, ALfloat v3);
void __cdecl alBufferfv(ALuint buffer, ALenum param, const ALfloat* values);
void __cdecl alBufferi(ALuint buffer, ALenum param, ALint value);
void __cdecl alBuffer3i(ALuint buffer, ALenum param, ALint v1, ALint v2, ALint v3);
void __cdecl alBufferiv(ALuint buffer, ALenum param, const ALint* values);
void __cdecl alGetBuffer3f(ALuint buffer, ALenum param, ALfloat* v1, ALfloat* v2, ALfloat* v3);
void __cdecl alGetBufferfv(ALuint buffer, ALenum param, ALfloat* values);
void __cdecl alGetBuffer3i(ALuint buffer, ALenum param, ALint* v1, ALint* v2, ALint* v3);
void __cdecl alGetBufferiv(ALuint buffer, ALenum param, ALint* values);

void __cdecl alGetSourcei64SOFT(ALuint source, ALenum param, ALint64SOFT* value);
void __cdecl alGetSource3i64SOFT(ALuint source, ALenum param, ALint64SOFT* v1, ALint64SOFT* v2,
                                 ALint64SOFT* v3);
void __cdecl alGetSourcei64vSOFT(ALuint source, ALenum param, ALint64SOFT* values);
void __cdecl alGetSourcedSOFT(ALuint source, ALenum param, ALdouble* value);
void __cdecl alGetSource3dSOFT(ALuint source, ALenum param, ALdouble* v1, ALdouble* v2,
                               ALdouble* v3);
void __cdecl alGetSourcedvSOFT(ALuint source, ALenum param, ALdouble* values);

void __cdecl alcDevicePauseSOFT(ALCdevice* device);
void __cdecl alcDeviceResumeSOFT(ALCdevice* device);
ALCdevice* __cdecl alcLoopbackOpenDeviceSOFT(const ALCchar* deviceName);
ALCboolean __cdecl alcIsRenderFormatSupportedSOFT(ALCdevice* device, ALCsizei freq,
                                                  ALCenum channels, ALCenum type);
void __cdecl alcRenderSamplesSOFT(ALCdevice* device, ALCvoid* buffer, ALCsizei samples);

#ifdef __cplusplus
}
#endif
