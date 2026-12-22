// @formal-binding: F-WINMM-1.1, F-WINMM-2.1 | lean: DxcaCore.RtPeripherals, DxcaCore.PeripheralSemantics
#include "config/env.hpp"
#include "coreaudio/dlssynth_midi.hpp"
#include "generated/peripheral_sem.generated.hpp"
#include "protocol/com_lifecycle.hpp"
#include "protocol/wire_validate.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace dxca::coreaudio {

namespace {

constexpr Float64 kMidiSampleRate = 48000.0;
constexpr UInt32 kMidiChannels = 2u;
constexpr uint32_t kOfflineChunkFrames = 512u;

AudioStreamBasicDescription makeStereoFloatNonInterleavedAsbd() noexcept {
  AudioStreamBasicDescription asbd{};
  asbd.mSampleRate = kMidiSampleRate;
  asbd.mFormatID = kAudioFormatLinearPCM;
  asbd.mFormatFlags =
      kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
  asbd.mBitsPerChannel = 32u;
  asbd.mChannelsPerFrame = kMidiChannels;
  asbd.mFramesPerPacket = 1u;
  asbd.mBytesPerFrame = sizeof(float);
  asbd.mBytesPerPacket = sizeof(float);
  return asbd;
}

float winmmVolumeToDb(uint32_t winmmVolume) noexcept {
  const uint32_t linMilli = dxca::generated::peripheral_sem::winmmVolWordToMilli(winmmVolume);
  const float linear = static_cast<float>(linMilli) * 0.001f;
  if (linear <= 1.0e-5f) {
    return -120.0f;
  }
  return std::clamp(20.0f * std::log10(linear), -120.0f, 0.0f);
}

bool hasSoundBankExtension(const std::filesystem::path& p) {
  std::string ext = p.extension().string();
  for (char& ch : ext) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return ext == ".sf2" || ext == ".dls";
}

std::string findFirstSoundBankInDir(const std::string& dirPath) {
  if (dirPath.empty()) {
    return {};
  }
  std::error_code ec;
  std::vector<std::string> candidates;
  for (const auto& entry : std::filesystem::directory_iterator(dirPath, ec)) {
    if (ec) {
      break;
    }
    if (entry.is_regular_file(ec) && !ec && hasSoundBankExtension(entry.path())) {
      candidates.push_back(entry.path().string());
    }
  }
  if (candidates.empty()) {
    return {};
  }
  std::sort(candidates.begin(), candidates.end());
  return candidates.front();
}

std::string tryLoadSoundBank(AudioUnit synthUnit, const char* explicitPath,
                             bool autoDiscoverSoundFont) noexcept {
  std::string chosen;
  if (explicitPath && *explicitPath) {
    chosen = explicitPath;
  } else if (const char* envPath = dxca::config::getenvNonEmpty("DXCA_SOUNDFONT_PATH")) {
    chosen = envPath;
  } else if (autoDiscoverSoundFont) {
    chosen = DlsSynthMidi::discoverDefaultSoundFont();
  }
  if (chosen.empty()) {
    return {};
  }
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(
      kCFAllocatorDefault, reinterpret_cast<const UInt8*>(chosen.c_str()),
      static_cast<CFIndex>(chosen.size()), false);
  if (!url) {
    return {};
  }
  const OSStatus st = AudioUnitSetProperty(synthUnit, kMusicDeviceProperty_SoundBankURL,
                                           kAudioUnitScope_Global, 0, &url, sizeof(url));
  CFRelease(url);
  return (st == noErr) ? chosen : std::string{};
}

}  // namespace

std::string DlsSynthMidi::discoverDefaultSoundFont(const char* userBanksDirOverride,
                                                   const char* systemBanksDirOverride) {
  std::string userDir;
  if (userBanksDirOverride) {
    userDir = userBanksDirOverride;
  } else if (const char* home = dxca::config::getenvNonEmpty("HOME")) {
    userDir = std::string(home) + "/Library/Audio/Sounds/Banks";
  }
  if (std::string found = findFirstSoundBankInDir(userDir); !found.empty()) {
    return found;
  }
  const std::string sysDir =
      systemBanksDirOverride ? std::string(systemBanksDirOverride) : "/Library/Audio/Sounds/Banks";
  return findFirstSoundBankInDir(sysDir);
}

DlsSynthMidi::~DlsSynthMidi() {
  close();
}

bool DlsSynthMidi::open(bool offlineGenericOutput, const char* soundFontPath, float gainDb,
                        bool autoDiscoverSoundFont) {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  return openLocked(offlineGenericOutput, soundFontPath, gainDb, autoDiscoverSoundFont);
}

bool DlsSynthMidi::openLocked(bool offlineGenericOutput, const char* soundFontPath, float gainDb,
                              bool autoDiscoverSoundFont) {
  teardownLocked();

  AUGraph graph = nullptr;
  if (NewAUGraph(&graph) != noErr || !graph) {
    return false;
  }

  AudioComponentDescription synthDesc{};
  synthDesc.componentType = kAudioUnitType_MusicDevice;
  synthDesc.componentSubType = kAudioUnitSubType_DLSSynth;
  synthDesc.componentManufacturer = kAudioUnitManufacturer_Apple;

  AudioComponentDescription outDesc{};
  outDesc.componentType = kAudioUnitType_Output;
  outDesc.componentSubType = offlineGenericOutput
                                 ? static_cast<OSType>(kAudioUnitSubType_GenericOutput)
                                 : static_cast<OSType>(kAudioUnitSubType_DefaultOutput);
  outDesc.componentManufacturer = kAudioUnitManufacturer_Apple;

  AUNode synthNode = 0;
  AUNode outNode = 0;
  if (AUGraphAddNode(graph, &synthDesc, &synthNode) != noErr ||
      AUGraphAddNode(graph, &outDesc, &outNode) != noErr || AUGraphOpen(graph) != noErr) {
    DisposeAUGraph(graph);
    return false;
  }

  AudioUnit synthUnit = nullptr;
  AudioUnit outUnit = nullptr;
  if (AUGraphNodeInfo(graph, synthNode, nullptr, &synthUnit) != noErr ||
      AUGraphNodeInfo(graph, outNode, nullptr, &outUnit) != noErr || !synthUnit || !outUnit) {
    AUGraphClose(graph);
    DisposeAUGraph(graph);
    return false;
  }

  if (AUGraphConnectNodeInput(graph, synthNode, 0u, outNode, 0u) != noErr) {
    AUGraphClose(graph);
    DisposeAUGraph(graph);
    return false;
  }

  if (offlineGenericOutput) {
    AudioStreamBasicDescription asbd = makeStereoFloatNonInterleavedAsbd();
    (void)AudioUnitSetProperty(synthUnit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output,
                               0u, &asbd, sizeof(asbd));
    (void)AudioUnitSetProperty(outUnit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0u,
                               &asbd, sizeof(asbd));
  }

  const std::string loadedSf = tryLoadSoundBank(synthUnit, soundFontPath, autoDiscoverSoundFont);

  if (AUGraphInitialize(graph) != noErr) {
    AUGraphClose(graph);
    DisposeAUGraph(graph);
    return false;
  }

  if (!offlineGenericOutput) {
    const OSStatus startSt = AUGraphStart(graph);
    if (startSt != noErr) {
      AUGraphUninitialize(graph);
      AUGraphClose(graph);
      DisposeAUGraph(graph);
      return false;
    }
  }

  graph_ = graph;
  synthUnit_ = synthUnit;
  outputUnit_ = outUnit;
  offline_ = offlineGenericOutput;
  open_ = true;
  const int32_t rawGainCenti =
      std::isfinite(gainDb)
          ? static_cast<int32_t>(std::lround(std::clamp(gainDb, -1000.0f, 1000.0f) * 100.0f))
          : 0;
  gainDb_ =
      static_cast<float>(dxca::generated::peripheral_sem::clampDlsSynthGainCenti(rawGainCenti)) *
      0.01f;
  loadedSoundFontPath_ = loadedSf;
  sampleCursor_ = 0u;
  applyVolumeLocked();
  return true;
}

void DlsSynthMidi::close() {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  teardownLocked();
}

bool DlsSynthMidi::isOpen() const {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  return open_;
}

void DlsSynthMidi::setGainDb(float gainDb) {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  const int32_t rawGainCenti =
      std::isfinite(gainDb)
          ? static_cast<int32_t>(std::lround(std::clamp(gainDb, -1000.0f, 1000.0f) * 100.0f))
          : 0;
  gainDb_ =
      static_cast<float>(dxca::generated::peripheral_sem::clampDlsSynthGainCenti(rawGainCenti)) *
      0.01f;
  if (open_ && synthUnit_) {
    applyVolumeLocked();
  }
}

float DlsSynthMidi::gainDb() const {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  return gainDb_;
}

std::string DlsSynthMidi::loadedSoundFontPath() const {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  return loadedSoundFontPath_;
}

bool DlsSynthMidi::sendShortMsg(uint32_t msg) {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (!open_ || !synthUnit_) {
    return false;
  }
  const uint8_t status = static_cast<uint8_t>(msg & 0xFFu);
  const uint32_t msgLen = dxca::protocol::encodeMidiShortMsgLen(status);
  if (msgLen == 0u) {
    return false;
  }
  const UInt32 data1 = (msgLen >= 2u) ? ((msg >> 8u) & 0x7Fu) : 0u;
  const UInt32 data2 = (msgLen >= 3u) ? ((msg >> 16u) & 0x7Fu) : 0u;
  return MusicDeviceMIDIEvent(synthUnit_, status, data1, data2, 0u) == noErr;
}

bool DlsSynthMidi::sendSysEx(const uint8_t* data, uint32_t byteLength) {
  constexpr uint32_t kMaxSysExBytes = 65536u;
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (!open_ || !synthUnit_ || !data || byteLength == 0u || byteLength > kMaxSysExBytes) {
    return false;
  }
  return MusicDeviceSysEx(synthUnit_, data, byteLength) == noErr;
}

bool DlsSynthMidi::loadSoundBankMemory(const uint8_t* data, uint32_t byteLength) {
  constexpr uint32_t kMaxBankBytes = 64u * 1024u * 1024u;
  if (!data || byteLength < 12u || byteLength > kMaxBankBytes) {
    return false;
  }
  if (std::memcmp(data, "RIFF", 4u) != 0 ||
      (std::memcmp(data + 8, "DLS ", 4u) != 0 && std::memcmp(data + 8, "sfbk", 4u) != 0)) {
    return false;
  }

  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (!open_) {
    if (!openLocked(false, nullptr, gainDb_, false)) {
      return false;
    }
  }
  if (!synthUnit_) {
    return false;
  }

  static std::atomic<uint32_t> sBankSeq{0u};
  const uint32_t seq = sBankSeq.fetch_add(1u, std::memory_order_relaxed);
  const char* ext = (std::memcmp(data + 8, "sfbk", 4u) == 0) ? "sf2" : "dls";
  char pathBuf[256]{};
  std::snprintf(pathBuf, sizeof(pathBuf), "/tmp/dxca-dls-%ld-%u.%s", static_cast<long>(::getpid()),
                seq, ext);

  const int fd = ::open(pathBuf, O_RDWR | O_CREAT | O_TRUNC, 0600);
  if (fd < 0) {
    return false;
  }
  size_t written = 0u;
  while (written < byteLength) {
    const ssize_t n = ::write(fd, data + written, byteLength - written);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      ::close(fd);
      ::unlink(pathBuf);
      return false;
    }
    written += static_cast<size_t>(n);
  }
  ::close(fd);

  CFURLRef url = CFURLCreateFromFileSystemRepresentation(
      kCFAllocatorDefault, reinterpret_cast<const UInt8*>(pathBuf),
      static_cast<CFIndex>(std::strlen(pathBuf)), false);
  if (!url) {
    ::unlink(pathBuf);
    return false;
  }
  const OSStatus st = AudioUnitSetProperty(synthUnit_, kMusicDeviceProperty_SoundBankURL,
                                           kAudioUnitScope_Global, 0u, &url, sizeof(url));
  CFRelease(url);
  if (st != noErr) {
    ::unlink(pathBuf);
    return false;
  }
  if (!tempBankPath_.empty() && tempBankPath_ != pathBuf) {
    ::unlink(tempBankPath_.c_str());
  }
  tempBankPath_ = pathBuf;
  loadedSoundFontPath_ = pathBuf;
  return true;
}

bool DlsSynthMidi::reset() {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (!open_ || !synthUnit_) {
    return false;
  }
  bool ok = true;
  for (UInt32 ch = 0u; ch < 16u; ++ch) {
    const UInt32 ccStatus = 0xB0u | ch;
    ok = (MusicDeviceMIDIEvent(synthUnit_, ccStatus, 120u, 0u, 0u) == noErr) && ok;
    ok = (MusicDeviceMIDIEvent(synthUnit_, ccStatus, 123u, 0u, 0u) == noErr) && ok;
    ok = (MusicDeviceMIDIEvent(synthUnit_, ccStatus, 121u, 0u, 0u) == noErr) && ok;
  }
  return ok;
}

bool DlsSynthMidi::setVolume(uint32_t winmmVolume) {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  winmmVolume_ = winmmVolume;
  if (open_ && synthUnit_) {
    applyVolumeLocked();
  }
  return true;
}

uint32_t DlsSynthMidi::getVolume() const {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  return winmmVolume_;
}

bool DlsSynthMidi::renderOfflineFrames(float* outStereoInterleaved, uint32_t frames) {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (!open_ || !offline_ || !outputUnit_ || !outStereoInterleaved || frames == 0u) {
    return false;
  }

  std::vector<float> left(kOfflineChunkFrames, 0.0f);
  std::vector<float> right(kOfflineChunkFrames, 0.0f);
  std::vector<uint8_t> ablStorage(sizeof(AudioBufferList) + sizeof(AudioBuffer), 0u);
  auto* abl = reinterpret_cast<AudioBufferList*>(ablStorage.data());

  uint32_t rendered = 0u;
  while (rendered < frames) {
    const uint32_t chunk = std::min<uint32_t>(frames - rendered, kOfflineChunkFrames);
    std::fill(left.begin(), left.begin() + chunk, 0.0f);
    std::fill(right.begin(), right.begin() + chunk, 0.0f);

    abl->mNumberBuffers = 2u;
    abl->mBuffers[0].mNumberChannels = 1u;
    abl->mBuffers[0].mDataByteSize = chunk * static_cast<UInt32>(sizeof(float));
    abl->mBuffers[0].mData = left.data();
    abl->mBuffers[1].mNumberChannels = 1u;
    abl->mBuffers[1].mDataByteSize = chunk * static_cast<UInt32>(sizeof(float));
    abl->mBuffers[1].mData = right.data();

    AudioUnitRenderActionFlags flags = 0u;
    AudioTimeStamp ts{};
    ts.mFlags = kAudioTimeStampSampleTimeValid;
    ts.mSampleTime = static_cast<Float64>(sampleCursor_);

    if (AudioUnitRender(outputUnit_, &flags, &ts, 0u, chunk, abl) != noErr) {
      return false;
    }
    for (uint32_t i = 0u; i < chunk; ++i) {
      const uint32_t outIdx = (rendered + i) * 2u;
      outStereoInterleaved[outIdx] = left[i];
      outStereoInterleaved[outIdx + 1u] = right[i];
    }
    rendered += chunk;
    sampleCursor_ += chunk;
  }
  return true;
}

void DlsSynthMidi::applyVolumeLocked() {
  if (!synthUnit_) {
    return;
  }
  const int32_t winmmCenti =
      static_cast<int32_t>(std::lround(winmmVolumeToDb(winmmVolume_) * 100.0f));
  const int32_t gainCenti = static_cast<int32_t>(std::lround(gainDb_ * 100.0f));
  const Float32 db = static_cast<Float32>(dxca::generated::peripheral_sem::clampDlsSynthVolumeCenti(
                         winmmCenti, gainCenti)) *
                     0.01f;
  (void)AudioUnitSetParameter(synthUnit_, kMusicDeviceParam_Volume, kAudioUnitScope_Global, 0u, db,
                              0u);
}

void DlsSynthMidi::teardownLocked() {
  if (graph_) {
    if (open_ && !offline_) {
      (void)AUGraphStop(graph_);
    }
    (void)AUGraphUninitialize(graph_);
    (void)AUGraphClose(graph_);
    (void)DisposeAUGraph(graph_);
  }
  graph_ = nullptr;
  synthUnit_ = nullptr;
  outputUnit_ = nullptr;
  open_ = false;
  offline_ = false;
  gainDb_ = 0.0f;
  loadedSoundFontPath_.clear();
  if (!tempBankPath_.empty()) {
    ::unlink(tempBankPath_.c_str());
    tempBankPath_.clear();
  }
  sampleCursor_ = 0u;
}

}  // namespace dxca::coreaudio
