// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "dxca/shared_planes.h"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace dxca::coreaudio {

struct TtsVoiceEntry {
  std::string id;
  std::string name;
  std::string lang;
  uint32_t gender = 0u;  // 0 = unknown, 1 = male, 2 = female
};

struct TtsSynthRequest {
  std::string textUtf8;
  std::string voiceNameOrId;
  int32_t rate = 0;       // SAPI scale: -10 .. +10
  int32_t pitch = 0;      // SAPI scale: -10 .. +10
  uint32_t volume = 100u; // SAPI scale: 0 .. 100
  uint32_t backend = DXCA_TTS_BACKEND_AVSPEECH;
  bool allowFallback = true;
};

struct TtsSynthResult {
  bool ok = false;
  uint32_t activeBackend = DXCA_TTS_BACKEND_TONE;
  uint32_t sampleRate = 22050u;
  std::vector<int16_t> pcmMono;
};

// Pluggable TTS backend abstraction implemented by avspeech, say, ipc, and tone.
class ITtsBackend {
 public:
  virtual ~ITtsBackend() = default;
  virtual std::vector<TtsVoiceEntry> enumerateVoices() = 0;
  virtual TtsSynthResult synthesize(const TtsSynthRequest& req) = 0;
};

class MacosTtsEngine {
 public:
  MacosTtsEngine() = default;
  ~MacosTtsEngine() = default;

  MacosTtsEngine(const MacosTtsEngine&) = delete;
  MacosTtsEngine& operator=(const MacosTtsEngine&) = delete;

  void setIpcSocketPath(std::string_view socketPath);
  std::string ipcSocketPath() const;

  std::vector<TtsVoiceEntry> enumerateVoices(uint32_t backend);
  TtsSynthResult synthesize(const TtsSynthRequest& req);

  // Explicit per-backend entry points (also exercised by native specs).
  static std::vector<TtsVoiceEntry> enumerateVoicesAvSpeech();
  static TtsSynthResult synthesizeAvSpeech(const TtsSynthRequest& req);

  std::vector<TtsVoiceEntry> enumerateVoicesSay();
  static TtsSynthResult synthesizeSay(const TtsSynthRequest& req);

  std::vector<TtsVoiceEntry> enumerateVoicesIpc() const;
  TtsSynthResult synthesizeIpc(const TtsSynthRequest& req) const;

  static TtsSynthResult synthesizeTone(const TtsSynthRequest& req);

  // Pure parsing / resampling helpers exposed for unit testing.
  static std::vector<TtsVoiceEntry> parseSayVoiceList(std::string_view output);
  static bool parseWavToMono22050(const uint8_t* data,
                                  size_t size,
                                  uint32_t volume,
                                  std::vector<int16_t>& outPcm);
  static void resampleFloatToMono22050(const float* srcMono,
                                       size_t srcFrames,
                                       uint32_t srcRate,
                                       uint32_t volume,
                                       std::vector<int16_t>& outPcm);

 private:
  mutable std::mutex socketMu_;
  std::string ipcSocketPath_ = "/tmp/dxca-tts.sock";
};

}  // namespace dxca::coreaudio
