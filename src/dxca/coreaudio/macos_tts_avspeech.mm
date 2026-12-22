// SPDX-License-Identifier: LGPL-2.1-or-later
#import <AVFAudio/AVFAudio.h>
#import <Foundation/Foundation.h>

#include "coreaudio/macos_tts.hpp"
#include "protocol/com_lifecycle.hpp"

#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cctype>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace dxca::coreaudio {
namespace {

std::string toLowerAscii(std::string_view s) {
  std::string out(s);
  for (char& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

uint32_t inferVoiceGender(AVSpeechSynthesisVoice* v) {
#if defined(__MAC_OS_X_VERSION_MAX_ALLOWED) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 101500
  if (@available(macOS 10.15, *)) {
    const AVSpeechSynthesisVoiceGender g = v.gender;
    if (g == AVSpeechSynthesisVoiceGenderMale) {
      return 1u;
    }
    if (g == AVSpeechSynthesisVoiceGenderFemale) {
      return 2u;
    }
  }
#endif
  (void)v;
  return 0u;
}

AVSpeechSynthesisVoice* resolveAvSpeechVoice(NSArray<AVSpeechSynthesisVoice*>* voices,
                                             const std::string& requested) {
  if (!voices || [voices count] == 0) {
    return nil;
  }
  if (!requested.empty()) {
    NSString* reqStr = [NSString stringWithUTF8String:requested.c_str()];
    if (reqStr) {
      for (AVSpeechSynthesisVoice* v in voices) {
        if ([v.identifier isEqualToString:reqStr] ||
            [v.name caseInsensitiveCompare:reqStr] == NSOrderedSame) {
          return v;
        }
      }
      const std::string reqLow = toLowerAscii(requested);
      for (AVSpeechSynthesisVoice* v in voices) {
        const char* nameUtf8 = v.name ? v.name.UTF8String : "";
        const char* idUtf8 = v.identifier ? v.identifier.UTF8String : "";
        const char* langUtf8 = v.language ? v.language.UTF8String : "";
        if (toLowerAscii(nameUtf8).find(reqLow) != std::string::npos ||
            toLowerAscii(idUtf8).find(reqLow) != std::string::npos ||
            toLowerAscii(langUtf8) == reqLow) {
          return v;
        }
      }
    }
  }

  static constexpr const char* kPreferredEnglish[] = {
      "Samantha", "Alex", "Daniel", "Albert", "Victoria", "Fred",
  };
  for (const char* pref : kPreferredEnglish) {
    NSString* target = [NSString stringWithUTF8String:pref];
    for (AVSpeechSynthesisVoice* v in voices) {
      if ([v.name isEqualToString:target]) {
        return v;
      }
    }
  }
  for (AVSpeechSynthesisVoice* v in voices) {
    if (v.language && [v.language hasPrefix:@"en"]) {
      return v;
    }
  }
  return voices[0];
}

float mapSapiRateToAvSpeech(int32_t rate) {
  const int32_t clamped = std::clamp(rate, -10, 10);
  const float minRate = AVSpeechUtteranceMinimumSpeechRate;
  const float defRate = AVSpeechUtteranceDefaultSpeechRate;
  const float maxRate = AVSpeechUtteranceMaximumSpeechRate;
  if (clamped == 0) {
    return defRate;
  }
  if (clamped < 0) {
    const float t = static_cast<float>(clamped + 10) / 10.0f;
    return minRate + t * (defRate - minRate);
  }
  const float t = static_cast<float>(clamped) / 10.0f;
  return defRate + t * (maxRate - defRate);
}

struct AvSynthState {
  std::mutex mu;
  std::condition_variable cv;
  bool started = false;
  bool done = false;
  bool cancelled = false;
  uint32_t srcSampleRate = 22050u;
  std::vector<float> monoSamples;
};

void appendPcmBuffer(AVAudioPCMBuffer* pcm, AvSynthState& st) {
  constexpr size_t kMaxSynthFloats = 32u * 1024u * 1024u;
  const AVAudioFrameCount frames = pcm.frameLength;
  if (frames == 0u) {
    return;
  }
  AVAudioFormat* fmt = pcm.format;
  const uint32_t channels = std::max<uint32_t>(1u, static_cast<uint32_t>(fmt.channelCount));
  const uint32_t sr = static_cast<uint32_t>(std::lround(fmt.sampleRate));
  const AVAudioCommonFormat cf = fmt.commonFormat;

  protocol::ScopedHierarchicalLock lk(st.mu, protocol::LockLevel::Xapo);
  if (st.cancelled || st.monoSamples.size() + frames > kMaxSynthFloats) {
    return;
  }
  if (sr >= 8000u && sr <= 192000u) {
    st.srcSampleRate = sr;
  }
  const size_t base = st.monoSamples.size();
  st.monoSamples.resize(base + frames, 0.0f);

  if (cf == AVAudioPCMFormatFloat32 && pcm.floatChannelData != nullptr) {
    float* const* chData = pcm.floatChannelData;
    if (fmt.isInterleaved) {
      const float* src = chData[0];
      for (AVAudioFrameCount i = 0; i < frames; ++i) {
        double sum = 0.0;
        for (uint32_t c = 0; c < channels; ++c) {
          sum += src[i * channels + c];
        }
        st.monoSamples[base + i] = static_cast<float>(sum / static_cast<double>(channels));
      }
    } else {
      for (AVAudioFrameCount i = 0; i < frames; ++i) {
        double sum = 0.0;
        for (uint32_t c = 0; c < channels; ++c) {
          sum += chData[c][i];
        }
        st.monoSamples[base + i] = static_cast<float>(sum / static_cast<double>(channels));
      }
    }
  } else if (cf == AVAudioPCMFormatInt16 && pcm.int16ChannelData != nullptr) {
    int16_t* const* chData = pcm.int16ChannelData;
    constexpr float kScale = 1.0f / 32768.0f;
    if (fmt.isInterleaved) {
      const int16_t* src = chData[0];
      for (AVAudioFrameCount i = 0; i < frames; ++i) {
        double sum = 0.0;
        for (uint32_t c = 0; c < channels; ++c) {
          sum += static_cast<float>(src[i * channels + c]) * kScale;
        }
        st.monoSamples[base + i] = static_cast<float>(sum / static_cast<double>(channels));
      }
    } else {
      for (AVAudioFrameCount i = 0; i < frames; ++i) {
        double sum = 0.0;
        for (uint32_t c = 0; c < channels; ++c) {
          sum += static_cast<float>(chData[c][i]) * kScale;
        }
        st.monoSamples[base + i] = static_cast<float>(sum / static_cast<double>(channels));
      }
    }
  } else if (cf == AVAudioPCMFormatInt32 && pcm.int32ChannelData != nullptr) {
    int32_t* const* chData = pcm.int32ChannelData;
    constexpr double kScale = 1.0 / 2147483648.0;
    if (fmt.isInterleaved) {
      const int32_t* src = chData[0];
      for (AVAudioFrameCount i = 0; i < frames; ++i) {
        double sum = 0.0;
        for (uint32_t c = 0; c < channels; ++c) {
          sum += static_cast<double>(src[i * channels + c]) * kScale;
        }
        st.monoSamples[base + i] = static_cast<float>(sum / static_cast<double>(channels));
      }
    } else {
      for (AVAudioFrameCount i = 0; i < frames; ++i) {
        double sum = 0.0;
        for (uint32_t c = 0; c < channels; ++c) {
          sum += static_cast<double>(chData[c][i]) * kScale;
        }
        st.monoSamples[base + i] = static_cast<float>(sum / static_cast<double>(channels));
      }
    }
  }
}

}  // namespace

std::vector<TtsVoiceEntry> MacosTtsEngine::enumerateVoicesAvSpeech() {
  std::vector<TtsVoiceEntry> out;
  @autoreleasepool {
    NSArray<AVSpeechSynthesisVoice*>* voices = [AVSpeechSynthesisVoice speechVoices];
    if (!voices) {
      return out;
    }
    out.reserve([voices count]);
    for (AVSpeechSynthesisVoice* v in voices) {
      TtsVoiceEntry entry{};
      entry.id = v.identifier ? std::string(v.identifier.UTF8String) : std::string{};
      entry.name = v.name ? std::string(v.name.UTF8String) : std::string{};
      entry.lang = v.language ? std::string(v.language.UTF8String) : std::string{};
      entry.gender = inferVoiceGender(v);
      if (!entry.name.empty() || !entry.id.empty()) {
        out.push_back(std::move(entry));
      }
    }
  }
  return out;
}

TtsSynthResult MacosTtsEngine::synthesizeAvSpeech(const TtsSynthRequest& req) {
  TtsSynthResult res{};
  res.activeBackend = DXCA_TTS_BACKEND_AVSPEECH;
  res.sampleRate = 22050u;
  if (req.textUtf8.empty()) {
    res.ok = true;
    return res;
  }

  @autoreleasepool {
    NSString* text = [NSString stringWithUTF8String:req.textUtf8.c_str()];
    if (!text) {
      text = [[NSString alloc] initWithBytes:req.textUtf8.data()
                                      length:req.textUtf8.size()
                                    encoding:NSUTF8StringEncoding];
    }
    if (!text || [text length] == 0) {
      return res;
    }

    NSArray<AVSpeechSynthesisVoice*>* voices = [AVSpeechSynthesisVoice speechVoices];
    AVSpeechSynthesisVoice* picked = resolveAvSpeechVoice(voices, req.voiceNameOrId);
    AVSpeechUtterance* utt = [AVSpeechUtterance speechUtteranceWithString:text];
    if (picked) {
      utt.voice = picked;
    }
    utt.rate = mapSapiRateToAvSpeech(req.rate);
    const float clampedPitch = static_cast<float>(std::clamp(
        std::pow(2.0, static_cast<double>(std::clamp(req.pitch, -10, 10)) / 20.0), 0.5, 2.0));
    utt.pitchMultiplier = clampedPitch;
    utt.volume = 1.0f;

    auto st = std::make_shared<AvSynthState>();
    AVSpeechSynthesizer* synth = [[AVSpeechSynthesizer alloc] init];

    auto startSynthesis = ^{
      {
        protocol::ScopedHierarchicalLock lk(st->mu, protocol::LockLevel::Xapo);
        if (st->cancelled) {
          return;
        }
      }
      [synth writeUtterance:utt
           toBufferCallback:^(AVAudioBuffer* buffer) {
             {
               protocol::ScopedHierarchicalLock lk(st->mu, protocol::LockLevel::Xapo);
               if (st->cancelled) {
                 return;
               }
               if (!st->started) {
                 st->started = true;
                 st->cv.notify_all();
               }
             }
             if (![buffer isKindOfClass:[AVAudioPCMBuffer class]]) {
               return;
             }
             AVAudioPCMBuffer* pcm = static_cast<AVAudioPCMBuffer*>(buffer);
             if (pcm.frameLength == 0u) {
               {
                 protocol::ScopedHierarchicalLock lk(st->mu, protocol::LockLevel::Xapo);
                 st->done = true;
               }
               st->cv.notify_all();
               return;
             }
             appendPcmBuffer(pcm, *st);
           }];
    };

    bool finished = false;
    if (pthread_main_np() != 0) {
      startSynthesis();
      NSRunLoop* rl = [NSRunLoop currentRunLoop];
      NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:8.0];
      while ([[NSDate date] compare:deadline] == NSOrderedAscending) {
        {
          protocol::ScopedHierarchicalLock lk(st->mu, protocol::LockLevel::Xapo);
          if (st->done) {
            finished = true;
            break;
          }
        }
        [rl runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
      }
      if (!finished) {
        {
          protocol::ScopedHierarchicalLock lk(st->mu, protocol::LockLevel::Xapo);
          st->cancelled = true;
        }
        [synth stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
      }
    } else {
      // Dispatch onto main queue: succeeds when winemac.drv / AppKit pumps main RunLoop,
      // and bails cleanly within 450ms in headless console Wine so fallback can run.
      dispatch_async(dispatch_get_main_queue(), startSynthesis);
      protocol::ScopedHierarchicalLock lk(st->mu, protocol::LockLevel::Xapo);
      const bool startedOk = st->cv.wait_for(lk.underlying(), std::chrono::milliseconds(450),
                                             [&]() { return st->started || st->done; });
      if (!startedOk && !st->started && !st->done) {
        st->cancelled = true;
        lk.unlock();
        dispatch_async(dispatch_get_main_queue(), ^{
          [synth stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
        });
        return res;
      }
      st->cv.wait_for(lk.underlying(), std::chrono::milliseconds(8000), [&]() { return st->done; });
      finished = st->done;
      if (!finished) {
        st->cancelled = true;
        lk.unlock();
        dispatch_async(dispatch_get_main_queue(), ^{
          [synth stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
        });
      }
    }

    std::vector<float> captured;
    uint32_t srcRate = 22050u;
    {
      protocol::ScopedHierarchicalLock lk(st->mu, protocol::LockLevel::Xapo);
      captured = std::move(st->monoSamples);
      srcRate = st->srcSampleRate;
    }
    if (captured.empty()) {
      return res;
    }
    resampleFloatToMono22050(captured.data(), captured.size(), srcRate, req.volume, res.pcmMono);
    res.ok = !res.pcmMono.empty();
  }
  return res;
}

}  // namespace dxca::coreaudio
