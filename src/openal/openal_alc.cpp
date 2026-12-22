// SPDX-License-Identifier: LGPL-2.1-or-later
// OpenAL ALC device, context, enumeration, capture, and loopback entry points.
#include "openal_internal.hpp"

namespace dxca::openal::detail {

namespace {

const char kAlcExtensionsWithEfx[] =
    "ALC_ENUMERATION_EXT ALC_ENUMERATE_ALL_EXT ALC_EXT_CAPTURE ALC_EXT_DISCONNECT "
    "ALC_EXT_THREAD_LOCAL_CONTEXT ALC_SOFT_HRTF ALC_SOFT_pause_device ALC_SOFT_loopback ALC_EXT_EFX";
const char kAlcExtensionsNoEfx[] =
    "ALC_ENUMERATION_EXT ALC_ENUMERATE_ALL_EXT ALC_EXT_CAPTURE ALC_EXT_DISCONNECT "
    "ALC_EXT_THREAD_LOCAL_CONTEXT ALC_SOFT_HRTF ALC_SOFT_pause_device ALC_SOFT_loopback";

}  // namespace

bool matchEnumeratedDeviceName(const char* listMultiSz, const char* requested) {
  if (!listMultiSz || !requested) {
    return false;
  }
  const char* p = listMultiSz;
  while (*p != '\0') {
    if (std::strcmp(p, requested) == 0) {
      return true;
    }
    p += std::strlen(p) + 1u;
  }
  return false;
}

void refreshDeviceListLocked(bool isCapture) {
  bool& cached = isCapture ? gCaptureListCached : gOutputListCached;
  if (cached) {
    return;
  }
  char* multi = isCapture ? gCaptureMultiSz : gOutputMultiSz;
  const size_t cap = isCapture ? sizeof(gCaptureMultiSz) : sizeof(gOutputMultiSz);
  char* defOut = isCapture ? gDefaultCaptureName : gDefaultOutputName;
  const size_t defCap = isCapture ? sizeof(gDefaultCaptureName) : sizeof(gDefaultOutputName);

  std::memset(multi, 0, cap);
  size_t pos = 0u;
  uint32_t count = 0u;
  for (uint32_t idx = 0u; idx < 16u; ++idx) {
    char nameBuf[128] = {};
    if (!winedxca_enumerate_device(isCapture ? 1u : 0u, idx, nameBuf, sizeof(nameBuf)) ||
        nameBuf[0] == '\0') {
      break;
    }
    if (pos > 0u && matchEnumeratedDeviceName(multi, nameBuf)) {
      continue;
    }
    const size_t len = std::strlen(nameBuf);
    if (pos + len + 2u >= cap) {
      break;
    }
    std::memcpy(multi + pos, nameBuf, len + 1u);
    pos += len + 1u;
    if (count == 0u) {
      std::snprintf(defOut, defCap, "%s", nameBuf);
    }
    ++count;
  }
  if (count == 0u) {
    const char* fallback = isCapture ? "dxca Silence Capture" : "dxca CoreAudio";
    const size_t len = std::strlen(fallback);
    std::memcpy(multi, fallback, len + 1u);
    multi[len + 1u] = '\0';
    std::snprintf(defOut, defCap, "%s", fallback);
  } else {
    multi[pos] = '\0';
  }
  cached = true;
}

bool mapCaptureAlFormat(ALenum alFmt,
                        uint32_t* outDxcaFmt,
                        uint32_t* outChannels,
                        uint32_t* outBpf) {
  if (dxca::openal::mapCaptureFormat(static_cast<uint32_t>(alFmt)) == 0u) {
    return false;
  }
  return mapAlFormat(alFmt, outDxcaFmt, outChannels, nullptr, outBpf);
}

uint32_t computeCaptureAvailableSamples(const DxcaSharedCaptureRingHeader* hdr, uint32_t bpf) {
  if (!hdr || hdr->capacityBytes == 0u || bpf == 0u) {
    return 0u;
  }
  const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
  const uint64_t r = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
  return dxca::openal::computeCaptureAvailableSamples(w, r, hdr->capacityBytes, bpf);
}

}  // namespace dxca::openal::detail

using namespace dxca::openal::detail;

extern "C" {

ALCdevice* __cdecl alcOpenDevice(const ALCchar* devicename) {
  OalScopedLock oalLock;
  refreshDeviceListLocked(false);
  if (devicename && *devicename) {
    if (!matchEnumeratedDeviceName(gOutputMultiSz, devicename) &&
        std::strcmp(devicename, "dxca CoreAudio") != 0 &&
        std::strcmp(devicename, "OpenAL Soft") != 0 &&
        std::strcmp(devicename, "Generic Software") != 0 &&
        std::strcmp(devicename, "Generic Hardware") != 0) {
      setAlcError(nullptr, ALC_INVALID_VALUE);
      return nullptr;
    }
  }
  const bool openOk = gDevice.open ? true : (winedxca_session_open() != 0);
  const auto st = dxca::openal::stepDeviceOpen(gDevice.open, openOk);
  if (!st.ok) {
    setAlcError(nullptr, ALC_INVALID_DEVICE);
    return nullptr;
  }
  gDevice.open = st.nextOpen;
  gDevice.isCapture = false;
  gDevice.lastError = ALC_NO_ERROR;
  const char* openedName = (devicename && *devicename) ? devicename : gDefaultOutputName;
  std::snprintf(gDevice.name, sizeof(gDevice.name), "%s", openedName);
  pushGlobalModelLocked();
  return &gDevice;
}

ALCboolean __cdecl alcCloseDevice(ALCdevice* device) {
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return ALC_FALSE;
  }
  const bool wasLoopback = (device == &gLoopbackDevice);
  for (auto& c : gContexts) {
    if (c.active && c.device == device) {
      if (gCurrentContext == &c) {
        gCurrentContext = nullptr;
      }
      c.active = false;
      c.device = nullptr;
    }
  }
  if (gTlsCtxSlot != TLS_OUT_OF_INDEXES) {
    auto* tlsCtx = static_cast<ALCcontext*>(TlsGetValue(gTlsCtxSlot));
    if (tlsCtx && !tlsCtx->active) {
      TlsSetValue(gTlsCtxSlot, nullptr);
    }
  }
  device->open = false;
  device->paused = false;
  if (!wasLoopback) {
    gBuffers.fill(BufferMeta{});
    gSources.fill(SourceMeta{});
    gEffects.fill(EffectMeta{});
    gFilters.fill(FilterMeta{});
    gAuxSlots.fill(AuxSlotMeta{});
    gEaxCommitted = Eax20ListenerProps{};
    gEaxDeferred = Eax20ListenerProps{};
    gEax20Dirty = false;
    gEax30Committed = Eax30ListenerProps{};
    gEax30Deferred = Eax30ListenerProps{};
    gEax30Dirty = false;
    gEax45ContextCommitted = Eax45ContextProps{};
    gEax45ContextDeferred = Eax45ContextProps{};
    gEax45ContextDirty = false;
    gEax45SlotsCommitted.fill(Eax45SlotProps{});
    gEax45SlotsDeferred.fill(Eax45SlotProps{});
    gEax45SlotDirty.fill(false);
    gEaxActive = false;
    winedxca_session_close();
  } else {
    for (auto& b : gBuffers) {
      b.loopbackPcm.clear();
    }
  }
  return ALC_TRUE;
}

ALCcontext* __cdecl alcCreateContext(ALCdevice* device, const ALCint* attrlist) {
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return nullptr;
  }
  if (device == &gLoopbackDevice) {
    if (!attrlist) {
      setAlcError(device, ALC_INVALID_VALUE);
      return nullptr;
    }
    bool hasFreq = false;
    bool hasCh = false;
    bool hasType = false;
    ALCsizei freq = 0;
    ALCenum ch = 0;
    ALCenum ty = 0;
    for (size_t i = 0; attrlist[i] != 0 && i < 64u; i += 2u) {
      const ALCint key = attrlist[i];
      const ALCint val = attrlist[i + 1u];
      if (key == ALC_FREQUENCY) { freq = val; hasFreq = true; }
      else if (key == ALC_FORMAT_CHANNELS_SOFT) { ch = val; hasCh = true; }
      else if (key == ALC_FORMAT_TYPE_SOFT) { ty = val; hasType = true; }
    }
    if (!dxca::openal::validateLoopbackContextAttrs(hasFreq, hasCh, hasType, freq,
                                                    static_cast<uint32_t>(ch),
                                                    static_cast<uint32_t>(ty))) {
      setAlcError(device, ALC_INVALID_VALUE);
      return nullptr;
    }
    gLoopbackDevice.loopbackFreq = static_cast<uint32_t>(freq);
    gLoopbackDevice.loopbackChannels = ch;
    gLoopbackDevice.loopbackType = ty;
  }
  for (auto& c : gContexts) {
    if (!c.active) {
      c.active = true;
      c.device = device;
      c.lastError = AL_NO_ERROR;
      c.generation = gNextContextGen++;
      return &c;
    }
  }
  setAlcError(device, ALC_OUT_OF_MEMORY);
  return nullptr;
}

ALCboolean __cdecl alcMakeContextCurrent(ALCcontext* context) {
  OalScopedLock oalLock;
  if (context != nullptr && !isValidContextLocked(context)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
    return ALC_FALSE;
  }
  gCurrentContext = context;
  return ALC_TRUE;
}

ALCboolean __cdecl alcSetThreadContext(ALCcontext* context) {
  OalScopedLock oalLock;
  if (context != nullptr && !isValidContextLocked(context)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
    return ALC_FALSE;
  }
  if (gTlsCtxSlot == TLS_OUT_OF_INDEXES) {
    return ALC_FALSE;
  }
  TlsSetValue(gTlsCtxSlot, context);
  setTlsCtxGen(context ? context->generation : 0u);
  return ALC_TRUE;
}

ALCcontext* __cdecl alcGetThreadContext(void) {
  OalScopedLock oalLock;
  if (gTlsCtxSlot == TLS_OUT_OF_INDEXES) {
    return nullptr;
  }
  auto* ctx = static_cast<ALCcontext*>(TlsGetValue(gTlsCtxSlot));
  if (!ctx || !isValidContextLocked(ctx) || ctx->generation != getTlsCtxGen()) {
    return nullptr;
  }
  return ctx;
}

void __cdecl alcProcessContext(ALCcontext* context) {
  OalScopedLock oalLock;
  if (!isValidContextLocked(context)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
  }
}

void __cdecl alcSuspendContext(ALCcontext* context) {
  OalScopedLock oalLock;
  if (!isValidContextLocked(context)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
  }
}

void __cdecl alcDestroyContext(ALCcontext* context) {
  OalScopedLock oalLock;
  if (!isValidContextLocked(context)) {
    setAlcError(&gDevice, ALC_INVALID_CONTEXT);
    return;
  }
  if (gCurrentContext == context) {
    gCurrentContext = nullptr;
  }
  if (gTlsCtxSlot != TLS_OUT_OF_INDEXES && TlsGetValue(gTlsCtxSlot) == context) {
    TlsSetValue(gTlsCtxSlot, nullptr);
    setTlsCtxGen(0u);
  }
  context->active = false;
  context->device = nullptr;
  context->generation = 0u;
}

ALCcontext* __cdecl alcGetCurrentContext(void) {
  OalScopedLock oalLock;
  return activeContext();
}

ALCdevice* __cdecl alcGetContextsDevice(ALCcontext* context) {
  OalScopedLock oalLock;
  if (!isValidContextLocked(context)) {
    setAlcError(nullptr, ALC_INVALID_CONTEXT);
    return nullptr;
  }
  return context->device;
}

ALCenum __cdecl alcGetError(ALCdevice* device) {
  OalScopedLock oalLock;
  if (device == &gDevice || device == &gCaptureDevice || device == &gLoopbackDevice) {
    const ALCenum err = device->lastError;
    device->lastError = ALC_NO_ERROR;
    return err;
  }
  const ALCenum err = gAlcGlobalError;
  gAlcGlobalError = ALC_NO_ERROR;
  return err;
}

ALCboolean __cdecl alcIsExtensionPresent(ALCdevice* device, const ALCchar* extname) {
  (void)device;
  if (!extname) {
    return ALC_FALSE;
  }
  if (std::strcmp(extname, "ALC_ENUMERATION_EXT") == 0 ||
      std::strcmp(extname, "ALC_ENUMERATE_ALL_EXT") == 0 ||
      std::strcmp(extname, "ALC_EXT_CAPTURE") == 0 ||
      std::strcmp(extname, "ALC_EXT_DISCONNECT") == 0 ||
      std::strcmp(extname, "ALC_EXT_THREAD_LOCAL_CONTEXT") == 0 ||
      std::strcmp(extname, "ALC_SOFT_HRTF") == 0 ||
      std::strcmp(extname, "ALC_SOFT_pause_device") == 0 ||
      std::strcmp(extname, "ALC_SOFT_loopback") == 0) {
    return ALC_TRUE;
  }
  if (std::strcmp(extname, "ALC_EXT_EFX") == 0) {
    return isEaxEnabled() ? ALC_TRUE : ALC_FALSE;
  }
  return ALC_FALSE;
}

void* __cdecl alcGetProcAddress(ALCdevice* device, const ALCchar* funcname) {
  (void)device;
  if (!funcname) {
    return nullptr;
  }
  struct AlcProc {
    const char* name;
    void* fn;
  };
  static const AlcProc kTable[] = {
      {"alcOpenDevice", reinterpret_cast<void*>(&alcOpenDevice)},
      {"alcCloseDevice", reinterpret_cast<void*>(&alcCloseDevice)},
      {"alcCreateContext", reinterpret_cast<void*>(&alcCreateContext)},
      {"alcMakeContextCurrent", reinterpret_cast<void*>(&alcMakeContextCurrent)},
      {"alcProcessContext", reinterpret_cast<void*>(&alcProcessContext)},
      {"alcSuspendContext", reinterpret_cast<void*>(&alcSuspendContext)},
      {"alcDestroyContext", reinterpret_cast<void*>(&alcDestroyContext)},
      {"alcGetCurrentContext", reinterpret_cast<void*>(&alcGetCurrentContext)},
      {"alcGetContextsDevice", reinterpret_cast<void*>(&alcGetContextsDevice)},
      {"alcGetError", reinterpret_cast<void*>(&alcGetError)},
      {"alcIsExtensionPresent", reinterpret_cast<void*>(&alcIsExtensionPresent)},
      {"alcGetProcAddress", reinterpret_cast<void*>(&alcGetProcAddress)},
      {"alcGetEnumValue", reinterpret_cast<void*>(&alcGetEnumValue)},
      {"alcGetString", reinterpret_cast<void*>(&alcGetString)},
      {"alcGetIntegerv", reinterpret_cast<void*>(&alcGetIntegerv)},
      {"alcSetThreadContext", reinterpret_cast<void*>(&alcSetThreadContext)},
      {"alcGetThreadContext", reinterpret_cast<void*>(&alcGetThreadContext)},
      {"alcCaptureOpenDevice", reinterpret_cast<void*>(&alcCaptureOpenDevice)},
      {"alcCaptureCloseDevice", reinterpret_cast<void*>(&alcCaptureCloseDevice)},
      {"alcCaptureStart", reinterpret_cast<void*>(&alcCaptureStart)},
      {"alcCaptureStop", reinterpret_cast<void*>(&alcCaptureStop)},
      {"alcCaptureSamples", reinterpret_cast<void*>(&alcCaptureSamples)},
      {"alcGetStringiSOFT", reinterpret_cast<void*>(&alcGetStringiSOFT)},
      {"alcResetDeviceSOFT", reinterpret_cast<void*>(&alcResetDeviceSOFT)},
      {"alcDevicePauseSOFT", reinterpret_cast<void*>(&alcDevicePauseSOFT)},
      {"alcDeviceResumeSOFT", reinterpret_cast<void*>(&alcDeviceResumeSOFT)},
      {"alcLoopbackOpenDeviceSOFT", reinterpret_cast<void*>(&alcLoopbackOpenDeviceSOFT)},
      {"alcIsRenderFormatSupportedSOFT", reinterpret_cast<void*>(&alcIsRenderFormatSupportedSOFT)},
      {"alcRenderSamplesSOFT", reinterpret_cast<void*>(&alcRenderSamplesSOFT)},
  };
  for (const auto& e : kTable) {
    if (std::strcmp(funcname, e.name) == 0) {
      return e.fn;
    }
  }
  return alGetProcAddress(funcname);
}

ALCenum __cdecl alcGetEnumValue(ALCdevice* device, const ALCchar* enumname) {
  (void)device;
  if (!enumname) {
    return 0;
  }
  struct EnumEntry {
    const char* name;
    ALCenum val;
  };
  static const EnumEntry kEnums[] = {
      {"ALC_FALSE", ALC_FALSE},
      {"ALC_TRUE", ALC_TRUE},
      {"ALC_FREQUENCY", ALC_FREQUENCY},
      {"ALC_REFRESH", ALC_REFRESH},
      {"ALC_SYNC", ALC_SYNC},
      {"ALC_MONO_SOURCES", ALC_MONO_SOURCES},
      {"ALC_STEREO_SOURCES", ALC_STEREO_SOURCES},
      {"ALC_NO_ERROR", ALC_NO_ERROR},
      {"ALC_INVALID_DEVICE", ALC_INVALID_DEVICE},
      {"ALC_INVALID_CONTEXT", ALC_INVALID_CONTEXT},
      {"ALC_INVALID_ENUM", ALC_INVALID_ENUM},
      {"ALC_INVALID_VALUE", ALC_INVALID_VALUE},
      {"ALC_OUT_OF_MEMORY", ALC_OUT_OF_MEMORY},
      {"ALC_MAJOR_VERSION", ALC_MAJOR_VERSION},
      {"ALC_MINOR_VERSION", ALC_MINOR_VERSION},
      {"ALC_ATTRIBUTES_SIZE", ALC_ATTRIBUTES_SIZE},
      {"ALC_ALL_ATTRIBUTES", ALC_ALL_ATTRIBUTES},
      {"ALC_DEFAULT_DEVICE_SPECIFIER", ALC_DEFAULT_DEVICE_SPECIFIER},
      {"ALC_DEVICE_SPECIFIER", ALC_DEVICE_SPECIFIER},
      {"ALC_EXTENSIONS", ALC_EXTENSIONS},
      {"ALC_DEFAULT_ALL_DEVICES_SPECIFIER", ALC_DEFAULT_ALL_DEVICES_SPECIFIER},
      {"ALC_ALL_DEVICES_SPECIFIER", ALC_ALL_DEVICES_SPECIFIER},
      {"ALC_CONNECTED", ALC_CONNECTED},
      {"ALC_EFX_MAJOR_VERSION", ALC_EFX_MAJOR_VERSION},
      {"ALC_EFX_MINOR_VERSION", ALC_EFX_MINOR_VERSION},
      {"ALC_MAX_AUXILIARY_SENDS", ALC_MAX_AUXILIARY_SENDS},
      {"ALC_CAPTURE_DEVICE_SPECIFIER", ALC_CAPTURE_DEVICE_SPECIFIER},
      {"ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER", ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER},
      {"ALC_CAPTURE_SAMPLES", ALC_CAPTURE_SAMPLES},
      {"ALC_FORMAT_CHANNELS_SOFT", ALC_FORMAT_CHANNELS_SOFT},
      {"ALC_FORMAT_TYPE_SOFT", ALC_FORMAT_TYPE_SOFT},
      {"ALC_BYTE_SOFT", ALC_BYTE_SOFT},
      {"ALC_UNSIGNED_BYTE_SOFT", ALC_UNSIGNED_BYTE_SOFT},
      {"ALC_SHORT_SOFT", ALC_SHORT_SOFT},
      {"ALC_UNSIGNED_SHORT_SOFT", ALC_UNSIGNED_SHORT_SOFT},
      {"ALC_INT_SOFT", ALC_INT_SOFT},
      {"ALC_UNSIGNED_INT_SOFT", ALC_UNSIGNED_INT_SOFT},
      {"ALC_FLOAT_SOFT", ALC_FLOAT_SOFT},
      {"ALC_MONO_SOFT", ALC_MONO_SOFT},
      {"ALC_STEREO_SOFT", ALC_STEREO_SOFT},
      {"ALC_QUAD_SOFT", ALC_QUAD_SOFT},
      {"ALC_5POINT1_SOFT", ALC_5POINT1_SOFT},
      {"ALC_6POINT1_SOFT", ALC_6POINT1_SOFT},
      {"ALC_7POINT1_SOFT", ALC_7POINT1_SOFT},
      {"ALC_HRTF_SOFT", ALC_HRTF_SOFT},
      {"ALC_DONT_CARE_SOFT", ALC_DONT_CARE_SOFT},
      {"ALC_HRTF_STATUS_SOFT", ALC_HRTF_STATUS_SOFT},
      {"ALC_HRTF_DISABLED_SOFT", ALC_HRTF_DISABLED_SOFT},
      {"ALC_HRTF_ENABLED_SOFT", ALC_HRTF_ENABLED_SOFT},
      {"ALC_HRTF_DENIED_SOFT", ALC_HRTF_DENIED_SOFT},
      {"ALC_HRTF_REQUIRED_SOFT", ALC_HRTF_REQUIRED_SOFT},
      {"ALC_HRTF_HEADPHONES_DETECTED_SOFT", ALC_HRTF_HEADPHONES_DETECTED_SOFT},
      {"ALC_HRTF_UNSUPPORTED_FORMAT_SOFT", ALC_HRTF_UNSUPPORTED_FORMAT_SOFT},
      {"ALC_NUM_HRTF_SPECIFIERS_SOFT", ALC_NUM_HRTF_SPECIFIERS_SOFT},
      {"ALC_HRTF_SPECIFIER_SOFT", ALC_HRTF_SPECIFIER_SOFT},
      {"ALC_HRTF_ID_SOFT", ALC_HRTF_ID_SOFT},
  };
  for (const auto& e : kEnums) {
    if (std::strcmp(enumname, e.name) == 0) {
      return e.val;
    }
  }
  return 0;
}

const ALCchar* __cdecl alcGetString(ALCdevice* device, ALCenum param) {
  OalScopedLock oalLock;
  refreshDeviceListLocked(false);
  refreshDeviceListLocked(true);
  const ALCchar* result = nullptr;
  switch (param) {
    case ALC_DEFAULT_DEVICE_SPECIFIER:
    case ALC_DEFAULT_ALL_DEVICES_SPECIFIER:
      result = gDefaultOutputName;
      break;
    case ALC_DEVICE_SPECIFIER:
    case ALC_ALL_DEVICES_SPECIFIER:
      result = (device == &gDevice) ? gDevice.name
                                    : ((device == &gLoopbackDevice) ? gLoopbackDevice.name
                                                                    : gOutputMultiSz);
      break;
    case ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER:
      result = gDefaultCaptureName;
      break;
    case ALC_CAPTURE_DEVICE_SPECIFIER:
      result = (device == &gCaptureDevice) ? gCaptureDevice.name : gCaptureMultiSz;
      break;
    case ALC_EXTENSIONS:
      result = isEaxEnabled() ? kAlcExtensionsWithEfx : kAlcExtensionsNoEfx;
      break;
    case ALC_NO_ERROR:
      result = "No Error";
      break;
    case ALC_INVALID_DEVICE:
      result = "Invalid Device";
      break;
    case ALC_INVALID_CONTEXT:
      result = "Invalid Context";
      break;
    case ALC_INVALID_ENUM:
      result = "Invalid Enum";
      break;
    case ALC_INVALID_VALUE:
      result = "Invalid Value";
      break;
    case ALC_OUT_OF_MEMORY:
      result = "Out of Memory";
      break;
    default:
      setAlcError(device, ALC_INVALID_ENUM);
      break;
  }
  return result;
}

void __cdecl alcGetIntegerv(ALCdevice* device, ALCenum param, ALCsizei size, ALCint* values) {
  OalScopedLock oalLock;
  if (!values || size <= 0) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  const ALCint defaultSr = (cfg && cfg->sampleRate > 0u) ? static_cast<ALCint>(cfg->sampleRate) : 48000;
  const ALCint freq = (device == &gLoopbackDevice)
                          ? static_cast<ALCint>(gLoopbackDevice.loopbackFreq)
                          : defaultSr;
  const ALCint maxSends = isEaxEnabled() ? static_cast<ALCint>(kMaxAuxSends) : 0;
  const ALCint monoSources = static_cast<ALCint>(DXCA_OPENAL_VOICE_COUNT);
  const ALCint stereoSources = static_cast<ALCint>(DXCA_OPENAL_VOICE_COUNT);
  const ALCint attrs[13] = {
      ALC_FREQUENCY, freq,
      ALC_REFRESH, 60,
      ALC_SYNC, ALC_FALSE,
      ALC_MONO_SOURCES, monoSources,
      ALC_STEREO_SOURCES, stereoSources,
      ALC_MAX_AUXILIARY_SENDS, maxSends,
      0,
  };
  switch (param) {
    case ALC_MAJOR_VERSION:
      values[0] = 1;
      break;
    case ALC_MINOR_VERSION:
      values[0] = 1;
      break;
    case ALC_FREQUENCY:
      values[0] = freq;
      break;
    case ALC_REFRESH:
      values[0] = 60;
      break;
    case ALC_SYNC:
      values[0] = ALC_FALSE;
      break;
    case ALC_MONO_SOURCES:
      values[0] = monoSources;
      break;
    case ALC_STEREO_SOURCES:
      values[0] = stereoSources;
      break;
    case ALC_ATTRIBUTES_SIZE:
      values[0] = 13;
      break;
    case ALC_ALL_ATTRIBUTES:
      if (size < 13) {
        setAlcError(device, ALC_INVALID_VALUE);
        return;
      }
      std::memcpy(values, attrs, sizeof(attrs));
      break;
    case ALC_CONNECTED:
      values[0] = 1;
      break;
    case ALC_FORMAT_CHANNELS_SOFT:
      values[0] = (device == &gLoopbackDevice) ? gLoopbackDevice.loopbackChannels : ALC_STEREO_SOFT;
      break;
    case ALC_FORMAT_TYPE_SOFT:
      values[0] = (device == &gLoopbackDevice) ? gLoopbackDevice.loopbackType : ALC_FLOAT_SOFT;
      break;
    case ALC_EFX_MAJOR_VERSION:
      values[0] = isEaxEnabled() ? 1 : 0;
      break;
    case ALC_EFX_MINOR_VERSION:
      values[0] = 0;
      break;
    case ALC_MAX_AUXILIARY_SENDS:
      values[0] = maxSends;
      break;
    case ALC_HRTF_SOFT:
    case ALC_HRTF_STATUS_SOFT: {
      const bool on = cfg && cfg->hrtfMode != 0u;
      if (param == ALC_HRTF_SOFT) {
        values[0] = on ? ALC_TRUE : ALC_FALSE;
      } else {
        values[0] = on ? ALC_HRTF_ENABLED_SOFT : ALC_HRTF_DISABLED_SOFT;
      }
      break;
    }
    case ALC_NUM_HRTF_SPECIFIERS_SOFT:
      values[0] = 1;
      break;
    case ALC_HRTF_ID_SOFT:
      values[0] = 0;
      break;
    case ALC_CAPTURE_SAMPLES: {
      if (device != &gCaptureDevice || !gCaptureDevice.open) {
        setAlcError(device, ALC_INVALID_DEVICE);
        return;
      }
      const DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
      values[0] = static_cast<ALCint>(
          computeCaptureAvailableSamples(hdr, gCaptureDevice.captureBytesPerFrame));
      break;
    }
    default:
      setAlcError(device, ALC_INVALID_ENUM);
      break;
  }
}

ALCdevice* __cdecl alcCaptureOpenDevice(const ALCchar* devicename,
                                        ALCuint frequency,
                                        ALCenum format,
                                        ALCsizei buffersize) {
  uint32_t dxcaFmt = 0u;
  uint32_t ch = 0u;
  uint32_t bpf = 0u;
  const bool fmtValid = mapCaptureAlFormat(format, &dxcaFmt, &ch, &bpf);
  if (!dxca::openal::validateCaptureOpen(static_cast<int32_t>(frequency), buffersize, true, true)) {
    setAlcError(nullptr, ALC_INVALID_VALUE);
    return nullptr;
  }
  if (!fmtValid) {
    setAlcError(nullptr, ALC_INVALID_ENUM);
    return nullptr;
  }

  OalScopedLock oalLock;
  refreshDeviceListLocked(true);
  const bool nameValid =
      (!devicename || !*devicename ||
       matchEnumeratedDeviceName(gCaptureMultiSz, devicename) ||
       std::strcmp(devicename, "dxca Silence Capture") == 0 ||
       std::strcmp(devicename, "OpenAL Soft") == 0);
  if (!dxca::openal::validateCaptureOpen(static_cast<int32_t>(frequency), buffersize, fmtValid,
                                         nameValid)) {
    setAlcError(nullptr, ALC_INVALID_VALUE);
    return nullptr;
  }
  const bool openOk = gCaptureDevice.open ? true : (winedxca_session_open() != 0);
  const auto st = dxca::openal::stepDeviceOpen(gCaptureDevice.open, openOk);
  if (!st.ok) {
    setAlcError(nullptr, ALC_INVALID_DEVICE);
    return nullptr;
  }

  gCaptureDevice.open = st.nextOpen;
  gCaptureDevice.isCapture = true;
  gCaptureDevice.lastError = ALC_NO_ERROR;
  gCaptureDevice.captureSampleRate = frequency;
  gCaptureDevice.captureDxcaFmt = dxcaFmt;
  gCaptureDevice.captureChannels = ch;
  gCaptureDevice.captureBytesPerFrame = bpf;
  gCaptureDevice.captureRunning = false;
  std::snprintf(gCaptureDevice.name, sizeof(gCaptureDevice.name), "%s",
                (devicename && *devicename) ? devicename : gDefaultCaptureName);

  DxcaCmdCaptureControlPayload cap{DXCA_CAPTURE_ACT_CONFIGURE, frequency, ch, dxcaFmt};
  winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cap, sizeof(cap), 1, nullptr);
  return &gCaptureDevice;
}

ALCboolean __cdecl alcCaptureCloseDevice(ALCdevice* device) {
  OalScopedLock oalLock;
  if (device != &gCaptureDevice || !gCaptureDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return ALC_FALSE;
  }
  if (gCaptureDevice.captureRunning) {
    DxcaCmdCaptureControlPayload stopCmd{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
    winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &stopCmd, sizeof(stopCmd), 1, nullptr);
  }
  gCaptureDevice.open = false;
  gCaptureDevice.captureRunning = false;
  winedxca_session_close();
  return ALC_TRUE;
}

void __cdecl alcCaptureStart(ALCdevice* device) {
  OalScopedLock oalLock;
  if (device != &gCaptureDevice || !gCaptureDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  const auto tr = dxca::openal::stepCaptureRunState(gCaptureDevice.captureRunning, true);
  gCaptureDevice.captureRunning = tr.nextRunning;
  if (!tr.shouldEmit) {
    return;
  }
  DxcaCmdCaptureControlPayload cmd{DXCA_CAPTURE_ACT_START, gCaptureDevice.captureSampleRate,
                                   gCaptureDevice.captureChannels, gCaptureDevice.captureDxcaFmt};
  winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cmd, sizeof(cmd), 1, nullptr);
}

void __cdecl alcCaptureStop(ALCdevice* device) {
  OalScopedLock oalLock;
  if (device != &gCaptureDevice || !gCaptureDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  const auto tr = dxca::openal::stepCaptureRunState(gCaptureDevice.captureRunning, false);
  gCaptureDevice.captureRunning = tr.nextRunning;
  if (!tr.shouldEmit) {
    return;
  }
  DxcaCmdCaptureControlPayload cmd{DXCA_CAPTURE_ACT_STOP, 0u, 0u, 0u};
  winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cmd, sizeof(cmd), 1, nullptr);
}

void __cdecl alcCaptureSamples(ALCdevice* device, ALCvoid* buffer, ALCsizei samples) {
  if (device != &gCaptureDevice) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  if (samples < 0 || (samples > 0 && !buffer)) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }
  OalScopedLock oalLock;
  if (!gCaptureDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  if (samples == 0) {
    return;
  }
  DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
  const uint8_t* ringData = winedxca_get_capture_ring_data();
  const uint32_t bpf = gCaptureDevice.captureBytesPerFrame;
  if (!hdr || !ringData || hdr->capacityBytes == 0u || bpf == 0u) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }

  const uint64_t w = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
  const uint64_t r = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
  const auto plan = dxca::openal::stepCaptureSamples(w, r, hdr->capacityBytes, bpf,
                                                     static_cast<uint32_t>(samples));
  if (!plan.ok) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }

  auto* dst = static_cast<uint8_t*>(buffer);
  std::memcpy(dst, ringData + plan.pos, static_cast<size_t>(plan.firstLen));
  if (plan.secondLen > 0u) {
    std::memcpy(dst + plan.firstLen, ringData, static_cast<size_t>(plan.secondLen));
  }
  __atomic_store_n(&hdr->readByteOffset, plan.nextReadOff, __ATOMIC_RELEASE);
}

const ALCchar* __cdecl alcGetStringiSOFT(ALCdevice* device, ALCenum paramName, ALCsizei index) {
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return nullptr;
  }
  if (paramName != ALC_HRTF_SPECIFIER_SOFT) {
    setAlcError(device, ALC_INVALID_ENUM);
    return nullptr;
  }
  if (index != 0) {
    setAlcError(device, ALC_INVALID_VALUE);
    return nullptr;
  }
  return "dxca Built-in Head-Shadow HRTF";
}

ALCboolean __cdecl alcResetDeviceSOFT(ALCdevice* device, const ALCint* attrList) {
  (void)attrList;
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return ALC_FALSE;
  }
  return ALC_TRUE;
}

void __cdecl alcDevicePauseSOFT(ALCdevice* device) {
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  const auto tr = dxca::openal::stepDevicePause(device->paused, true);
  device->paused = tr.nextPaused;
  if (!tr.shouldTransition) {
    return;
  }
  device->pausedOnSuspend.fill(false);
  for (ALuint i = kOpenAlVoiceBase; i < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++i) {
    if (gSources[i].allocated && querySourceStateLocked(i, gSources[i]) == AL_PLAYING) {
      device->pausedOnSuspend[i] = true;
      gSources[i].expectedState = AL_PAUSED;
      if (device == &gDevice) {
        uint32_t seq = 0u;
        winedxca_submit_packet(DXCA_CMD_VOICE_PAUSE, i, nullptr, 0u, 1, &seq);
        gSources[i].lastLifecycleSeq = seq;
      }
    }
  }
}

void __cdecl alcDeviceResumeSOFT(ALCdevice* device) {
  OalScopedLock oalLock;
  if (!isOutputDeviceOpen(device)) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  const auto tr = dxca::openal::stepDevicePause(device->paused, false);
  device->paused = tr.nextPaused;
  if (!tr.shouldTransition) {
    return;
  }
  for (ALuint i = kOpenAlVoiceBase; i < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++i) {
    if (device->pausedOnSuspend[i] && gSources[i].allocated && gSources[i].expectedState == AL_PAUSED) {
      gSources[i].expectedState = AL_PLAYING;
      if (device == &gDevice) {
        uint32_t seq = 0u;
        winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, i, nullptr, 0u, 1, &seq);
        gSources[i].lastLifecycleSeq = seq;
      }
    }
    device->pausedOnSuspend[i] = false;
  }
}

ALCboolean __cdecl alcIsRenderFormatSupportedSOFT(
    ALCdevice* device, ALCsizei freq, ALCenum channels, ALCenum type) {
  OalScopedLock oalLock;
  if (device != &gLoopbackDevice || !gLoopbackDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return ALC_FALSE;
  }
  return dxca::openal::validateLoopbackFormat(freq, static_cast<uint32_t>(channels),
                                              static_cast<uint32_t>(type))
             ? ALC_TRUE
             : ALC_FALSE;
}

ALCdevice* __cdecl alcLoopbackOpenDeviceSOFT(const ALCchar* deviceName) {
  OalScopedLock oalLock;
  const auto st = dxca::openal::stepDeviceOpen(gLoopbackDevice.open, true);
  if (st.callSessionOpen) {
    gLoopbackDevice = ALCdevice_struct{};
    gLoopbackDevice.open = st.nextOpen;
    gLoopbackDevice.isLoopback = true;
  }
  gLoopbackDevice.lastError = ALC_NO_ERROR;
  std::snprintf(gLoopbackDevice.name, sizeof(gLoopbackDevice.name), "%s",
                (deviceName && *deviceName) ? deviceName : "dxca Loopback");
  return &gLoopbackDevice;
}

void __cdecl alcRenderSamplesSOFT(ALCdevice* device, ALCvoid* buffer, ALCsizei samples) {
  OalScopedLock oalLock;
  if (!device || device != &gLoopbackDevice || !gLoopbackDevice.open) {
    setAlcError(device, ALC_INVALID_DEVICE);
    return;
  }
  if (!buffer || samples < 0) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }
  if (samples == 0) {
    return;
  }
  const uint32_t dstCh = loopbackChannelCount(gLoopbackDevice.loopbackChannels);
  if (!dxca::openal::validateLoopbackRenderArgs(static_cast<uint32_t>(samples), dstCh)) {
    setAlcError(device, ALC_INVALID_VALUE);
    return;
  }
  const double dstSr = static_cast<double>(std::max<uint32_t>(1u, gLoopbackDevice.loopbackFreq));
  std::vector<float> mix(static_cast<size_t>(samples) * dstCh, 0.0f);

  if (!gLoopbackDevice.paused) {
    for (ALuint sid = kOpenAlVoiceBase; sid < kOpenAlVoiceBase + DXCA_OPENAL_VOICE_COUNT; ++sid) {
      SourceMeta& s = gSources[sid];
      if (!s.allocated || s.expectedState != AL_PLAYING) {
        continue;
      }
      const ALuint bid = s.queueMode
                             ? (s.loopbackQueueIdx < s.fifoCount
                                    ? s.fifo[(s.fifoHead + s.loopbackQueueIdx) % kMaxSourceFifo]
                                    : 0u)
                             : s.staticBufferId;
      if (!dxca::openal::validateObjectId(bid, kOpenAlBufferBase, DXCA_OPENAL_BUFFER_COUNT) ||
          !gBuffers[bid].allocated) {
        continue;
      }
      const BufferMeta& buf = gBuffers[bid];
      if (buf.frameCount == 0u || buf.loopbackPcm.empty()) {
        s.expectedState = AL_STOPPED;
        continue;
      }
      // OpenAL 1.1: clamp source gain to [minGain, maxGain] BEFORE listener gain.
      const float gain = std::clamp(s.gain, s.minGain, s.maxGain) * gListener.gain;
      const float pan = std::clamp(s.pos[0], -1.0f, 1.0f);
      const float panL = dstCh >= 2u ? std::sqrt(std::max(0.0f, 0.5f * (1.0f - pan))) : 1.0f;
      const float panR = dstCh >= 2u ? std::sqrt(std::max(0.0f, 0.5f * (1.0f + pan))) : 1.0f;

      for (ALCsizei f = 0; f < samples; ++f) {
        ALuint curBid = 0u;
        const BufferMeta* curBufPtr = nullptr;
        uint32_t curLoopStart = 0u;
        uint32_t curLoopEnd = 0u;
        uint32_t curLoopSpan = 0u;
        double curStep = 1.0;
        bool sourceStopped = false;
        uint32_t queueHops = 0u;
        while (true) {
          curBid = s.queueMode
                       ? (s.loopbackQueueIdx < s.fifoCount
                              ? s.fifo[(s.fifoHead + s.loopbackQueueIdx) % kMaxSourceFifo]
                              : 0u)
                       : s.staticBufferId;
          if (!dxca::openal::validateObjectId(curBid, kOpenAlBufferBase,
                                              DXCA_OPENAL_BUFFER_COUNT) ||
              !gBuffers[curBid].allocated) {
            s.expectedState = AL_STOPPED;
            s.loopbackFramePos = 0.0;
            sourceStopped = true;
            break;
          }
          curBufPtr = &gBuffers[curBid];
          if (curBufPtr->frameCount == 0u || curBufPtr->loopbackPcm.empty()) {
            s.expectedState = AL_STOPPED;
            s.loopbackFramePos = 0.0;
            sourceStopped = true;
            break;
          }
          const auto lspan = dxca::openal::resolveLoopbackLoopSpan(
              s.queueMode, static_cast<uint32_t>(std::max<ALint>(0, curBufPtr->loopStart)),
              static_cast<uint32_t>(std::max<ALint>(0, curBufPtr->loopEnd)),
              curBufPtr->frameCount);
          curLoopStart = static_cast<uint32_t>(lspan.startPos);
          curLoopEnd = static_cast<uint32_t>(lspan.endPos);
          curLoopSpan = static_cast<uint32_t>(lspan.span);
          const double rawStep =
              static_cast<double>(s.pitch) * (static_cast<double>(curBufPtr->sampleRate) / dstSr);
          curStep = std::clamp(std::isfinite(rawStep) ? rawStep : 1.0, 0.01, 100000.0);
          if (s.loopbackFramePos >= static_cast<double>(curBufPtr->frameCount)) {
            if (s.queueMode && s.fifoCount > 0u) {
              s.loopbackFramePos -= static_cast<double>(curBufPtr->frameCount);
              const auto adv = dxca::openal::stepLoopback(s.fifoCount, s.loopbackQueueIdx, 0u,
                                                          false, 2u, 0u);
              s.loopbackQueueIdx = static_cast<uint32_t>(adv.queueIdx);
              if (s.loopbackQueueIdx >= s.fifoCount) {
                if (s.looping != 0u) {
                  s.loopbackQueueIdx = 0u;
                } else {
                  s.expectedState = AL_STOPPED;
                  s.loopbackFramePos = 0.0;
                  sourceStopped = true;
                  break;
                }
              }
              if (++queueHops > s.fifoCount + 1u) {
                s.loopbackFramePos = 0.0;
                break;
              }
              continue;
            } else if (s.looping != 0u && curLoopSpan > 0u) {
              const uint64_t posM = static_cast<uint64_t>(
                  std::clamp(s.loopbackFramePos * 1000.0, 0.0, 1.0e15));
              const auto adv = dxca::openal::stepLoopbackAdvance(
                  posM, 0u, static_cast<uint64_t>(curLoopStart) * 1000ull,
                  static_cast<uint64_t>(curLoopEnd) * 1000ull, true);
              s.loopbackFramePos = static_cast<double>(adv.nextPosMilli) * 0.001;
              break;
            } else {
              s.expectedState = AL_STOPPED;
              s.loopbackFramePos = 0.0;
              sourceStopped = true;
              break;
            }
          }
          break;
        }
        if (sourceStopped || !curBufPtr) {
          break;
        }
        const BufferMeta& curBuf = *curBufPtr;
        const uint32_t curSrcCh = std::min<uint32_t>(std::max<uint32_t>(1u, curBuf.channels), 2u);
        const uint32_t clampedFp =
            (s.loopbackFramePos <= 0.0)
                ? 0u
                : static_cast<uint32_t>(
                      std::min<double>(s.loopbackFramePos, static_cast<double>(curBuf.frameCount)));
        const auto rp = dxca::openal::stepLoopbackReadIndices(clampedFp, curBuf.frameCount);
        const uint32_t idx0 = static_cast<uint32_t>(rp.idx0);
        const uint32_t idx1 = static_cast<uint32_t>(rp.idx1);
        const float frac =
            std::clamp(static_cast<float>(s.loopbackFramePos - static_cast<double>(idx0)), 0.0f, 1.0f);
        const float* p0 = curBuf.loopbackPcm.data() + static_cast<size_t>(idx0) * curSrcCh;
        const float* p1 = curBuf.loopbackPcm.data() + static_cast<size_t>(idx1) * curSrcCh;
        const float sampL = p0[0] + (p1[0] - p0[0]) * frac;
        const float sampR = (curSrcCh > 1u) ? (p0[1] + (p1[1] - p0[1]) * frac) : sampL;
        if (dstCh == 1u) {
          mix[static_cast<size_t>(f)] += 0.5f * (sampL + sampR) * gain;
        } else {
          mix[static_cast<size_t>(f) * dstCh + 0u] += sampL * gain * panL;
          mix[static_cast<size_t>(f) * dstCh + 1u] += sampR * gain * panR;
        }
        if (!s.queueMode && curLoopSpan > 0u) {
          const uint64_t posM = static_cast<uint64_t>(
              std::clamp(s.loopbackFramePos * 1000.0, 0.0, 1.0e15));
          const uint64_t stepM = static_cast<uint64_t>(std::llround(curStep * 1000.0));
          const auto adv = dxca::openal::stepLoopbackAdvance(
              posM, stepM, static_cast<uint64_t>(curLoopStart) * 1000ull,
              static_cast<uint64_t>(curLoopEnd) * 1000ull, s.looping != 0u);
          s.loopbackFramePos = static_cast<double>(adv.nextPosMilli) * 0.001;
          if (adv.reachedEnd) {
            s.expectedState = AL_STOPPED;
            s.loopbackFramePos = 0.0;
            break;
          }
        } else {
          s.loopbackFramePos += curStep;
        }
      }
    }
  }

  const size_t total = mix.size();
  switch (gLoopbackDevice.loopbackType) {
    case ALC_FLOAT_SOFT:
      std::memcpy(buffer, mix.data(), total * sizeof(float));
      break;
    case ALC_SHORT_SOFT: {
      auto* out = static_cast<int16_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const long v = std::lround(std::clamp(mix[i], -1.0f, 1.0f) * 32767.0f);
        out[i] = static_cast<int16_t>(std::clamp(v, -32768l, 32767l));
      }
      break;
    }
    case ALC_UNSIGNED_SHORT_SOFT: {
      auto* out = static_cast<uint16_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const long v = std::lround(std::clamp(mix[i], -1.0f, 1.0f) * 32767.0f) + 32768l;
        out[i] = static_cast<uint16_t>(std::clamp(v, 0l, 65535l));
      }
      break;
    }
    case ALC_BYTE_SOFT: {
      auto* out = static_cast<int8_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const long v = std::lround(std::clamp(mix[i], -1.0f, 1.0f) * 127.0f);
        out[i] = static_cast<int8_t>(std::clamp(v, -128l, 127l));
      }
      break;
    }
    case ALC_UNSIGNED_BYTE_SOFT: {
      auto* out = static_cast<uint8_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const long v = std::lround(std::clamp(mix[i], -1.0f, 1.0f) * 127.0f) + 128l;
        out[i] = static_cast<uint8_t>(std::clamp(v, 0l, 255l));
      }
      break;
    }
    case ALC_INT_SOFT: {
      auto* out = static_cast<int32_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const double v = static_cast<double>(std::clamp(mix[i], -1.0f, 1.0f)) * 2147483647.0;
        out[i] = static_cast<int32_t>(std::llround(v));
      }
      break;
    }
    case ALC_UNSIGNED_INT_SOFT: {
      auto* out = static_cast<uint32_t*>(buffer);
      for (size_t i = 0; i < total; ++i) {
        const double v =
            static_cast<double>(std::clamp(mix[i], -1.0f, 1.0f)) * 2147483647.0 + 2147483648.0;
        out[i] = static_cast<uint32_t>(std::clamp(std::llround(v), 0ll, 4294967295ll));
      }
      break;
    }
    default:
      setAlcError(device, ALC_INVALID_VALUE);
      break;
  }
}

}  // extern "C"
