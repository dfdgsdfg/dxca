// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-CFG-1.1 | lean: DxcaCore.UpperStateMachines, DxcaCore.PeripheralGuards
#pragma once

#include "config/env.hpp"
#include "generated/efx_schema.generated.hpp"
#include "generated/peripheral_guards.generated.hpp"
#include "dxca/shared_planes.h"
#include "dxca/version.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dxca::config {

struct ResolvedConfig {
  DxcaRuntimeConfig pod{};
  char soundFontPath[256] = {};
  char ttsVoice[128] = {};
  char ttsIpcSocket[256] = {};
  char hrtfSofaPath[256] = {};
  char headTrackingSocket[256] = {};
  char logPath[256] = {};
  char tapWavPath[256] = {};
  char tracePath[256] = {};
  std::string sourceFile{};
  std::vector<std::string> warnings{};
};

inline std::string trimCopy(std::string_view sv) {
  size_t b = 0u;
  while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) {
    ++b;
  }
  size_t e = sv.size();
  while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1u]))) {
    --e;
  }
  return std::string(sv.substr(b, e - b));
}

inline std::string toLowerCopy(std::string_view sv) {
  std::string out(sv);
  for (char& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

inline void copyStrBounded(char* dst, size_t cap, std::string_view src) {
  if (!dst || cap == 0u) {
    return;
  }
  const size_t n = std::min(cap - 1u, src.size());
  if (n > 0u) {
    std::memcpy(dst, src.data(), n);
  }
  dst[n] = '\0';
}

inline std::string pathBasenameLower(std::string_view path) {
  const size_t pos = path.find_last_of("/\\");
  const std::string_view base = (pos == std::string_view::npos) ? path : path.substr(pos + 1u);
  return toLowerCopy(base);
}

inline std::string pathDirname(std::string_view path) {
  const size_t pos = path.find_last_of("/\\");
  if (pos == std::string_view::npos) {
    return {};
  }
  return std::string(path.substr(0u, pos));
}

inline bool fileExists(const std::string& path) {
  if (path.empty()) {
    return false;
  }
  std::FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) {
    return false;
  }
  std::fclose(f);
  return true;
}

enum ConfigFieldBit : uint32_t {
  kCfgBitPeriodFrames = 1u << 0,
  kCfgBitSampleRate = 1u << 1,
  kCfgBitResamplerMode = 1u << 2,
  kCfgBitHrtfMode = 1u << 3,
  kCfgBitMaxVoices = 1u << 4,
  kCfgBitEaxEnabled = 1u << 5,
  kCfgBitForceStereo = 1u << 6,
  kCfgBitCaptureMode = 1u << 7,
  kCfgBitMidiSynthEnabled = 1u << 8,
  kCfgBitLogLevel = 1u << 9,
  kCfgBitMetricsEnabled = 1u << 10,
  kCfgBitAsyncSubmitEnabled = 1u << 11,
  kCfgBitMuteOnFocusLost = 1u << 12,
  kCfgBitBgVolumeMilli = 1u << 13,
  kCfgBitSoundFontAutoEnabled = 1u << 14,
  kCfgBitBtPopGuardEnabled = 1u << 15,
  kCfgBitTtsBackend = 1u << 16,
  kCfgBitHeadTrackingMode = 1u << 17,
  kCfgBitHrtfProfile = 1u << 18,
  kCfgBitCaptureVoiceProcessing = 1u << 19,
  kCfgBitCoreMidiVirtualPorts = 1u << 20,
};

struct ConfigIniTierSnapshot {
  DxcaRuntimeConfig globalPod{};
  DxcaRuntimeConfig appPod{};
  uint32_t globalMask = 0u;
  uint32_t appMask = 0u;
};

inline std::optional<bool> parseBoolToken(std::string_view low) noexcept {
  if (low == "1" || low == "true" || low == "yes" || low == "on") {
    return true;
  }
  if (low == "0" || low == "false" || low == "no" || low == "off") {
    return false;
  }
  return std::nullopt;
}

inline std::optional<uint32_t> parseResamplerMode(std::string_view low) noexcept {
  if (low == "linear") {
    return DXCA_RESAMPLER_LINEAR;
  }
  if (low == "cubic") {
    return DXCA_RESAMPLER_CUBIC;
  }
  if (low == "sinc") {
    return DXCA_RESAMPLER_SINC;
  }
  return std::nullopt;
}

inline std::optional<uint32_t> parseCaptureMode(std::string_view low) noexcept {
  if (low == "off") {
    return DXCA_CAPTURE_OFF;
  }
  if (low == "silence") {
    return DXCA_CAPTURE_SILENCE;
  }
  if (low == "auto") {
    return DXCA_CAPTURE_AUTO;
  }
  return std::nullopt;
}

inline std::optional<uint32_t> parseHrtfMode(std::string_view low) noexcept {
  if (low == "0" || low == "false" || low == "off") {
    return 0u;
  }
  if (low == "1" || low == "true" || low == "on") {
    return 1u;
  }
  if (low == "auto") {
    return 2u;
  }
  return std::nullopt;
}

inline void applyKeyValue(std::string_view rawKey, std::string_view rawVal, std::string_view origin,
                          ResolvedConfig& out, uint32_t* touchedMask = nullptr) {
  const std::string key = toLowerCopy(trimCopy(rawKey));
  const std::string val = trimCopy(rawVal);
  const std::string low = toLowerCopy(val);

  auto markTouched = [&](uint32_t bit) {
    if (touchedMask) {
      *touchedMask |= bit;
    }
  };

  auto parseBool = [&](uint32_t fallback, uint32_t bit) -> uint32_t {
    const std::optional<bool> parsed = parseBoolToken(low);
    if (parsed.has_value()) {
      markTouched(bit);
      return *parsed ? 1u : 0u;
    }
    out.warnings.push_back(std::string(origin) + ": invalid boolean '" + val + "' for " + key);
    return fallback;
  };

  auto parseU32Clamped = [&](uint32_t fallback, uint32_t minVal, uint32_t maxVal,
                             uint32_t bit) -> uint32_t {
    if (val.empty()) {
      return fallback;
    }
    char* end = nullptr;
    const long long parsed = std::strtoll(val.c_str(), &end, 10);
    if (end == val.c_str() || *end != '\0') {
      out.warnings.push_back(std::string(origin) + ": invalid integer '" + val + "' for " + key);
      return fallback;
    }
    const auto clamped = dxca::generated::peripheral_guards::clampConfigU32(parsed, minVal, maxVal);
    if (clamped.status == 1u) {
      out.warnings.push_back(std::string(origin) + ": clamped " + key + " to min " +
                             std::to_string(minVal));
    } else if (clamped.status == 2u) {
      out.warnings.push_back(std::string(origin) + ": clamped " + key + " to max " +
                             std::to_string(maxVal));
    }
    markTouched(bit);
    return static_cast<uint32_t>(clamped.clamped);
  };

  auto parseScaledI32Clamped = [&](int32_t fallback, double scale, int32_t minVal, int32_t maxVal,
                                   uint32_t bit = 0u) -> int32_t {
    if (val.empty()) {
      return fallback;
    }
    char* end = nullptr;
    const double parsed = std::strtod(val.c_str(), &end);
    if (end == val.c_str() || *end != '\0' || !std::isfinite(parsed)) {
      out.warnings.push_back(std::string(origin) + ": invalid number '" + val + "' for " + key);
      return fallback;
    }
    const double prod = parsed * scale;
    if (!std::isfinite(prod)) {
      out.warnings.push_back(std::string(origin) + ": invalid number '" + val + "' for " + key);
      return fallback;
    }
    if (bit != 0u) markTouched(bit);
    const int64_t rounded = static_cast<int64_t>(std::llround(prod));
    const int64_t clamped = dxca::generated::efx_schema::clampInt(rounded, minVal, maxVal);
    if (prod < static_cast<double>(minVal)) {
      out.warnings.push_back(std::string(origin) + ": clamped " + key + " to min");
    } else if (prod > static_cast<double>(maxVal)) {
      out.warnings.push_back(std::string(origin) + ": clamped " + key + " to max");
    }
    return static_cast<int32_t>(clamped);
  };

  if (key == "period_frames" || key == "dxca_period_frames") {
    out.pod.periodFrames = parseU32Clamped(out.pod.periodFrames, 64u, 2048u, kCfgBitPeriodFrames);
  } else if (key == "sample_rate" || key == "dxca_sample_rate") {
    if (val == "0") {
      markTouched(kCfgBitSampleRate);
      out.pod.sampleRate = 0u;
    } else {
      const uint32_t sr = parseU32Clamped(48000u, 44100u, 192000u, kCfgBitSampleRate);
      out.pod.sampleRate = sr;
    }
  } else if (key == "resampler" || key == "dxca_resampler") {
    const std::optional<uint32_t> mode = parseResamplerMode(low);
    if (mode.has_value()) {
      markTouched(kCfgBitResamplerMode);
      out.pod.resamplerMode = *mode;
    } else {
      out.warnings.push_back(std::string(origin) + ": invalid resampler '" + val + "'");
    }
  } else if (key == "hrtf" || key == "dxca_hrtf") {
    const std::optional<uint32_t> mode = parseHrtfMode(low);
    if (mode.has_value()) {
      markTouched(kCfgBitHrtfMode);
      out.pod.hrtfMode = *mode;
    } else {
      out.warnings.push_back(std::string(origin) + ": invalid hrtf '" + val + "'");
    }
  } else if (key == "max_voices" || key == "dxca_max_voices") {
    // Parser spec allows 16..512; runtime mixer slot table caps active slots at 256.
    out.pod.maxVoices = parseU32Clamped(out.pod.maxVoices, 16u, 512u, kCfgBitMaxVoices);
  } else if (key == "eax" || key == "dxca_eax") {
    out.pod.eaxEnabled = parseBool(out.pod.eaxEnabled, kCfgBitEaxEnabled);
  } else if (key == "force_stereo" || key == "dxca_force_stereo") {
    out.pod.forceStereo = parseBool(out.pod.forceStereo, kCfgBitForceStereo);
  } else if (key == "capture" || key == "dxca_capture") {
    const std::optional<uint32_t> mode = parseCaptureMode(low);
    if (mode.has_value()) {
      markTouched(kCfgBitCaptureMode);
      out.pod.captureMode = *mode;
    } else {
      out.warnings.push_back(std::string(origin) + ": invalid capture mode '" + val + "'");
    }
  } else if (key == "midi_synth" || key == "dxca_midi_synth") {
    out.pod.midiSynthEnabled = parseBool(out.pod.midiSynthEnabled, kCfgBitMidiSynthEnabled);
  } else if (key == "soundfont_path" || key == "dxca_soundfont_path") {
    copyStrBounded(out.soundFontPath, sizeof(out.soundFontPath), val);
  } else if (key == "log_level" || key == "dxca_log_level") {
    if (low == "none") {
      markTouched(kCfgBitLogLevel);
      out.pod.logLevel = 0u;
    } else if (low == "err" || low == "error") {
      markTouched(kCfgBitLogLevel);
      out.pod.logLevel = 1u;
    } else if (low == "warn" || low == "warning") {
      markTouched(kCfgBitLogLevel);
      out.pod.logLevel = 2u;
    } else if (low == "info") {
      markTouched(kCfgBitLogLevel);
      out.pod.logLevel = 3u;
    } else if (low == "trace") {
      markTouched(kCfgBitLogLevel);
      out.pod.logLevel = 4u;
    } else {
      out.warnings.push_back(std::string(origin) + ": invalid log_level '" + val + "'");
    }
  } else if (key == "log_path" || key == "dxca_log_path") {
    copyStrBounded(out.logPath, sizeof(out.logPath), val);
  } else if (key == "metrics" || key == "dxca_metrics") {
    out.pod.metricsEnabled = parseBool(out.pod.metricsEnabled, kCfgBitMetricsEnabled);
  } else if (key == "async_submit" || key == "dxca_async_submit") {
    out.pod.asyncSubmitEnabled = parseBool(1u, kCfgBitAsyncSubmitEnabled);
  } else if (key == "tap_wav_path" || key == "dxca_tap_wav_path") {
    copyStrBounded(out.tapWavPath, sizeof(out.tapWavPath), val);
  } else if (key == "trace_path" || key == "dxca_trace_path") {
    copyStrBounded(out.tracePath, sizeof(out.tracePath), val);
  } else if (key == "mute_on_focus_lost" || key == "dxca_mute_on_focus_lost") {
    out.pod.muteOnFocusLost = parseBool(out.pod.muteOnFocusLost, kCfgBitMuteOnFocusLost);
  } else if (key == "bg_volume" || key == "dxca_bg_volume") {
    out.pod.bgVolumeMilli = static_cast<uint32_t>(parseScaledI32Clamped(
        static_cast<int32_t>(out.pod.bgVolumeMilli), 1000.0, 0, 1000, kCfgBitBgVolumeMilli));
  } else if (key == "midi_gain_db" || key == "dxca_midi_gain_db") {
    out.pod.midiGainCentiDb = parseScaledI32Clamped(out.pod.midiGainCentiDb, 100.0, -4800, 1200);
  } else if (key == "soundfont_auto" || key == "dxca_soundfont_auto") {
    out.pod.soundFontAutoEnabled =
        parseBool(out.pod.soundFontAutoEnabled, kCfgBitSoundFontAutoEnabled);
  } else if (key == "bt_pop_guard" || key == "dxca_bt_pop_guard") {
    out.pod.btPopGuardEnabled = parseBool(out.pod.btPopGuardEnabled, kCfgBitBtPopGuardEnabled);
  } else if (key == "tts_backend" || key == "dxca_tts_backend") {
    if (low == "avspeech" || low == "a" || low == "macos") {
      markTouched(kCfgBitTtsBackend);
      out.pod.ttsBackend = DXCA_TTS_BACKEND_AVSPEECH;
    } else if (low == "say" || low == "b") {
      markTouched(kCfgBitTtsBackend);
      out.pod.ttsBackend = DXCA_TTS_BACKEND_SAY;
    } else if (low == "tone" || low == "offline") {
      markTouched(kCfgBitTtsBackend);
      out.pod.ttsBackend = DXCA_TTS_BACKEND_TONE;
    } else if (low == "ipc") {
      markTouched(kCfgBitTtsBackend);
      out.pod.ttsBackend = DXCA_TTS_BACKEND_IPC;
    } else if (low == "auto") {
      markTouched(kCfgBitTtsBackend);
      out.pod.ttsBackend = DXCA_TTS_BACKEND_AUTO;
    } else {
      out.warnings.push_back(std::string(origin) + ": invalid tts_backend '" + val + "'");
    }
  } else if (key == "tts_voice" || key == "dxca_tts_voice") {
    copyStrBounded(out.ttsVoice, sizeof(out.ttsVoice), val);
  } else if (key == "tts_ipc_socket" || key == "dxca_tts_ipc_socket") {
    copyStrBounded(out.ttsIpcSocket, sizeof(out.ttsIpcSocket), val);
  } else if (key == "tts_gain_db" || key == "dxca_tts_gain_db") {
    out.pod.ttsGainCentiDb = parseScaledI32Clamped(out.pod.ttsGainCentiDb, 100.0, -4800, 1200);
  } else if (key == "head_tracking" || key == "dxca_head_tracking") {
    if (low == "0" || low == "false" || low == "off") {
      markTouched(kCfgBitHeadTrackingMode);
      out.pod.headTrackingMode = 0u;
    } else if (low == "1" || low == "true" || low == "on") {
      markTouched(kCfgBitHeadTrackingMode);
      out.pod.headTrackingMode = 1u;
    } else if (low == "auto") {
      markTouched(kCfgBitHeadTrackingMode);
      out.pod.headTrackingMode = 2u;
    } else if (low == "ipc") {
      markTouched(kCfgBitHeadTrackingMode);
      out.pod.headTrackingMode = 3u;
    } else {
      out.warnings.push_back(std::string(origin) + ": invalid head_tracking '" + val + "'");
    }
  } else if (key == "head_tracking_socket" || key == "dxca_head_tracking_socket") {
    copyStrBounded(out.headTrackingSocket, sizeof(out.headTrackingSocket), val);
  } else if (key == "hrtf_profile" || key == "dxca_hrtf_profile") {
    if (low == "fast") {
      markTouched(kCfgBitHrtfProfile);
      out.pod.hrtfProfile = DXCA_HRTF_PROFILE_FAST;
    } else if (low == "kemar") {
      markTouched(kCfgBitHrtfProfile);
      out.pod.hrtfProfile = DXCA_HRTF_PROFILE_KEMAR;
    } else if (low == "sofa") {
      markTouched(kCfgBitHrtfProfile);
      out.pod.hrtfProfile = DXCA_HRTF_PROFILE_SOFA;
    } else {
      out.warnings.push_back(std::string(origin) + ": invalid hrtf_profile '" + val + "'");
    }
  } else if (key == "hrtf_sofa_path" || key == "dxca_hrtf_sofa_path") {
    copyStrBounded(out.hrtfSofaPath, sizeof(out.hrtfSofaPath), val);
  } else if (key == "capture_voice_processing" || key == "dxca_capture_voice_processing") {
    out.pod.captureVoiceProcessing =
        parseBool(out.pod.captureVoiceProcessing, kCfgBitCaptureVoiceProcessing);
  } else if (key == "coremidi_virtual_ports" || key == "dxca_coremidi_virtual_ports") {
    out.pod.coreMidiVirtualPorts =
        parseBool(out.pod.coreMidiVirtualPorts, kCfgBitCoreMidiVirtualPorts);
  }
}

struct EnvLookup {
  virtual ~EnvLookup() = default;
  virtual const char* get(const char* name) const = 0;
};

struct ProcessEnvLookup final : EnvLookup {
  const char* get(const char* name) const override { return getenvNonEmpty(name); }
};

inline void parseIniString(std::string_view content, std::string_view exeBasenameLower,
                           ResolvedConfig& out, ConfigIniTierSnapshot* tiersOut = nullptr) {
  std::vector<std::pair<std::string, std::string>> defaultPairs;
  std::vector<std::pair<std::string, std::string>> appPairs;
  std::string section = "default";

  size_t pos = 0u;
  while (pos < content.size()) {
    size_t eol = content.find('\n', pos);
    if (eol == std::string_view::npos) {
      eol = content.size();
    }
    std::string trimmed = trimCopy(content.substr(pos, eol - pos));
    pos = eol + 1u;
    if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';') {
      continue;
    }
    if (trimmed.front() == '[') {
      const size_t close = trimmed.find(']');
      if (close != std::string::npos) {
        section = toLowerCopy(trimCopy(std::string_view(trimmed).substr(1u, close - 1u)));
      }
      continue;
    }
    const size_t eq = trimmed.find('=');
    if (eq == std::string::npos) {
      continue;
    }
    std::string key = trimCopy(std::string_view(trimmed).substr(0u, eq));
    std::string rawVal = trimCopy(std::string_view(trimmed).substr(eq + 1u));
    // Strip inline comments (# or ;) only outside double-quoted strings.
    std::string val;
    if (!rawVal.empty() && rawVal.front() == '"') {
      const size_t closeQ = rawVal.find('"', 1u);
      val = (closeQ != std::string::npos) ? rawVal.substr(1u, closeQ - 1u) : rawVal;
    } else {
      size_t commentPos = rawVal.size();
      for (size_t idx = 0u; idx < rawVal.size(); ++idx) {
        if (rawVal[idx] == '#' || rawVal[idx] == ';') {
          commentPos = idx;
          break;
        }
      }
      val = trimCopy(std::string_view(rawVal).substr(0u, commentPos));
    }
    if (section == "default" || section.empty()) {
      defaultPairs.emplace_back(std::move(key), std::move(val));
    } else if (!exeBasenameLower.empty() && section == ("app:" + std::string(exeBasenameLower))) {
      appPairs.emplace_back(std::move(key), std::move(val));
    }
  }

  uint32_t globalMask = 0u;
  for (const auto& [k, v] : defaultPairs) {
    applyKeyValue(k, v, "dxca.conf[default]", out, &globalMask);
  }
  const DxcaRuntimeConfig globalPod = out.pod;
  uint32_t appMask = 0u;
  for (const auto& [k, v] : appPairs) {
    applyKeyValue(k, v, "dxca.conf[app]", out, &appMask);
  }
  if (tiersOut) {
    tiersOut->globalPod = globalPod;
    tiersOut->globalMask = globalMask;
    tiersOut->appPod = out.pod;
    tiersOut->appMask = appMask;
  }
}

inline ResolvedConfig resolveRuntimeConfig(std::string_view exePath,
                                           std::string_view userConfigRoot, const EnvLookup& env) {
  ResolvedConfig out{};
  out.pod.abiVersion = DXCA_ABI_VERSION;
  out.pod.periodFrames = 256u;
  out.pod.sampleRate = 0u;
  out.pod.resamplerMode = DXCA_RESAMPLER_CUBIC;
  out.pod.hrtfMode = 2u;  // auto: on for headphones/Bluetooth, off for speakers
  out.pod.maxVoices = 128u;
  out.pod.eaxEnabled = 1u;
  out.pod.forceStereo = 0u;
  out.pod.captureMode = DXCA_CAPTURE_SILENCE;
  out.pod.midiSynthEnabled = 1u;
  out.pod.logLevel = 1u;  // err
  out.pod.metricsEnabled = 0u;
  out.pod.asyncSubmitEnabled = 1u;
  out.pod.muteOnFocusLost = 1u;
  out.pod.bgVolumeMilli = 0u;
  out.pod.midiGainCentiDb = 0;
  out.pod.soundFontAutoEnabled = 1u;
  out.pod.btPopGuardEnabled = 1u;
  out.pod.ttsBackend = DXCA_TTS_BACKEND_AVSPEECH;
  out.pod.coreMidiVirtualPorts = 1u;
  out.pod.ttsGainCentiDb = 0;
  out.pod.headTrackingMode = 0u;
  out.pod.hrtfProfile = DXCA_HRTF_PROFILE_FAST;
  out.pod.captureVoiceProcessing = 0u;
  copyStrBounded(out.ttsIpcSocket, sizeof(out.ttsIpcSocket), "/tmp/dxca-tts.sock");
  copyStrBounded(out.headTrackingSocket, sizeof(out.headTrackingSocket),
                 "/tmp/dxca-headtrack.sock");

  std::string chosenFile;
  if (const char* explicitCfg = env.get("DXCA_CONFIG")) {
    if (fileExists(explicitCfg)) {
      chosenFile = explicitCfg;
    } else {
      out.warnings.push_back(std::string("DXCA_CONFIG file not found: ") + explicitCfg);
    }
  }
  if (chosenFile.empty()) {
    const std::string appDir = pathDirname(exePath);
    if (!appDir.empty()) {
      const char sep = (appDir.find('\\') != std::string::npos) ? '\\' : '/';
      const std::string appCfg = appDir + sep + "dxca.conf";
      if (fileExists(appCfg)) {
        chosenFile = appCfg;
      }
    }
  }
  if (chosenFile.empty() && !userConfigRoot.empty()) {
    const char sep = (userConfigRoot.find('\\') != std::string::npos) ? '\\' : '/';
    const std::string userCfg = std::string(userConfigRoot) + sep + "dxca" + sep + "dxca.conf";
    if (fileExists(userCfg)) {
      chosenFile = userCfg;
    }
  }

  const DxcaRuntimeConfig defPod = out.pod;
  ConfigIniTierSnapshot iniTiers{};
  iniTiers.globalPod = defPod;
  iniTiers.appPod = defPod;

  if (!chosenFile.empty()) {
    if (std::FILE* fp = std::fopen(chosenFile.c_str(), "rb")) {
      std::string content;
      char buf[1024];
      while (true) {
        const size_t n = std::fread(buf, 1u, sizeof(buf), fp);
        if (n == 0u) {
          break;
        }
        content.append(buf, n);
        if (content.size() > 1024u * 1024u) {
          break;
        }
      }
      std::fclose(fp);
      out.sourceFile = chosenFile;
      parseIniString(content, pathBasenameLower(exePath), out, &iniTiers);
    }
  }

  static constexpr const char* kEnvVars[] = {
      "DXCA_PERIOD_FRAMES",
      "DXCA_SAMPLE_RATE",
      "DXCA_RESAMPLER",
      "DXCA_HRTF",
      "DXCA_MAX_VOICES",
      "DXCA_EAX",
      "DXCA_FORCE_STEREO",
      "DXCA_CAPTURE",
      "DXCA_MIDI_SYNTH",
      "DXCA_SOUNDFONT_PATH",
      "DXCA_LOG_LEVEL",
      "DXCA_LOG_PATH",
      "DXCA_METRICS",
      "DXCA_ASYNC_SUBMIT",
      "DXCA_TAP_WAV_PATH",
      "DXCA_TRACE_PATH",
      "DXCA_MUTE_ON_FOCUS_LOST",
      "DXCA_BG_VOLUME",
      "DXCA_MIDI_GAIN_DB",
      "DXCA_SOUNDFONT_AUTO",
      "DXCA_BT_POP_GUARD",
      "DXCA_TTS_BACKEND",
      "DXCA_TTS_VOICE",
      "DXCA_TTS_IPC_SOCKET",
      "DXCA_TTS_GAIN_DB",
      "DXCA_HEAD_TRACKING",
      "DXCA_HEAD_TRACKING_SOCKET",
      "DXCA_HRTF_PROFILE",
      "DXCA_HRTF_SOFA_PATH",
      "DXCA_CAPTURE_VOICE_PROCESSING",
      "DXCA_COREMIDI_VIRTUAL_PORTS",
  };
  uint32_t envMask = 0u;
  for (const char* name : kEnvVars) {
    if (const char* raw = env.get(name)) {
      applyKeyValue(name, raw, name, out, &envMask);
    }
  }
  const DxcaRuntimeConfig envPod = out.pod;
  auto resolveTier = [&](uint32_t bit, uint32_t envV, uint32_t appV, uint32_t globV,
                         uint32_t defV) {
    return dxca::generated::peripheral_guards::resolveConfigTierU32(
        (envMask & bit) != 0u, envV, (iniTiers.appMask & bit) != 0u, appV,
        (iniTiers.globalMask & bit) != 0u, globV, defV);
  };
  out.pod.periodFrames =
      resolveTier(kCfgBitPeriodFrames, envPod.periodFrames, iniTiers.appPod.periodFrames,
                  iniTiers.globalPod.periodFrames, defPod.periodFrames);
  out.pod.sampleRate = resolveTier(kCfgBitSampleRate, envPod.sampleRate, iniTiers.appPod.sampleRate,
                                   iniTiers.globalPod.sampleRate, defPod.sampleRate);
  out.pod.resamplerMode =
      resolveTier(kCfgBitResamplerMode, envPod.resamplerMode, iniTiers.appPod.resamplerMode,
                  iniTiers.globalPod.resamplerMode, defPod.resamplerMode);
  out.pod.hrtfMode = resolveTier(kCfgBitHrtfMode, envPod.hrtfMode, iniTiers.appPod.hrtfMode,
                                 iniTiers.globalPod.hrtfMode, defPod.hrtfMode);
  out.pod.maxVoices = resolveTier(kCfgBitMaxVoices, envPod.maxVoices, iniTiers.appPod.maxVoices,
                                  iniTiers.globalPod.maxVoices, defPod.maxVoices);
  out.pod.eaxEnabled = resolveTier(kCfgBitEaxEnabled, envPod.eaxEnabled, iniTiers.appPod.eaxEnabled,
                                   iniTiers.globalPod.eaxEnabled, defPod.eaxEnabled);
  out.pod.forceStereo =
      resolveTier(kCfgBitForceStereo, envPod.forceStereo, iniTiers.appPod.forceStereo,
                  iniTiers.globalPod.forceStereo, defPod.forceStereo);
  out.pod.captureMode =
      resolveTier(kCfgBitCaptureMode, envPod.captureMode, iniTiers.appPod.captureMode,
                  iniTiers.globalPod.captureMode, defPod.captureMode);
  out.pod.midiSynthEnabled = resolveTier(
      kCfgBitMidiSynthEnabled, envPod.midiSynthEnabled, iniTiers.appPod.midiSynthEnabled,
      iniTiers.globalPod.midiSynthEnabled, defPod.midiSynthEnabled);
  out.pod.logLevel = resolveTier(kCfgBitLogLevel, envPod.logLevel, iniTiers.appPod.logLevel,
                                 iniTiers.globalPod.logLevel, defPod.logLevel);
  out.pod.metricsEnabled =
      resolveTier(kCfgBitMetricsEnabled, envPod.metricsEnabled, iniTiers.appPod.metricsEnabled,
                  iniTiers.globalPod.metricsEnabled, defPod.metricsEnabled);
  out.pod.asyncSubmitEnabled = resolveTier(
      kCfgBitAsyncSubmitEnabled, envPod.asyncSubmitEnabled, iniTiers.appPod.asyncSubmitEnabled,
      iniTiers.globalPod.asyncSubmitEnabled, defPod.asyncSubmitEnabled);
  out.pod.muteOnFocusLost =
      resolveTier(kCfgBitMuteOnFocusLost, envPod.muteOnFocusLost, iniTiers.appPod.muteOnFocusLost,
                  iniTiers.globalPod.muteOnFocusLost, defPod.muteOnFocusLost);
  out.pod.bgVolumeMilli =
      resolveTier(kCfgBitBgVolumeMilli, envPod.bgVolumeMilli, iniTiers.appPod.bgVolumeMilli,
                  iniTiers.globalPod.bgVolumeMilli, defPod.bgVolumeMilli);
  out.pod.soundFontAutoEnabled =
      resolveTier(kCfgBitSoundFontAutoEnabled, envPod.soundFontAutoEnabled,
                  iniTiers.appPod.soundFontAutoEnabled, iniTiers.globalPod.soundFontAutoEnabled,
                  defPod.soundFontAutoEnabled);
  out.pod.btPopGuardEnabled = resolveTier(
      kCfgBitBtPopGuardEnabled, envPod.btPopGuardEnabled, iniTiers.appPod.btPopGuardEnabled,
      iniTiers.globalPod.btPopGuardEnabled, defPod.btPopGuardEnabled);
  out.pod.ttsBackend = resolveTier(kCfgBitTtsBackend, envPod.ttsBackend, iniTiers.appPod.ttsBackend,
                                   iniTiers.globalPod.ttsBackend, defPod.ttsBackend);
  out.pod.headTrackingMode = resolveTier(
      kCfgBitHeadTrackingMode, envPod.headTrackingMode, iniTiers.appPod.headTrackingMode,
      iniTiers.globalPod.headTrackingMode, defPod.headTrackingMode);
  out.pod.hrtfProfile =
      resolveTier(kCfgBitHrtfProfile, envPod.hrtfProfile, iniTiers.appPod.hrtfProfile,
                  iniTiers.globalPod.hrtfProfile, defPod.hrtfProfile);
  out.pod.captureVoiceProcessing =
      resolveTier(kCfgBitCaptureVoiceProcessing, envPod.captureVoiceProcessing,
                  iniTiers.appPod.captureVoiceProcessing, iniTiers.globalPod.captureVoiceProcessing,
                  defPod.captureVoiceProcessing);
  out.pod.coreMidiVirtualPorts =
      resolveTier(kCfgBitCoreMidiVirtualPorts, envPod.coreMidiVirtualPorts,
                  iniTiers.appPod.coreMidiVirtualPorts, iniTiers.globalPod.coreMidiVirtualPorts,
                  defPod.coreMidiVirtualPorts);
  return out;
}

}  // namespace dxca::config
