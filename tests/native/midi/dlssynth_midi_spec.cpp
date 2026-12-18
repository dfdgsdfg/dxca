#include "dxca/coreaudio/dlssynth_midi.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "dlssynth_midi_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

}  // namespace

int main() {
  dxca::coreaudio::DlsSynthMidi synth;
  if (!check(synth.open(true, nullptr), "DlsSynthMidi::open(offline) failed")) {
    return 1;
  }
  if (!check(synth.isOpen(), "DlsSynthMidi::isOpen should be true")) {
    return 1;
  }

  // Program change ch 0 -> Acoustic Grand Piano, Note On C4/E4/G4, Pitch Bend, GM SysEx.
  static constexpr uint8_t kGmSystemOn[] = {0xF0u, 0x7Eu, 0x7Fu, 0x09u, 0x01u, 0xF7u};
  if (!check(synth.sendSysEx(kGmSystemOn, sizeof(kGmSystemOn)), "sendSysEx failed") ||
      !check(synth.sendShortMsg(0x000000C0u), "sendShortMsg PROGRAM_CHANGE failed") ||
      !check(synth.sendShortMsg(0x007F3C90u), "sendShortMsg NOTE_ON C4 failed") ||
      !check(synth.sendShortMsg(0x007F4090u), "sendShortMsg NOTE_ON E4 failed") ||
      !check(synth.sendShortMsg(0x007F4390u), "sendShortMsg NOTE_ON G4 failed") ||
      !check(synth.sendShortMsg(0x004000E0u), "sendShortMsg PITCH_BEND failed")) {
    return 1;
  }

  std::vector<float> pcm(4096u * 2u, 0.0f);
  if (!check(synth.renderOfflineFrames(pcm.data(), 4096u), "renderOfflineFrames failed")) {
    return 1;
  }

  double sumSq = 0.0;
  for (float s : pcm) {
    if (!check(std::isfinite(s), "non-finite sample produced by DLSSynth")) {
      return 1;
    }
    sumSq += static_cast<double>(s) * static_cast<double>(s);
  }
  const double rms = std::sqrt(sumSq / static_cast<double>(pcm.size()));
  if (!check(rms > 1.0e-4, "rendered MIDI PCM is effectively silent")) {
    return 1;
  }

  if (!check(synth.setVolume(0x80008000u) && synth.getVolume() == 0x80008000u,
             "volume set/get mismatch") ||
      !check(synth.reset(), "reset failed")) {
    return 1;
  }
  synth.close();
  if (!check(!synth.isOpen(), "isOpen after close should be false")) {
    return 1;
  }

  // Fallback check when an invalid soundfont path is provided.
  if (!check(synth.open(true, "/nonexistent/invalid.sf2"),
             "open with missing soundfont should still fall back cleanly")) {
    return 1;
  }
  pcm.assign(2048u * 2u, 0.0f);
  if (!check(synth.sendShortMsg(0x007F3C90u) && synth.renderOfflineFrames(pcm.data(), 2048u),
             "fallback render failed")) {
    return 1;
  }
  double fbSq = 0.0;
  for (float s : pcm) {
    fbSq += static_cast<double>(s) * static_cast<double>(s);
  }
  const double fbRms = std::sqrt(fbSq / static_cast<double>(pcm.size()));
  if (!check(fbRms > 1.0e-4, "fallback rendered MIDI PCM should remain non-silent")) {
    return 1;
  }
  synth.close();

  // Discover user vs system SoundFont directories (user takes precedence, alphabetical order).
  {
    namespace fs = std::filesystem;
    const fs::path tmpRoot = fs::temp_directory_path() / "dxca_sf_discover_tmp";
    std::error_code ec;
    fs::remove_all(tmpRoot, ec);
    const fs::path userBanks = tmpRoot / "user_banks";
    const fs::path sysBanks = tmpRoot / "sys_banks";
    fs::create_directories(userBanks, ec);
    fs::create_directories(sysBanks, ec);
    {
      std::ofstream(sysBanks / "a_sys.sf2") << "dummy";
    }
    const std::string sysPicked = dxca::coreaudio::DlsSynthMidi::discoverDefaultSoundFont(
        userBanks.c_str(), sysBanks.c_str());
    if (!check(sysPicked == (sysBanks / "a_sys.sf2").string(),
               "discoverDefaultSoundFont should fall back to system Banks dir")) {
      return 1;
    }
    {
      std::ofstream(userBanks / "z_user.dls") << "dummy";
      std::ofstream(userBanks / "b_user.sf2") << "dummy";
    }
    const std::string userPicked = dxca::coreaudio::DlsSynthMidi::discoverDefaultSoundFont(
        userBanks.c_str(), sysBanks.c_str());
    if (!check(userPicked == (userBanks / "b_user.sf2").string(),
               "discoverDefaultSoundFont should prefer user dir and sort alphabetically")) {
      return 1;
    }
    fs::remove_all(tmpRoot, ec);
  }

  // Verify midi_gain_db attenuates DLSSynth offline rendered output.
  {
    dxca::coreaudio::DlsSynthMidi attenSynth;
    if (!check(attenSynth.open(true, nullptr, -18.0f, false),
               "DlsSynthMidi::open with -18 dB trim failed")) {
      return 1;
    }
    if (!check(attenSynth.sendShortMsg(0x000000C0u) && attenSynth.sendShortMsg(0x007F3C90u) &&
                   attenSynth.sendShortMsg(0x007F4090u) && attenSynth.sendShortMsg(0x007F4390u),
               "attenSynth MIDI events failed")) {
      return 1;
    }
    std::vector<float> attenPcm(4096u * 2u, 0.0f);
    if (!check(attenSynth.renderOfflineFrames(attenPcm.data(), 4096u),
               "attenSynth renderOfflineFrames failed")) {
      return 1;
    }
    double aSq = 0.0;
    for (float s : attenPcm) {
      aSq += static_cast<double>(s) * s;
    }
    const double attenRms = std::sqrt(aSq / static_cast<double>(attenPcm.size()));
    if (!check(attenRms > 1.0e-5 && attenRms < rms * 0.35,
               "midi_gain_db=-18 dB should attenuate rendered MIDI RMS")) {
      return 1;
    }
    attenSynth.close();
  }

  std::printf("dxca-dlssynth-midi-spec passed (offline RMS=%.6f)\n", rms);
  return 0;
}
