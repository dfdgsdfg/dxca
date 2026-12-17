#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "al_types.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

extern "C" {
ALCdevice* __cdecl alcOpenDevice(const ALCchar* devicename);
ALCboolean __cdecl alcCloseDevice(ALCdevice* device);
ALCcontext* __cdecl alcCreateContext(ALCdevice* device, const ALCint* attrlist);
ALCboolean __cdecl alcMakeContextCurrent(ALCcontext* context);
void __cdecl alcDestroyContext(ALCcontext* context);
ALCboolean __cdecl alcIsExtensionPresent(ALCdevice* device, const ALCchar* extname);
const ALCchar* __cdecl alcGetString(ALCdevice* device, ALCenum param);
void __cdecl alcGetIntegerv(ALCdevice* device, ALCenum param, ALCsizei size, ALCint* values);
ALCenum __cdecl alcGetError(ALCdevice* device);

ALenum __cdecl alGetError(void);
void __cdecl alGenBuffers(ALsizei n, ALuint* buffers);
void __cdecl alDeleteBuffers(ALsizei n, const ALuint* buffers);
void __cdecl alBufferData(ALuint buffer, ALenum format, const ALvoid* data, ALsizei size, ALsizei freq);
void __cdecl alGenSources(ALsizei n, ALuint* sources);
void __cdecl alDeleteSources(ALsizei n, const ALuint* sources);
void __cdecl alSourceQueueBuffers(ALuint source, ALsizei nb, const ALuint* buffers);
void __cdecl alSourceUnqueueBuffers(ALuint source, ALsizei nb, ALuint* buffers);
void __cdecl alSourcePlay(ALuint source);
void __cdecl alSourceStop(ALuint source);
void __cdecl alGetSourcei(ALuint source, ALenum param, ALint* value);
}

int main() {
  if (!alcIsExtensionPresent(nullptr, "ALC_ENUMERATION_EXT")) {
    std::fprintf(stderr, "[openal-probe] FAIL: missing ALC_ENUMERATION_EXT\n");
    return 1;
  }
  const char* defName = alcGetString(nullptr, ALC_DEFAULT_DEVICE_SPECIFIER);
  if (!defName || std::strcmp(defName, "dxca CoreAudio") != 0) {
    std::fprintf(stderr, "[openal-probe] FAIL: unexpected default device '%s'\n",
                 defName ? defName : "(null)");
    return 1;
  }

  ALCdevice* dev = alcOpenDevice(defName);
  if (!dev) {
    std::fprintf(stderr, "[openal-probe] FAIL: alcOpenDevice failed err=0x%x\n",
                 alcGetError(nullptr));
    return 1;
  }

  ALCint majorVer = 0;
  ALCint minorVer = 0;
  alcGetIntegerv(dev, ALC_MAJOR_VERSION, 1, &majorVer);
  alcGetIntegerv(dev, ALC_MINOR_VERSION, 1, &minorVer);
  if (majorVer != 1 || minorVer != 1) {
    std::fprintf(stderr, "[openal-probe] FAIL: unexpected ALC version %d.%d\n", majorVer, minorVer);
    alcCloseDevice(dev);
    return 1;
  }

  ALCcontext* ctx = alcCreateContext(dev, nullptr);
  if (!ctx || !alcMakeContextCurrent(ctx)) {
    std::fprintf(stderr, "[openal-probe] FAIL: context creation/make current failed\n");
    alcCloseDevice(dev);
    return 1;
  }

  constexpr uint32_t kRate = 48000u;
  constexpr uint32_t kChunkFrames = 4800u;  // 100 ms per chunk
  std::vector<int16_t> sine(kChunkFrames);
  for (uint32_t i = 0u; i < kChunkFrames; ++i) {
    const double phase = 2.0 * 3.14159265358979323846 * 440.0 * i / kRate;
    sine[i] = static_cast<int16_t>(std::sin(phase) * 16000.0);
  }

  ALuint bufs[4] = {};
  alGenBuffers(4, bufs);
  for (ALuint b : bufs) {
    alBufferData(b, AL_FORMAT_MONO16, sine.data(),
                 static_cast<ALsizei>(sine.size() * sizeof(int16_t)), kRate);
  }

  ALuint src = 0u;
  alGenSources(1, &src);
  alSourceQueueBuffers(src, 4, bufs);
  alSourcePlay(src);
  if (alGetError() != AL_NO_ERROR) {
    std::fprintf(stderr, "[openal-probe] FAIL: OpenAL error during setup/play\n");
    return 1;
  }

  uint32_t unqueuedCount = 0u;
  ALint finalState = AL_INITIAL;
  for (uint32_t iter = 0u; iter < 500u; ++iter) {
    ALint processed = 0;
    alGetSourcei(src, AL_BUFFERS_PROCESSED, &processed);
    if (processed > 0) {
      ALuint popped[4] = {};
      const ALsizei toPop = processed > 4 ? 4 : processed;
      alSourceUnqueueBuffers(src, toPop, popped);
      unqueuedCount += static_cast<uint32_t>(toPop);
    }
    alGetSourcei(src, AL_SOURCE_STATE, &finalState);
    if (unqueuedCount == 4u && finalState == AL_STOPPED) {
      break;
    }
    Sleep(5);
  }

  if (alGetError() != AL_NO_ERROR || unqueuedCount != 4u || finalState != AL_STOPPED) {
    std::fprintf(stderr, "[openal-probe] FAIL: unqueued=%u finalState=0x%x err=0x%x\n",
                 unqueuedCount, finalState, alGetError());
    return 1;
  }

  alSourceStop(src);
  alDeleteSources(1, &src);
  alDeleteBuffers(4, bufs);
  alcMakeContextCurrent(nullptr);
  alcDestroyContext(ctx);
  alcCloseDevice(dev);

  std::printf("[openal-probe] PASS (4 buffers / 400 ms played, zero errors)\n");
  return 0;
}
