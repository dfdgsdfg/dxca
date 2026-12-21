// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-ASIO-1.1, F-ASIO-2.1 | lean: DxcaCore.FrontendProtocols, DxcaCore.PeripheralSemantics | tla: AsioDoubleBufferPump.tla
#pragma once

#include "dxca/generated/frontend_math.generated.hpp"
#include "dxca/generated/peripheral_sem.generated.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace dxca::asio {

inline constexpr uint32_t kMaxInputChannels = 2u;
inline constexpr uint32_t kMaxOutputChannels = 2u;
inline constexpr long kMinBufferFrames = 64;
inline constexpr long kMaxBufferFrames = 2048;
inline constexpr long kPreferredBufferFrames = 256;
inline constexpr long kBufferGranularity = 64;

inline constexpr int32_t kAsioOk = 0;
inline constexpr int32_t kAsioSuccess = 0x3f4847a0;
inline constexpr int32_t kAsioNotPresent = -1000;
inline constexpr int32_t kAsioHwm = -999;
inline constexpr int32_t kAsioInvalidParameter = -998;
inline constexpr int32_t kAsioInvalidMode = -997;
inline constexpr int32_t kAsioSpNotAdvancing = -996;
inline constexpr int32_t kAsioNoClock = -995;
inline constexpr int32_t kAsioNoMemory = -994;

inline constexpr long kAsioSampleTypeInt32Lsb = 18;

inline constexpr long kAsioMsgSelectorSupported = 1;
inline constexpr long kAsioMsgEngineVersion = 2;
inline constexpr long kAsioMsgResetRequest = 3;
inline constexpr long kAsioMsgBufferSizeChange = 4;
inline constexpr long kAsioMsgResyncRequest = 5;
inline constexpr long kAsioMsgLatenciesChanged = 6;
inline constexpr long kAsioMsgSupportsTimeInfo = 7;
inline constexpr long kAsioMsgSupportsTimeCode = 8;

inline constexpr long kAsioFutureEnableTimeCodeRead = 1;
inline constexpr long kAsioFutureDisableTimeCodeRead = 2;
inline constexpr long kAsioFutureSetInputMonitor = 3;
inline constexpr long kAsioFutureTransport = 4;
inline constexpr long kAsioFutureSetInputGain = 5;
inline constexpr long kAsioFutureGetInputMeter = 6;
inline constexpr long kAsioFutureSetOutputGain = 7;
inline constexpr long kAsioFutureGetOutputMeter = 8;
inline constexpr long kAsioFutureCanInputMonitor = 9;
inline constexpr long kAsioFutureCanTimeInfo = 10;
inline constexpr long kAsioFutureCanTimeCode = 11;
inline constexpr long kAsioFutureCanTransport = 12;
inline constexpr long kAsioFutureCanInputGain = 13;
inline constexpr long kAsioFutureCanInputMeter = 14;
inline constexpr long kAsioFutureCanOutputGain = 15;
inline constexpr long kAsioFutureCanOutputMeter = 16;
inline constexpr long kAsioFutureSetIoFormat = 0x23111961;
inline constexpr long kAsioFutureGetIoFormat = 0x23111983;
inline constexpr long kAsioFutureCanDoIoFormat = 0x23112004;

inline constexpr long kAsioTimeSystemValid = 1 << 0;
inline constexpr long kAsioTimeSamplePosValid = 1 << 1;
inline constexpr long kAsioTimeSampleRateValid = 1 << 2;
inline constexpr long kAsioTimeSpeedValid = 1 << 3;

#pragma pack(push, 4)

struct AsioSplit64 {
  uint32_t hi;
  uint32_t lo;
};

struct AsioClockSource {
  long index;
  long associatedChannel;
  long associatedGroup;
  long isCurrentSource;
  char name[32];
};

struct AsioChannelInfo {
  long channel;
  long isInput;
  long isActive;
  long channelGroup;
  long type;
  char name[32];
};

struct AsioBufferInfo {
  long isInput;
  long channelNum;
  void* buffers[2];
};

struct AsioTimeInfo {
  double speed;
  AsioSplit64 systemTime;
  AsioSplit64 samplePosition;
  double sampleRate;
  long flags;
  char reserved[12];
};

struct AsioTimeCode {
  double speed;
  AsioSplit64 timeCodeSamples;
  long flags;
  char future[64];
};

struct AsioTime {
  long reserved[4];
  AsioTimeInfo timeInfo;
  AsioTimeCode timeCode;
};

struct AsioCallbacks {
  void (*bufferSwitch)(long doubleBufferIndex, long directProcess);
  void (*sampleRateDidChange)(double sRate);
  long (*asioMessage)(long selector, long value, void* message, double* opt);
  AsioTime* (*bufferSwitchTimeInfo)(AsioTime* params, long doubleBufferIndex, long directProcess);
};

#pragma pack(pop)

inline AsioSplit64 encodeSplit64(uint64_t value) noexcept {
  const auto g = dxca::generated::frontend_math::encodeSplit64(value);
  return AsioSplit64{static_cast<uint32_t>(g.hi), static_cast<uint32_t>(g.lo)};
}

inline uint64_t decodeSplit64(const AsioSplit64& v) noexcept {
  return (static_cast<uint64_t>(v.hi) << 32u) | static_cast<uint64_t>(v.lo);
}

inline constexpr std::array<long, 8> kPanelBufferOptions{64, 128, 192, 256, 384, 512, 1024, 2048};
inline constexpr std::array<double, 4> kPanelSampleRateOptions{44100.0, 48000.0, 88200.0, 96000.0};

struct AsioPanelSettings {
  long bufferFrames = kPreferredBufferFrames;
  double sampleRate = 48000.0;
};

inline bool isSupportedSampleRate(double rate) noexcept {
  for (double r : kPanelSampleRateOptions) {
    if (std::fabs(rate - r) < 0.5) {
      return true;
    }
  }
  return false;
}

inline long clampBufferFrames(long requested) noexcept {
  if (requested <= 0) {
    return kPreferredBufferFrames;
  }
  if (requested >= kMaxBufferFrames) {
    return kMaxBufferFrames;
  }
  return static_cast<long>(
      dxca::generated::frontend_math::clampBufferFrames(static_cast<uint32_t>(requested)));
}

inline size_t nearestBufferOptionIndex(long frames) noexcept {
  const long clamped = clampBufferFrames(frames);
  size_t bestIdx = 0u;
  long bestDiff = std::labs(kPanelBufferOptions[0] - clamped);
  for (size_t i = 1u; i < kPanelBufferOptions.size(); ++i) {
    const long diff = std::labs(kPanelBufferOptions[i] - clamped);
    if (diff < bestDiff) {
      bestDiff = diff;
      bestIdx = i;
    }
  }
  return bestIdx;
}

inline size_t nearestSampleRateOptionIndex(double rate) noexcept {
  size_t bestIdx = 1u;  // 48000 Hz default
  double bestDiff = std::fabs(kPanelSampleRateOptions[1] - rate);
  for (size_t i = 0u; i < kPanelSampleRateOptions.size(); ++i) {
    const double diff = std::fabs(kPanelSampleRateOptions[i] - rate);
    if (diff < bestDiff) {
      bestDiff = diff;
      bestIdx = i;
    }
  }
  return bestIdx;
}

inline AsioPanelSettings sanitizePanelSettings(long bufferFrames, double sampleRate) noexcept {
  AsioPanelSettings out{};
  out.bufferFrames = kPanelBufferOptions[nearestBufferOptionIndex(bufferFrames)];
  out.sampleRate =
      isSupportedSampleRate(sampleRate) ? kPanelSampleRateOptions[nearestSampleRateOptionIndex(sampleRate)]
                                        : 48000.0;
  return out;
}

inline void computeLatencies(long bufferFrames, long* outInputLat, long* outOutputLat) noexcept {
  const uint32_t req = (bufferFrames <= 0) ? 0u : static_cast<uint32_t>(bufferFrames);
  const auto lat = dxca::generated::peripheral_sem::computeAsioLatencies(req);
  if (outInputLat) {
    *outInputLat = static_cast<long>(lat.inputLatency);
  }
  if (outOutputLat) {
    *outOutputLat = static_cast<long>(lat.outputLatency);
  }
}

inline void interleaveOutputPlanarInt32ToFloat32(const int32_t* ch0,
                                                 const int32_t* ch1,
                                                 float* outInterleaved,
                                                 uint32_t frames) noexcept {
  constexpr float kInvScale = 1.0f / 2147483648.0f;
  for (uint32_t i = 0u; i < frames; ++i) {
    const float l = ch0 ? std::clamp(static_cast<float>(ch0[i]) * kInvScale, -1.0f, 1.0f) : 0.0f;
    const float r = ch1 ? std::clamp(static_cast<float>(ch1[i]) * kInvScale, -1.0f, 1.0f) : l;
    outInterleaved[i * 2u] = l;
    outInterleaved[i * 2u + 1u] = r;
  }
}

inline int32_t scaleFloatSampleToInt32Bounded(float sample) noexcept {
  if (!std::isfinite(sample)) return 0;
  if (sample <= -1.0f) return dxca::generated::peripheral_sem::asioScaleSampleMilliToInt32(-1000);
  if (sample >= 1.0f) return dxca::generated::peripheral_sem::asioScaleSampleMilliToInt32(1000);
  return static_cast<int32_t>(std::llround(static_cast<double>(sample) * 2147483647.0));
}

inline void deinterleaveFloat32ToPlanarInt32(const float* inInterleaved,
                                             int32_t* ch0,
                                             int32_t* ch1,
                                             uint32_t frames) noexcept {
  for (uint32_t i = 0u; i < frames; ++i) {
    const float fl = inInterleaved ? inInterleaved[i * 2u] : 0.0f;
    const float fr = inInterleaved ? inInterleaved[i * 2u + 1u] : 0.0f;
    if (ch0) ch0[i] = scaleFloatSampleToInt32Bounded(fl);
    if (ch1) ch1[i] = scaleFloatSampleToInt32Bounded(fr);
  }
}

}  // namespace dxca::asio

#ifdef _WIN32
#include <unknwn.h>

#if defined(__i386__)
#define DXCA_ASIO_THISCALL __attribute__((thiscall))
#else
#define DXCA_ASIO_THISCALL
#endif

// Clean-room LGPL-2.1-or-later IASIO COM driver interface (IUnknown stdcall + 21 driver methods).
struct IAsioDriverCom : public IUnknown {
  virtual long DXCA_ASIO_THISCALL init(void* sysHandle) = 0;
  virtual void DXCA_ASIO_THISCALL getDriverName(char* name) = 0;
  virtual long DXCA_ASIO_THISCALL getDriverVersion() = 0;
  virtual void DXCA_ASIO_THISCALL getErrorMessage(char* str) = 0;
  virtual long DXCA_ASIO_THISCALL start() = 0;
  virtual long DXCA_ASIO_THISCALL stop() = 0;
  virtual long DXCA_ASIO_THISCALL getChannels(long* numInputChannels, long* numOutputChannels) = 0;
  virtual long DXCA_ASIO_THISCALL getLatencies(long* inputLatency, long* outputLatency) = 0;
  virtual long DXCA_ASIO_THISCALL getBufferSize(
      long* minSize, long* maxSize, long* preferredSize, long* granularity) = 0;
  virtual long DXCA_ASIO_THISCALL canSampleRate(double sampleRate) = 0;
  virtual long DXCA_ASIO_THISCALL getSampleRate(double* sampleRate) = 0;
  virtual long DXCA_ASIO_THISCALL setSampleRate(double sampleRate) = 0;
  virtual long DXCA_ASIO_THISCALL getClockSources(dxca::asio::AsioClockSource* clocks,
                                                 long* numSources) = 0;
  virtual long DXCA_ASIO_THISCALL setClockSource(long reference) = 0;
  virtual long DXCA_ASIO_THISCALL getSamplePosition(dxca::asio::AsioSplit64* sPos,
                                                   dxca::asio::AsioSplit64* tStamp) = 0;
  virtual long DXCA_ASIO_THISCALL getChannelInfo(dxca::asio::AsioChannelInfo* info) = 0;
  virtual long DXCA_ASIO_THISCALL createBuffers(dxca::asio::AsioBufferInfo* bufferInfos,
                                                long numChannels,
                                                long bufferSize,
                                                dxca::asio::AsioCallbacks* callbacks) = 0;
  virtual long DXCA_ASIO_THISCALL disposeBuffers() = 0;
  virtual long DXCA_ASIO_THISCALL controlPanel() = 0;
  virtual long DXCA_ASIO_THISCALL future(long selector, void* opt) = 0;
  virtual long DXCA_ASIO_THISCALL outputReady() = 0;
};
#endif
