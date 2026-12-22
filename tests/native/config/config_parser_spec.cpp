// SPDX-License-Identifier: LGPL-2.1-or-later
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>

#include "config/config_parser.hpp"

namespace {

using namespace dxca::config;

struct MapEnvLookup final : EnvLookup {
  std::unordered_map<std::string, std::string> vars;
  const char* get(const char* name) const override {
    auto it = vars.find(name);
    if (it == vars.end() || it->second.empty()) {
      return nullptr;
    }
    return it->second.c_str();
  }
};

bool require(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[config-parser-spec] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

static_assert(sizeof(DxcaRuntimeConfig) == 96u, "DxcaRuntimeConfig POD size check");
static_assert((sizeof(DxcaRuntimeConfig) % 8u) == 0u, "DxcaRuntimeConfig 8-byte aligned");

bool testPrecedenceDiscoveryAndClamping() {
  namespace fs = std::filesystem;
  const fs::path tempRoot = fs::temp_directory_path() / "dxca_config_spec_tmp";
  std::error_code ec;
  fs::remove_all(tempRoot, ec);
  fs::create_directories(tempRoot / "app", ec);
  fs::create_directories(tempRoot / "user" / "dxca", ec);

  // User config (lower discovery priority than app-dir dxca.conf).
  {
    std::ofstream ufs(tempRoot / "user" / "dxca" / "dxca.conf");
    ufs << "[default]\nperiod_frames = 1024\n";
  }

  // App-dir dxca.conf with [default] + case-insensitive [app:MyGame.EXE] + out-of-range clamp.
  const fs::path appConf = tempRoot / "app" / "dxca.conf";
  {
    std::ofstream afs(appConf);
    afs << "# global comment\n"
        << "[default]\n"
        << "period_frames = 512\n"
        << "resampler = linear\n"
        << "eax = 0\n"
        << "log_level = info\n"
        << "[app:MYGAME.exe]\n"
        << "period_frames = 128\n"
        << "resampler = sinc\n"
        << "hrtf = 1\n"
        << "capture = auto\n"
        << "midi_synth = 0\n"
        << "soundfont_path = \"/tmp/custom.sf2\"\n"
        << "async_submit = 1\n";
  }

  MapEnvLookup env;
  env.vars["DXCA_EAX"] = "1";           // Overrides [default] eax = 0
  env.vars["DXCA_HRTF"] = "auto";       // Overrides [app:MYGAME.exe] hrtf = 1
  env.vars["DXCA_MAX_VOICES"] = "999";  // Clamps to 512 with warning

  const std::string fakeExe = (tempRoot / "app" / "mygame.exe").string();
  ResolvedConfig cfg = resolveRuntimeConfig(fakeExe, (tempRoot / "user").string(), env);

  if (!require(cfg.sourceFile == appConf.string(),
               "app-dir dxca.conf takes discovery precedence over user dir")) {
    return false;
  }
  if (!require(cfg.pod.periodFrames == 128u, "app section overrides default period_frames")) {
    return false;
  }
  if (!require(cfg.pod.resamplerMode == DXCA_RESAMPLER_SINC, "app section overrides resampler")) {
    return false;
  }
  if (!require(cfg.pod.eaxEnabled == 1u, "DXCA_EAX env overrides dxca.conf")) {
    return false;
  }
  if (!require(cfg.pod.hrtfMode == 2u, "DXCA_HRTF=auto env overrides app profile hrtf=1")) {
    return false;
  }
  if (!require(cfg.pod.captureMode == DXCA_CAPTURE_AUTO, "app profile capture=auto applied")) {
    return false;
  }
  if (!require(cfg.pod.midiSynthEnabled == 0u, "app profile midi_synth=0 applied")) {
    return false;
  }
  if (!require(std::string(cfg.soundFontPath) == "/tmp/custom.sf2",
               "quoted soundfont_path parsed cleanly")) {
    return false;
  }
  if (!require(cfg.pod.logLevel == 3u, "default log_level=info applied")) {
    return false;
  }
  if (!require(cfg.pod.maxVoices == 512u && !cfg.warnings.empty(),
               "max_voices clamps to 512 with warning")) {
    return false;
  }

  // Test explicit missing DXCA_CONFIG logs a warning and falls back to defaults / user cfg.
  MapEnvLookup envMissing;
  envMissing.vars["DXCA_CONFIG"] = (tempRoot / "does_not_exist.conf").string();
  envMissing.vars["DXCA_ASYNC_SUBMIT"] = "bogus";
  envMissing.vars["DXCA_PERIOD_FRAMES"] = "16";
  ResolvedConfig missingCfg =
      resolveRuntimeConfig((tempRoot / "elsewhere" / "other.exe").string(), "", envMissing);
  if (!require(missingCfg.pod.asyncSubmitEnabled == 1u, "invalid async_submit falls back to 1")) {
    return false;
  }
  if (!require(missingCfg.pod.periodFrames == 64u, "too-small period_frames clamps to 64")) {
    return false;
  }
  if (!require(missingCfg.warnings.size() >= 3u,
               "warnings recorded for missing DXCA_CONFIG, invalid bool, and clamp")) {
    return false;
  }
  if (!require(missingCfg.pod.hrtfMode == 2u && missingCfg.pod.muteOnFocusLost == 1u &&
                   missingCfg.pod.btPopGuardEnabled == 1u &&
                   missingCfg.pod.soundFontAutoEnabled == 1u && missingCfg.pod.bgVolumeMilli == 0u,
               "default QoL knobs (hrtf=auto, mute_on_focus_lost=1, bt_pop_guard=1, "
               "soundfont_auto=1)")) {
    return false;
  }

  // Test INI + env knobs (mute_on_focus_lost, bg_volume, midi_gain_db, soundfont_auto, bt_pop_guard).
  {
    const fs::path qolConf = tempRoot / "app" / "dxca.conf";
    std::ofstream qfs(qolConf);
    qfs << "[default]\n"
        << "mute_on_focus_lost = 0\n"
        << "bg_volume = 0.25\n"
        << "midi_gain_db = -3.0\n"
        << "soundfont_auto = 0\n"
        << "bt_pop_guard = 0\n";
  }
  MapEnvLookup qolEnv;
  qolEnv.vars["DXCA_MIDI_GAIN_DB"] = "-90.0";  // clamps to -48.0 dB (-4800 cB)
  ResolvedConfig qolCfg = resolveRuntimeConfig(fakeExe, (tempRoot / "user").string(), qolEnv);
  if (!require(qolCfg.pod.muteOnFocusLost == 0u && qolCfg.pod.bgVolumeMilli == 250u &&
                   qolCfg.pod.soundFontAutoEnabled == 0u && qolCfg.pod.btPopGuardEnabled == 0u,
               "QoL conf knobs parsed cleanly")) {
    return false;
  }
  if (!require(qolCfg.pod.midiGainCentiDb == -4800,
               "MIDI gain knob clamps cleanly to [-48, +12] dB")) {
    return false;
  }
  if (!require(qolCfg.pod.ttsBackend == DXCA_TTS_BACKEND_AVSPEECH && qolCfg.ttsVoice[0] == '\0',
               "default ttsBackend is avspeech (a) and ttsVoice is empty")) {
    return false;
  }

  // Test SAPI TTS backend + voice selection via dxca.conf and env override.
  {
    const fs::path ttsConf = tempRoot / "app" / "dxca.conf";
    std::ofstream tfs(ttsConf);
    tfs << "[default]\n"
        << "tts_backend = say\n"
        << "tts_voice = \"Yuna\"\n";
  }
  MapEnvLookup ttsEnv;
  ResolvedConfig ttsConfCfg = resolveRuntimeConfig(fakeExe, (tempRoot / "user").string(), ttsEnv);
  if (!require(ttsConfCfg.pod.ttsBackend == DXCA_TTS_BACKEND_SAY &&
                   std::string(ttsConfCfg.ttsVoice) == "Yuna",
               "tts_backend=say and tts_voice=Yuna parsed from dxca.conf")) {
    return false;
  }
  ttsEnv.vars["DXCA_TTS_BACKEND"] = "tone";
  ttsEnv.vars["DXCA_TTS_VOICE"] = "Samantha";
  ResolvedConfig ttsEnvCfg = resolveRuntimeConfig(fakeExe, (tempRoot / "user").string(), ttsEnv);
  if (!require(ttsEnvCfg.pod.ttsBackend == DXCA_TTS_BACKEND_TONE &&
                   std::string(ttsEnvCfg.ttsVoice) == "Samantha",
               "DXCA_TTS_BACKEND and DXCA_TTS_VOICE env override dxca.conf")) {
    return false;
  }
  ttsEnv.vars["DXCA_TTS_BACKEND"] = "avspeech";
  ResolvedConfig ttsAvCfg = resolveRuntimeConfig(fakeExe, (tempRoot / "user").string(), ttsEnv);
  if (!require(ttsAvCfg.pod.ttsBackend == DXCA_TTS_BACKEND_AVSPEECH,
               "DXCA_TTS_BACKEND=avspeech maps to DXCA_TTS_BACKEND_AVSPEECH")) {
    return false;
  }
  ttsEnv.vars["DXCA_TTS_BACKEND"] = "auto";
  ResolvedConfig ttsAutoCfg = resolveRuntimeConfig(fakeExe, (tempRoot / "user").string(), ttsEnv);
  if (!require(ttsAutoCfg.pod.ttsBackend == DXCA_TTS_BACKEND_AUTO,
               "DXCA_TTS_BACKEND=auto maps to DXCA_TTS_BACKEND_AUTO")) {
    return false;
  }
  if (!require(ttsAutoCfg.pod.coreMidiVirtualPorts == 1u,
               "default coreMidiVirtualPorts is enabled (1)")) {
    return false;
  }
  ttsEnv.vars["DXCA_COREMIDI_VIRTUAL_PORTS"] = "0";
  ttsEnv.vars["DXCA_TTS_BACKEND"] = "ipc";
  ttsEnv.vars["DXCA_TTS_IPC_SOCKET"] = "/tmp/custom-tts.sock";
  ttsEnv.vars["DXCA_TTS_GAIN_DB"] = "6.5";
  ttsEnv.vars["DXCA_HEAD_TRACKING"] = "ipc";
  ttsEnv.vars["DXCA_HEAD_TRACKING_SOCKET"] = "/tmp/custom-ht.sock";
  ttsEnv.vars["DXCA_HRTF_PROFILE"] = "kemar";
  ttsEnv.vars["DXCA_HRTF_SOFA_PATH"] = "/tmp/hrir.sofa";
  ttsEnv.vars["DXCA_CAPTURE_VOICE_PROCESSING"] = "1";
  ResolvedConfig extCfg = resolveRuntimeConfig(fakeExe, (tempRoot / "user").string(), ttsEnv);
  if (!require(extCfg.pod.coreMidiVirtualPorts == 0u &&
                   extCfg.pod.ttsBackend == DXCA_TTS_BACKEND_IPC &&
                   std::string(extCfg.ttsIpcSocket) == "/tmp/custom-tts.sock" &&
                   extCfg.pod.ttsGainCentiDb == 650 && extCfg.pod.headTrackingMode == 3u &&
                   std::string(extCfg.headTrackingSocket) == "/tmp/custom-ht.sock" &&
                   extCfg.pod.hrtfProfile == DXCA_HRTF_PROFILE_KEMAR &&
                   std::string(extCfg.hrtfSofaPath) == "/tmp/hrir.sofa" &&
                   extCfg.pod.captureVoiceProcessing == 1u,
               "R-CFG-2.6 spatial/voice/ipc knobs parsed cleanly")) {
    return false;
  }

  fs::remove_all(tempRoot, ec);
  return true;
}

bool testOptionalTokenParsers() {
  const auto bTrue = parseBoolToken("true");
  const auto bOff = parseBoolToken("off");
  const auto bBad = parseBoolToken("maybe");
  if (!require(bTrue.has_value() && *bTrue && bOff.has_value() && !*bOff && !bBad.has_value(),
               "parseBoolToken returns std::optional<bool> accurately")) {
    return false;
  }

  const auto rSinc = parseResamplerMode("sinc");
  const auto rBad = parseResamplerMode("nearest");
  if (!require(rSinc.has_value() && *rSinc == DXCA_RESAMPLER_SINC && !rBad.has_value(),
               "parseResamplerMode returns std::optional<uint32_t> accurately")) {
    return false;
  }

  const auto cAuto = parseCaptureMode("auto");
  const auto cBad = parseCaptureMode("loop");
  if (!require(cAuto.has_value() && *cAuto == DXCA_CAPTURE_AUTO && !cBad.has_value(),
               "parseCaptureMode returns std::optional<uint32_t> accurately")) {
    return false;
  }

  const auto hOff = parseHrtfMode("false");
  const auto hOn = parseHrtfMode("1");
  const auto hAuto = parseHrtfMode("auto");
  const auto hBad = parseHrtfMode("ultra");
  if (!require(hOff.has_value() && *hOff == 0u && hOn.has_value() && *hOn == 1u &&
                   hAuto.has_value() && *hAuto == 2u && !hBad.has_value(),
               "parseHrtfMode returns std::optional<uint32_t> accurately")) {
    return false;
  }
  return true;
}

}  // namespace

int main() {
  if (!testPrecedenceDiscoveryAndClamping() || !testOptionalTokenParsers()) {
    return 1;
  }
  std::printf("[config-parser-spec] PASS (discovery + precedence + clamping + POD layout)\n");
  return 0;
}
