#include "dxca/coreaudio/dlssynth_midi.hpp"

#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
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
  const float left = static_cast<float>(winmmVolume & 0xFFFFu) / 65535.0f;
  const float right = static_cast<float>((winmmVolume >> 16u) & 0xFFFFu) / 65535.0f;
  const float linear = std::clamp(0.5f * (left + right), 0.0f, 1.0f);
  if (linear <= 1.0e-5f) {
    return -120.0f;
  }
  return std::clamp(20.0f * std::log10(linear), -120.0f, 0.0f);
}

void tryLoadSoundBank(AudioUnit synthUnit, const char* explicitPath) noexcept {
  const char* path = (explicitPath && *explicitPath) ? explicitPath : std::getenv("DXCA_SOUNDFONT_PATH");
  if (!path || !*path) {
    return;
  }
  CFURLRef url = CFURLCreateFromFileSystemRepresentation(
      kCFAllocatorDefault, reinterpret_cast<const UInt8*>(path),
      static_cast<CFIndex>(std::strlen(path)), false);
  if (!url) {
    return;
  }
  (void)AudioUnitSetProperty(synthUnit, kMusicDeviceProperty_SoundBankURL, kAudioUnitScope_Global,
                             0, &url, sizeof(url));
  CFRelease(url);
}

}  // namespace

DlsSynthMidi::~DlsSynthMidi() { close(); }

bool DlsSynthMidi::open(bool offlineGenericOutput, const char* soundFontPath) {
  std::lock_guard<std::mutex> lock(mu_);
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
      AUGraphAddNode(graph, &outDesc, &outNode) != noErr ||
      AUGraphOpen(graph) != noErr) {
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

  tryLoadSoundBank(synthUnit, soundFontPath);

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
  sampleCursor_ = 0u;
  applyVolumeLocked();
  return true;
}

void DlsSynthMidi::close() {
  std::lock_guard<std::mutex> lock(mu_);
  teardownLocked();
}

bool DlsSynthMidi::isOpen() const {
  std::lock_guard<std::mutex> lock(mu_);
  return open_;
}

bool DlsSynthMidi::sendShortMsg(uint32_t msg) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!open_ || !synthUnit_) {
    return false;
  }
  const UInt32 status = msg & 0xFFu;
  const UInt32 data1 = (msg >> 8u) & 0xFFu;
  const UInt32 data2 = (msg >> 16u) & 0xFFu;
  return MusicDeviceMIDIEvent(synthUnit_, status, data1, data2, 0u) == noErr;
}

bool DlsSynthMidi::sendSysEx(const uint8_t* data, uint32_t byteLength) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!open_ || !synthUnit_ || !data || byteLength == 0u) {
    return false;
  }
  return MusicDeviceSysEx(synthUnit_, data, byteLength) == noErr;
}

bool DlsSynthMidi::reset() {
  std::lock_guard<std::mutex> lock(mu_);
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
  std::lock_guard<std::mutex> lock(mu_);
  winmmVolume_ = winmmVolume;
  if (open_ && synthUnit_) {
    applyVolumeLocked();
  }
  return true;
}

uint32_t DlsSynthMidi::getVolume() const {
  std::lock_guard<std::mutex> lock(mu_);
  return winmmVolume_;
}

bool DlsSynthMidi::renderOfflineFrames(float* outStereoInterleaved, uint32_t frames) {
  std::lock_guard<std::mutex> lock(mu_);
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
  const Float32 db = winmmVolumeToDb(winmmVolume_);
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
  sampleCursor_ = 0u;
}

}  // namespace dxca::coreaudio
