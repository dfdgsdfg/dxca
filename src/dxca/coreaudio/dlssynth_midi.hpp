#pragma once

#include <AudioToolbox/AudioToolbox.h>

#include <cstdint>
#include <mutex>
#include <string>

namespace dxca::coreaudio {

// Isolated AudioToolbox AUGraph wrapping Apple's kAudioUnitSubType_DLSSynth.
// Kept outside dxca_dsp_rt and AudioSession so MIDI synthesis never allocates
// inside or blocks the primary AUHAL mixer IOProc.
class DlsSynthMidi {
 public:
  DlsSynthMidi() = default;
  ~DlsSynthMidi();

  DlsSynthMidi(const DlsSynthMidi&) = delete;
  DlsSynthMidi& operator=(const DlsSynthMidi&) = delete;

  static std::string discoverDefaultSoundFont(const char* userBanksDirOverride = nullptr,
                                              const char* systemBanksDirOverride = nullptr);

  bool open(bool offlineGenericOutput = false,
            const char* soundFontPath = nullptr,
            float gainDb = 0.0f,
            bool autoDiscoverSoundFont = true);
  void close();

  bool isOpen() const;
  void setGainDb(float gainDb);
  float gainDb() const;
  std::string loadedSoundFontPath() const;
  bool sendShortMsg(uint32_t msg);
  bool sendSysEx(const uint8_t* data, uint32_t byteLength);
  bool loadSoundBankMemory(const uint8_t* data, uint32_t byteLength);
  bool reset();
  bool setVolume(uint32_t winmmVolume);
  uint32_t getVolume() const;
  bool renderOfflineFrames(float* outStereoInterleaved, uint32_t frames);

 private:
  bool openLocked(bool offlineGenericOutput,
                  const char* soundFontPath,
                  float gainDb,
                  bool autoDiscoverSoundFont);
  void applyVolumeLocked();
  void teardownLocked();

  mutable std::mutex mu_{};
  AUGraph graph_ = nullptr;
  AudioUnit synthUnit_ = nullptr;
  AudioUnit outputUnit_ = nullptr;
  bool open_ = false;
  bool offline_ = false;
  uint32_t winmmVolume_ = 0xFFFFFFFFu;
  float gainDb_ = 0.0f;
  std::string loadedSoundFontPath_{};
  std::string tempBankPath_{};
  uint64_t sampleCursor_ = 0u;
};

}  // namespace dxca::coreaudio
