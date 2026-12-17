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
#define AL_SOURCE_TYPE 0x1027
#define AL_STATIC 0x1028
#define AL_STREAMING 0x1029
#define AL_UNDETERMINED 0x1030

#define AL_SEC_OFFSET 0x1024
#define AL_SAMPLE_OFFSET 0x1025
#define AL_BYTE_OFFSET 0x1026

#define AL_REFERENCE_DISTANCE 0x1020
#define AL_ROLLOFF_FACTOR 0x1021
#define AL_MAX_DISTANCE 0x1023

#define AL_FORMAT_MONO8 0x1100
#define AL_FORMAT_MONO16 0x1101
#define AL_FORMAT_STEREO8 0x1102
#define AL_FORMAT_STEREO16 0x1103
#define AL_FORMAT_MONO_FLOAT32 0x10010
#define AL_FORMAT_STEREO_FLOAT32 0x10011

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
#define ALC_DEFAULT_ALL_DEVICES_SPECIFIER 0x1012
#define ALC_ALL_DEVICES_SPECIFIER 0x1013
#define ALC_CONNECTED 0x0313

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

ALenum __cdecl alGetError(void);
const ALchar* __cdecl alGetString(ALenum param);
ALboolean __cdecl alIsExtensionPresent(const ALchar* extname);
void* __cdecl alGetProcAddress(const ALchar* fname);
ALenum __cdecl alGetEnumValue(const ALchar* ename);
void __cdecl alGenBuffers(ALsizei n, ALuint* buffers);
void __cdecl alDeleteBuffers(ALsizei n, const ALuint* buffers);
ALboolean __cdecl alIsBuffer(ALuint buffer);
void __cdecl alBufferData(ALuint buffer, ALenum format, const ALvoid* data, ALsizei size, ALsizei freq);
void __cdecl alGetBufferi(ALuint buffer, ALenum param, ALint* value);
void __cdecl alGenSources(ALsizei n, ALuint* sources);
void __cdecl alDeleteSources(ALsizei n, const ALuint* sources);
ALboolean __cdecl alIsSource(ALuint source);
void __cdecl alSourcef(ALuint source, ALenum param, ALfloat value);
void __cdecl alSource3f(ALuint source, ALenum param, ALfloat v1, ALfloat v2, ALfloat v3);
void __cdecl alSourcefv(ALuint source, ALenum param, const ALfloat* values);
void __cdecl alSourcei(ALuint source, ALenum param, ALint value);
void __cdecl alGetSourcei(ALuint source, ALenum param, ALint* value);
void __cdecl alGetSourcef(ALuint source, ALenum param, ALfloat* value);
void __cdecl alSourcePlay(ALuint source);
void __cdecl alSourceStop(ALuint source);
void __cdecl alSourcePause(ALuint source);
void __cdecl alSourceRewind(ALuint source);
void __cdecl alSourceQueueBuffers(ALuint source, ALsizei nb, const ALuint* buffers);
void __cdecl alSourceUnqueueBuffers(ALuint source, ALsizei nb, ALuint* buffers);
void __cdecl alListenerf(ALenum param, ALfloat value);
void __cdecl alListener3f(ALenum param, ALfloat v1, ALfloat v2, ALfloat v3);
void __cdecl alListenerfv(ALenum param, const ALfloat* values);

#ifdef __cplusplus
}
#endif
