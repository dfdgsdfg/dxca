// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dxca/coreaudio/macos_tts.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern char** environ;

namespace dxca::coreaudio {
namespace {

constexpr uint32_t kOutputRate = 22050u;

uint16_t readLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u);
}

uint32_t readLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8u) |
         (static_cast<uint32_t>(p[2]) << 16u) |
         (static_cast<uint32_t>(p[3]) << 24u);
}

std::string trimView(std::string_view sv) {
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

std::string toLowerAscii(std::string_view sv) {
  std::string out(sv);
  for (char& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

bool waitPidTimeout(pid_t pid, int timeoutMs, int* outStatus) {
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  while (true) {
    int st = 0;
    const pid_t r = waitpid(pid, &st, WNOHANG);
    if (r == pid) {
      if (outStatus) {
        *outStatus = st;
      }
      return WIFEXITED(st) && WEXITSTATUS(st) == 0;
    }
    if (r < 0) {
      return false;
    }
    if (std::chrono::steady_clock::now() >= deadline) {
      kill(pid, SIGKILL);
      (void)waitpid(pid, &st, 0);
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
}

bool runSayCaptureStdout(std::string& outStdout) {
  outStdout.clear();
  int pipefd[2] = {-1, -1};
  if (pipe(pipefd) != 0) {
    return false;
  }
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addclose(&actions, pipefd[0]);
  posix_spawn_file_actions_adddup2(&actions, pipefd[1], STDOUT_FILENO);
  posix_spawn_file_actions_addclose(&actions, pipefd[1]);

  char arg0[] = "/usr/bin/say";
  char arg1[] = "-v";
  char arg2[] = "?";
  char* argv[] = {arg0, arg1, arg2, nullptr};

  pid_t pid = -1;
  const int rc = posix_spawn(&pid, "/usr/bin/say", &actions, nullptr, argv, environ);
  posix_spawn_file_actions_destroy(&actions);
  close(pipefd[1]);
  if (rc != 0 || pid <= 0) {
    close(pipefd[0]);
    return false;
  }

  char buf[4096];
  while (true) {
    struct pollfd pfd{};
    pfd.fd = pipefd[0];
    pfd.events = POLLIN;
    const int pr = poll(&pfd, 1, 3000);
    if (pr <= 0) {
      break;
    }
    const ssize_t n = read(pipefd[0], buf, sizeof(buf));
    if (n <= 0) {
      break;
    }
    outStdout.append(buf, static_cast<size_t>(n));
    if (outStdout.size() > 512u * 1024u) {
      break;
    }
  }
  close(pipefd[0]);
  return waitPidTimeout(pid, 3000, nullptr);
}

std::string resolveSayVoiceName(const std::vector<TtsVoiceEntry>& voices,
                                const std::string& requested) {
  if (voices.empty()) {
    return {};
  }
  if (!requested.empty()) {
    const std::string reqLow = toLowerAscii(requested);
    for (const auto& v : voices) {
      if (toLowerAscii(v.name) == reqLow || toLowerAscii(v.id) == reqLow) {
        return v.name;
      }
    }
    for (const auto& v : voices) {
      if (toLowerAscii(v.name).find(reqLow) != std::string::npos ||
          toLowerAscii(v.lang) == reqLow) {
        return v.name;
      }
    }
  }
  static constexpr const char* kPreferred[] = {"Samantha", "Alex", "Daniel", "Albert"};
  for (const char* pref : kPreferred) {
    for (const auto& v : voices) {
      if (v.name == pref) {
        return v.name;
      }
    }
  }
  for (const auto& v : voices) {
    if (v.lang.rfind("en", 0u) == 0u) {
      return v.name;
    }
  }
  return voices.front().name;
}

}  // namespace

void MacosTtsEngine::resampleFloatToMono22050(const float* srcMono,
                                              size_t srcFrames,
                                              uint32_t srcRate,
                                              uint32_t volume,
                                              std::vector<int16_t>& outPcm) {
  outPcm.clear();
  if (!srcMono || srcFrames == 0u || srcRate == 0u) {
    return;
  }
  const float volGain = static_cast<float>(std::min<uint32_t>(volume, 100u)) / 100.0f;
  if (srcRate == kOutputRate) {
    outPcm.resize(srcFrames);
    for (size_t i = 0; i < srcFrames; ++i) {
      const float s = std::clamp(srcMono[i] * volGain, -1.0f, 1.0f);
      outPcm[i] = static_cast<int16_t>(std::lround(s * 32767.0f));
    }
    return;
  }

  const double ratio = static_cast<double>(kOutputRate) / static_cast<double>(srcRate);
  const size_t dstFrames =
      std::max<size_t>(1u, static_cast<size_t>(std::llround(static_cast<double>(srcFrames) * ratio)));
  outPcm.resize(dstFrames);
  const double step = static_cast<double>(srcRate) / static_cast<double>(kOutputRate);
  for (size_t i = 0; i < dstFrames; ++i) {
    const double pos = static_cast<double>(i) * step;
    const size_t idx0 = std::min(static_cast<size_t>(pos), srcFrames - 1u);
    const size_t idx1 = std::min(idx0 + 1u, srcFrames - 1u);
    const float frac = static_cast<float>(pos - static_cast<double>(idx0));
    const float interp = srcMono[idx0] + (srcMono[idx1] - srcMono[idx0]) * frac;
    const float s = std::clamp(interp * volGain, -1.0f, 1.0f);
    outPcm[i] = static_cast<int16_t>(std::lround(s * 32767.0f));
  }
}

std::vector<TtsVoiceEntry> MacosTtsEngine::parseSayVoiceList(std::string_view output) {
  std::vector<TtsVoiceEntry> out;
  size_t pos = 0u;
  while (pos < output.size()) {
    size_t eol = output.find('\n', pos);
    if (eol == std::string_view::npos) {
      eol = output.size();
    }
    std::string_view line = output.substr(pos, eol - pos);
    pos = eol + 1u;

    const size_t hashPos = line.find('#');
    if (hashPos != std::string_view::npos) {
      line = line.substr(0u, hashPos);
    }
    std::string trimmed = trimView(line);
    if (trimmed.empty()) {
      continue;
    }

    // Format from `/usr/bin/say -v '?'`: "<Name>  <lang>  # <sample>"
    size_t splitPos = trimmed.size();
    while (splitPos > 0u && !std::isspace(static_cast<unsigned char>(trimmed[splitPos - 1u]))) {
      --splitPos;
    }
    if (splitPos == 0u || splitPos >= trimmed.size()) {
      continue;
    }
    std::string lang = trimView(std::string_view(trimmed).substr(splitPos));
    std::string name = trimView(std::string_view(trimmed).substr(0u, splitPos));
    if (name.empty() || lang.empty()) {
      continue;
    }
    // Normalize en_US -> en-US for SAPI/BCP-47 consistency.
    for (char& ch : lang) {
      if (ch == '_') {
        ch = '-';
      }
    }
    TtsVoiceEntry entry{};
    entry.id = "com.apple.say." + name;
    entry.name = std::move(name);
    entry.lang = std::move(lang);
    entry.gender = 0u;
    out.push_back(std::move(entry));
  }
  return out;
}

bool MacosTtsEngine::parseWavToMono22050(const uint8_t* data,
                                         size_t size,
                                         uint32_t volume,
                                         std::vector<int16_t>& outPcm) {
  outPcm.clear();
  if (!data || size < 44u || std::memcmp(data, "RIFF", 4u) != 0 ||
      std::memcmp(data + 8u, "WAVE", 4u) != 0) {
    return false;
  }

  uint16_t audioFormat = 0u;
  uint16_t channels = 0u;
  uint32_t sampleRate = 0u;
  uint16_t bitsPerSample = 0u;
  const uint8_t* pcmPtr = nullptr;
  uint32_t pcmBytes = 0u;

  size_t off = 12u;
  while (off + 8u <= size) {
    const uint32_t chunkSize = readLe32(data + off + 4u);
    const size_t bodyOff = off + 8u;
    if (bodyOff > size || chunkSize > size - bodyOff) {
      break;
    }
    if (std::memcmp(data + off, "fmt ", 4u) == 0 && chunkSize >= 16u) {
      audioFormat = readLe16(data + bodyOff + 0u);
      channels = readLe16(data + bodyOff + 2u);
      sampleRate = readLe32(data + bodyOff + 4u);
      bitsPerSample = readLe16(data + bodyOff + 14u);
    } else if (std::memcmp(data + off, "data", 4u) == 0) {
      pcmPtr = data + bodyOff;
      pcmBytes = chunkSize;
    }
    off = bodyOff + chunkSize + (chunkSize & 1u);
  }

  if (!pcmPtr || pcmBytes == 0u || channels == 0u || sampleRate == 0u) {
    return false;
  }

  std::vector<float> monoFloat;
  if (audioFormat == 1u && bitsPerSample == 16u) {
    const size_t bytesPerFrame = static_cast<size_t>(channels) * 2u;
    const size_t frames = pcmBytes / bytesPerFrame;
    monoFloat.resize(frames, 0.0f);
    for (size_t i = 0; i < frames; ++i) {
      double sum = 0.0;
      for (uint16_t c = 0; c < channels; ++c) {
        const size_t p = (i * channels + c) * 2u;
        const auto s = static_cast<int16_t>(readLe16(pcmPtr + p));
        sum += static_cast<double>(s) / 32768.0;
      }
      monoFloat[i] = static_cast<float>(sum / static_cast<double>(channels));
    }
  } else if (audioFormat == 3u && bitsPerSample == 32u) {
    const size_t bytesPerFrame = static_cast<size_t>(channels) * 4u;
    const size_t frames = pcmBytes / bytesPerFrame;
    monoFloat.resize(frames, 0.0f);
    for (size_t i = 0; i < frames; ++i) {
      double sum = 0.0;
      for (uint16_t c = 0; c < channels; ++c) {
        float f = 0.0f;
        std::memcpy(&f, pcmPtr + (i * channels + c) * 4u, 4u);
        sum += static_cast<double>(f);
      }
      monoFloat[i] = static_cast<float>(sum / static_cast<double>(channels));
    }
  } else {
    return false;
  }

  resampleFloatToMono22050(monoFloat.data(), monoFloat.size(), sampleRate, volume, outPcm);
  return !outPcm.empty();
}

std::vector<TtsVoiceEntry> MacosTtsEngine::enumerateVoicesSay() {
  static std::mutex cacheMu;
  static bool cached = false;
  static std::vector<TtsVoiceEntry> cachedVoices;

  std::lock_guard<std::mutex> lk(cacheMu);
  if (cached) {
    return cachedVoices;
  }
  std::string stdoutText;
  if (runSayCaptureStdout(stdoutText)) {
    cachedVoices = parseSayVoiceList(stdoutText);
    if (!cachedVoices.empty()) {
      cached = true;
    }
  }
  return cachedVoices;
}

TtsSynthResult MacosTtsEngine::synthesizeSay(const TtsSynthRequest& req) {
  TtsSynthResult res{};
  res.activeBackend = DXCA_TTS_BACKEND_SAY;
  res.sampleRate = kOutputRate;
  if (req.textUtf8.empty()) {
    res.ok = true;
    return res;
  }

  static std::atomic<uint64_t> tmpSeq{1u};
  const uint64_t seq = tmpSeq.fetch_add(1u, std::memory_order_relaxed);
  const std::string wavPath =
      "/tmp/dxca-tts-" + std::to_string(static_cast<long>(getpid())) + "-" + std::to_string(seq) + ".wav";

  // Pick valid macOS say voice if requested.
  std::string pickedVoice;
  {
    std::string listOut;
    if (runSayCaptureStdout(listOut)) {
      pickedVoice = resolveSayVoiceName(parseSayVoiceList(listOut), req.voiceNameOrId);
    }
  }

  const int32_t clampedRate = std::clamp(req.rate, -10, 10);
  const int32_t wpm = static_cast<int32_t>(
      std::lround(175.0 * std::pow(1.09, static_cast<double>(clampedRate))));
  const std::string rateArg = std::to_string(std::clamp(wpm, 80, 420));

  std::vector<std::string> argsStorage;
  argsStorage.emplace_back("/usr/bin/say");
  argsStorage.emplace_back("--file-format=WAVE");
  argsStorage.emplace_back("--data-format=LEI16@22050");
  argsStorage.emplace_back("-r");
  argsStorage.emplace_back(rateArg);
  if (!pickedVoice.empty()) {
    argsStorage.emplace_back("-v");
    argsStorage.emplace_back(pickedVoice);
  }
  argsStorage.emplace_back("-o");
  argsStorage.emplace_back(wavPath);
  argsStorage.emplace_back("--");
  argsStorage.emplace_back(req.textUtf8);

  std::vector<char*> argv;
  argv.reserve(argsStorage.size() + 1u);
  for (auto& s : argsStorage) {
    argv.push_back(s.data());
  }
  argv.push_back(nullptr);

  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);

  pid_t pid = -1;
  const int spawnRc = posix_spawn(&pid, "/usr/bin/say", &actions, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  if (spawnRc != 0 || pid <= 0) {
    unlink(wavPath.c_str());
    return res;
  }

  if (!waitPidTimeout(pid, 10000, nullptr)) {
    unlink(wavPath.c_str());
    return res;
  }

  std::FILE* fp = std::fopen(wavPath.c_str(), "rb");
  std::vector<uint8_t> wavBytes;
  if (fp) {
    std::fseek(fp, 0, SEEK_END);
    const long sz = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    if (sz > 0 && sz <= 32L * 1024L * 1024L) {
      wavBytes.resize(static_cast<size_t>(sz));
      const size_t got = std::fread(wavBytes.data(), 1u, wavBytes.size(), fp);
      wavBytes.resize(got);
    }
    std::fclose(fp);
  }
  unlink(wavPath.c_str());

  if (wavBytes.empty()) {
    return res;
  }
  res.ok = parseWavToMono22050(wavBytes.data(), wavBytes.size(), req.volume, res.pcmMono);
  return res;
}

TtsSynthResult MacosTtsEngine::synthesizeTone(const TtsSynthRequest& req) {
  TtsSynthResult res{};
  res.activeBackend = DXCA_TTS_BACKEND_TONE;
  res.sampleRate = kOutputRate;
  res.ok = true;
  if (req.textUtf8.empty()) {
    return res;
  }

  const double speedScale = std::pow(1.08, static_cast<double>(std::clamp(req.rate, -10, 10)));
  const double durSec = std::clamp((0.18 + 0.045 * static_cast<double>(req.textUtf8.size())) / speedScale,
                                   0.12, 6.0);
  const size_t frames = static_cast<size_t>(std::llround(durSec * static_cast<double>(kOutputRate)));
  const double baseFreq =
      220.0 * std::pow(2.0, static_cast<double>(std::clamp(req.pitch, -10, 10)) / 20.0);
  const double volGain = static_cast<double>(std::min<uint32_t>(req.volume, 100u)) / 100.0;

  res.pcmMono.resize(frames);
  constexpr double kTwoPi = 6.283185307179586;
  const size_t syllableLen = std::max<size_t>(1u, frames / std::max<size_t>(1u, req.textUtf8.size() / 3u));
  for (size_t i = 0; i < frames; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(kOutputRate);
    const size_t chIdx = (i * req.textUtf8.size()) / std::max<size_t>(1u, frames);
    const uint8_t ch = static_cast<uint8_t>(req.textUtf8[std::min(chIdx, req.textUtf8.size() - 1u)]);
    const double mod = 1.0 + 0.06 * static_cast<double>(static_cast<int>(ch % 7u) - 3);
    const double f = baseFreq * mod;
    const double sylPhase = static_cast<double>(i % syllableLen) / static_cast<double>(syllableLen);
    const double env = std::sin(3.141592653589793 * sylPhase);
    const double fadeIn = std::min(1.0, static_cast<double>(i) / 220.0);
    const double fadeOut = std::min(1.0, static_cast<double>(frames - 1u - i) / 220.0);
    const double wave = 0.65 * std::sin(kTwoPi * f * t) + 0.25 * std::sin(kTwoPi * f * 2.0 * t);
    const double sample = std::clamp(wave * (0.35 + 0.65 * env) * fadeIn * fadeOut * volGain * 0.45,
                                     -1.0, 1.0);
    res.pcmMono[i] = static_cast<int16_t>(std::lround(sample * 32767.0));
  }
  return res;
}

std::vector<TtsVoiceEntry> MacosTtsEngine::enumerateVoices(uint32_t backend) {
  std::vector<TtsVoiceEntry> voices;
  if (backend == DXCA_TTS_BACKEND_AVSPEECH || backend == DXCA_TTS_BACKEND_AUTO) {
    voices = enumerateVoicesAvSpeech();
    if (!voices.empty()) {
      return voices;
    }
    voices = enumerateVoicesSay();
    if (!voices.empty()) {
      return voices;
    }
  } else if (backend == DXCA_TTS_BACKEND_SAY) {
    voices = enumerateVoicesSay();
    if (!voices.empty()) {
      return voices;
    }
  }

  TtsVoiceEntry fallback{};
  fallback.id = "com.dxca.tts.tone";
  fallback.name = "DXCA Offline Tone Voice";
  fallback.lang = "en-US";
  fallback.gender = 0u;
  voices.push_back(std::move(fallback));
  return voices;
}

TtsSynthResult MacosTtsEngine::synthesize(const TtsSynthRequest& req) {
  if (req.backend == DXCA_TTS_BACKEND_TONE) {
    return synthesizeTone(req);
  }
  if (req.backend == DXCA_TTS_BACKEND_SAY) {
    TtsSynthResult sayRes = synthesizeSay(req);
    if (sayRes.ok || !req.allowFallback) {
      return sayRes;
    }
    return synthesizeTone(req);
  }

  // Default: DXCA_TTS_BACKEND_AVSPEECH (Backend a) or DXCA_TTS_BACKEND_AUTO.
  TtsSynthResult avRes = synthesizeAvSpeech(req);
  if (avRes.ok || !req.allowFallback) {
    return avRes;
  }
  TtsSynthResult sayRes = synthesizeSay(req);
  if (sayRes.ok) {
    return sayRes;
  }
  return synthesizeTone(req);
}

}  // namespace dxca::coreaudio
