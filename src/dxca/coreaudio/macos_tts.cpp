// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-SAPI-1.1, F-SAPI-2.1 | lean: DxcaCore.WireValidate, DxcaCore.AssetCodecs, DxcaCore.PeripheralSemantics
#include "config/env.hpp"
#include "coreaudio/macos_tts.hpp"
#include "generated/peripheral_sem.generated.hpp"
#include "protocol/com_lifecycle.hpp"
#include "protocol/wire_validate.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern char** environ;

namespace dxca::coreaudio {
namespace {

constexpr uint32_t kOutputRate = 22050u;
constexpr uint32_t kDttsMagic = 0x53545444u;  // "DTTS" little-endian
constexpr uint16_t kDttsVersion = 1u;
constexpr uint16_t kDttsOpEnumVoices = 1u;
constexpr uint16_t kDttsOpSynthesize = 2u;
constexpr int kIpcTimeoutMs = 5000;

void writeLe16(uint8_t* p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFFu);
  p[1] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
}

void writeLe32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v & 0xFFu);
  p[1] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
  p[2] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
  p[3] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

uint16_t readLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8u);
}

uint32_t readLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8u) |
         (static_cast<uint32_t>(p[2]) << 16u) | (static_cast<uint32_t>(p[3]) << 24u);
}

bool sendAllTimeout(int fd, const uint8_t* data, size_t len, int timeoutMs) {
  size_t off = 0u;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  while (off < len) {
    const auto remMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now());
    if (remMs.count() <= 0) {
      return false;
    }
    struct pollfd pfd{};
    pfd.fd = fd;
    pfd.events = POLLOUT;
    const int pr = poll(&pfd, 1, static_cast<int>(remMs.count()));
    if (pr < 0 && errno == EINTR) {
      continue;
    }
    if (pr <= 0) {
      return false;
    }
    const ssize_t n = send(fd, data + off, len - off, 0);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      return false;
    }
    off += static_cast<size_t>(n);
  }
  return true;
}

bool recvAllTimeout(int fd, uint8_t* dst, size_t len, int timeoutMs) {
  size_t off = 0u;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
  while (off < len) {
    const auto remMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now());
    if (remMs.count() <= 0) {
      return false;
    }
    struct pollfd pfd{};
    pfd.fd = fd;
    pfd.events = POLLIN;
    const int pr = poll(&pfd, 1, static_cast<int>(remMs.count()));
    if (pr < 0 && errno == EINTR) {
      continue;
    }
    if (pr <= 0) {
      return false;
    }
    const ssize_t n = recv(fd, dst + off, len - off, 0);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      return false;
    }
    off += static_cast<size_t>(n);
  }
  return true;
}

int connectUnixSocketTimeout(const std::string& path, int timeoutMs) {
  if (path.empty() || path.size() >= sizeof(sockaddr_un{}.sun_path)) {
    return -1;
  }
  const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) {
    return -1;
  }
#ifdef SO_NOSIGPIPE
  {
    const int one = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
  }
#endif
  const int flags = fcntl(fd, F_GETFL, 0);
  if (flags >= 0) {
    (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  }
  struct sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path, path.data(), path.size());
  addr.sun_path[path.size()] = '\0';

  if (connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
    if (errno != EINPROGRESS) {
      close(fd);
      return -1;
    }
    struct pollfd pfd{};
    pfd.fd = fd;
    pfd.events = POLLOUT;
    if (poll(&pfd, 1, timeoutMs) <= 0) {
      close(fd);
      return -1;
    }
    int soErr = 0;
    socklen_t errLen = sizeof(soErr);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &soErr, &errLen) != 0 || soErr != 0) {
      close(fd);
      return -1;
    }
  }
  return fd;
}

bool dttsExchange(const std::string& socketPath, uint16_t op, int32_t rate, int32_t pitch,
                  uint32_t volume, std::string_view voiceUtf8, std::string_view textUtf8,
                  uint32_t& outSampleRate, uint32_t& outChannels,
                  std::vector<uint8_t>& outPayload) {
  outPayload.clear();
  if (voiceUtf8.size() > 1024u || textUtf8.size() > 256u * 1024u) {
    return false;
  }
  const int fd = connectUnixSocketTimeout(socketPath, 1000);
  if (fd < 0) {
    return false;
  }

  std::vector<uint8_t> reqBuf(28u + voiceUtf8.size() + textUtf8.size(), 0u);
  writeLe32(reqBuf.data() + 0u, kDttsMagic);
  writeLe16(reqBuf.data() + 4u, kDttsVersion);
  writeLe16(reqBuf.data() + 6u, op);
  writeLe32(reqBuf.data() + 8u, static_cast<uint32_t>(rate));
  writeLe32(reqBuf.data() + 12u, static_cast<uint32_t>(pitch));
  writeLe32(reqBuf.data() + 16u, volume);
  writeLe32(reqBuf.data() + 20u, static_cast<uint32_t>(voiceUtf8.size()));
  writeLe32(reqBuf.data() + 24u, static_cast<uint32_t>(textUtf8.size()));
  if (!voiceUtf8.empty()) {
    std::memcpy(reqBuf.data() + 28u, voiceUtf8.data(), voiceUtf8.size());
  }
  if (!textUtf8.empty()) {
    std::memcpy(reqBuf.data() + 28u + voiceUtf8.size(), textUtf8.data(), textUtf8.size());
  }

  bool ok = sendAllTimeout(fd, reqBuf.data(), reqBuf.size(), kIpcTimeoutMs);
  uint8_t hdr[20]{};
  if (ok) {
    ok = recvAllTimeout(fd, hdr, sizeof(hdr), kIpcTimeoutMs);
  }
  if (!ok) {
    close(fd);
    return false;
  }

  const uint32_t magic = readLe32(hdr + 0u);
  const uint16_t ver = readLe16(hdr + 4u);
  const uint16_t channels = readLe16(hdr + 6u);
  const uint32_t statusU32 = readLe32(hdr + 8u);
  const uint32_t sampleRate = readLe32(hdr + 12u);
  const uint32_t payloadBytes = readLe32(hdr + 16u);
  if (!dxca::protocol::validateDttsResponseHeader(magic, ver, statusU32, payloadBytes)) {
    close(fd);
    return false;
  }
  outPayload.resize(payloadBytes);
  if (payloadBytes > 0u && !recvAllTimeout(fd, outPayload.data(), payloadBytes, kIpcTimeoutMs)) {
    close(fd);
    outPayload.clear();
    return false;
  }
  outSampleRate = sampleRate;
  outChannels = std::max<uint32_t>(1u, channels);
  close(fd);
  return true;
}

std::vector<TtsVoiceEntry> parseIpcVoiceTable(const uint8_t* data, size_t size) {
  std::vector<TtsVoiceEntry> out;
  if (!data || size == 0u) {
    return out;
  }
  std::string_view sv(reinterpret_cast<const char*>(data), size);
  size_t pos = 0u;
  while (pos < sv.size()) {
    size_t eol = sv.find('\n', pos);
    if (eol == std::string_view::npos) eol = sv.size();
    std::string_view line = sv.substr(pos, eol - pos);
    pos = eol + 1u;
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1u);
    }
    if (line.empty()) continue;

    // Columns: id \t name \t lang \t gender
    std::string_view cols[4];
    size_t colIdx = 0u;
    size_t cPos = 0u;
    while (colIdx < 4u && cPos <= line.size()) {
      size_t tab = line.find('\t', cPos);
      if (tab == std::string_view::npos) {
        cols[colIdx++] = line.substr(cPos);
        break;
      }
      cols[colIdx++] = line.substr(cPos, tab - cPos);
      cPos = tab + 1u;
    }
    TtsVoiceEntry v{};
    v.id = std::string(cols[0]);
    v.name = colIdx > 1u && !cols[1].empty() ? std::string(cols[1]) : v.id;
    v.lang = colIdx > 2u && !cols[2].empty() ? std::string(cols[2]) : std::string("en-US");
    if (colIdx > 3u && !cols[3].empty()) {
      v.gender = static_cast<uint32_t>(std::strtoul(std::string(cols[3]).c_str(), nullptr, 10));
    }
    if (!v.name.empty() || !v.id.empty()) {
      out.push_back(std::move(v));
    }
  }
  return out;
}

class AvSpeechTtsBackend final : public ITtsBackend {
public:
  std::vector<TtsVoiceEntry> enumerateVoices() override {
    return MacosTtsEngine::enumerateVoicesAvSpeech();
  }
  TtsSynthResult synthesize(const TtsSynthRequest& req) override {
    return MacosTtsEngine::synthesizeAvSpeech(req);
  }
};

class SayTtsBackend final : public ITtsBackend {
public:
  explicit SayTtsBackend(MacosTtsEngine& eng) : eng_(eng) {}
  std::vector<TtsVoiceEntry> enumerateVoices() override { return eng_.enumerateVoicesSay(); }
  TtsSynthResult synthesize(const TtsSynthRequest& req) override {
    return MacosTtsEngine::synthesizeSay(req);
  }

private:
  MacosTtsEngine& eng_;
};

class IpcTtsBackend final : public ITtsBackend {
public:
  explicit IpcTtsBackend(const MacosTtsEngine& eng) : eng_(eng) {}
  std::vector<TtsVoiceEntry> enumerateVoices() override { return eng_.enumerateVoicesIpc(); }
  TtsSynthResult synthesize(const TtsSynthRequest& req) override { return eng_.synthesizeIpc(req); }

private:
  const MacosTtsEngine& eng_;
};

class ToneTtsBackend final : public ITtsBackend {
public:
  std::vector<TtsVoiceEntry> enumerateVoices() override {
    TtsVoiceEntry fallback{};
    fallback.id = "com.dxca.tts.tone";
    fallback.name = "DXCA Offline Tone Voice";
    fallback.lang = "en-US";
    return {fallback};
  }
  TtsSynthResult synthesize(const TtsSynthRequest& req) override {
    return MacosTtsEngine::synthesizeTone(req);
  }
};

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
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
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
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_CLOEXEC_DEFAULT);

  char arg0[] = "/usr/bin/say";
  char arg1[] = "-v";
  char arg2[] = "?";
  char* argv[] = {arg0, arg1, arg2, nullptr};

  pid_t pid = -1;
  const int rc = posix_spawn(&pid, "/usr/bin/say", &actions, &attr, argv, environ);
  posix_spawnattr_destroy(&attr);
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

void MacosTtsEngine::resampleFloatToMono22050(const float* srcMono, size_t srcFrames,
                                              uint32_t srcRate, uint32_t volume,
                                              std::vector<int16_t>& outPcm) {
  outPcm.clear();
  if (!srcMono || srcFrames == 0u || srcRate == 0u) {
    return;
  }
  auto clampFinite = [](float x) noexcept -> float {
    return std::isfinite(x) ? std::clamp(x, -1.0f, 1.0f) : 0.0f;
  };
  const float volGain =
      static_cast<float>(dxca::generated::peripheral_sem::sapiVolumeToGainMilli(volume)) * 0.001f;
  if (srcRate == kOutputRate) {
    outPcm.resize(srcFrames);
    for (size_t i = 0; i < srcFrames; ++i) {
      const float s = clampFinite(srcMono[i] * volGain);
      outPcm[i] = static_cast<int16_t>(std::lround(s * 32767.0f));
    }
    return;
  }

  const double ratio = static_cast<double>(kOutputRate) / static_cast<double>(srcRate);
  const size_t dstFrames = std::max<size_t>(
      1u, static_cast<size_t>(std::llround(static_cast<double>(srcFrames) * ratio)));
  outPcm.resize(dstFrames);
  const double step = static_cast<double>(srcRate) / static_cast<double>(kOutputRate);
  for (size_t i = 0; i < dstFrames; ++i) {
    const double pos = static_cast<double>(i) * step;
    const size_t idx0 = std::min(static_cast<size_t>(pos), srcFrames - 1u);
    const size_t idx1 = std::min(idx0 + 1u, srcFrames - 1u);
    const float frac = static_cast<float>(pos - static_cast<double>(idx0));
    const float interp = srcMono[idx0] + (srcMono[idx1] - srcMono[idx0]) * frac;
    const float s = clampFinite(interp * volGain);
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

bool MacosTtsEngine::parseWavToMono22050(const uint8_t* data, size_t size, uint32_t volume,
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
    const auto step = dxca::protocol::stepRiffChunk(size, off, chunkSize);
    if (!step.valid) {
      break;
    }
    if (std::memcmp(data + off, "fmt ", 4u) == 0 && step.bodyLen >= 16u) {
      audioFormat = readLe16(data + step.bodyStart + 0u);
      channels = readLe16(data + step.bodyStart + 2u);
      sampleRate = readLe32(data + step.bodyStart + 4u);
      bitsPerSample = readLe16(data + step.bodyStart + 14u);
    } else if (std::memcmp(data + off, "data", 4u) == 0) {
      pcmPtr = data + step.bodyStart;
      pcmBytes = static_cast<uint32_t>(step.bodyLen);
    }
    off = step.nextPos;
  }

  if (!pcmPtr || pcmBytes == 0u || channels == 0u || sampleRate < 8000u || sampleRate > 192000u) {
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

  protocol::ScopedHierarchicalLock lk(cacheMu, protocol::LockLevel::Xapo);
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

  char wavTmpl[] = "/tmp/dxca-tts-XXXXXX.wav";
  const int tmpFd = mkstemps(wavTmpl, 4);
  if (tmpFd < 0) {
    return res;
  }
  close(tmpFd);
  const std::string wavPath(wavTmpl);

  // Pick valid macOS say voice if requested.
  std::string pickedVoice;
  {
    std::string listOut;
    if (runSayCaptureStdout(listOut)) {
      pickedVoice = resolveSayVoiceName(parseSayVoiceList(listOut), req.voiceNameOrId);
    }
  }

  const uint32_t wpm = dxca::generated::peripheral_sem::sapiRateToSayWpm(req.rate);
  const std::string rateArg = std::to_string(wpm);
  const auto sanitized =
      dxca::generated::peripheral_sem::sanitizeSapiVoiceParams(req.rate, req.pitch, req.volume);
  std::string spokenText = req.textUtf8;
  if (sanitized.pitch != 0) {
    // macOS `say` embedded pitch baseline (`[[pbas +N]]` / `[[pbas -N]]` in half-steps/units).
    const int64_t pbasDelta = sanitized.pitch * 2;
    spokenText = std::string("[[pbas ") + (pbasDelta > 0 ? "+" : "") + std::to_string(pbasDelta) +
                 "]] " + req.textUtf8;
  }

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
  argsStorage.emplace_back(spokenText);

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
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_CLOEXEC_DEFAULT);

  pid_t pid = -1;
  const int spawnRc = posix_spawn(&pid, "/usr/bin/say", &actions, &attr, argv.data(), environ);
  posix_spawnattr_destroy(&attr);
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

  const auto sanitized =
      dxca::generated::peripheral_sem::sanitizeSapiVoiceParams(req.rate, req.pitch, req.volume);
  const double speedScale = std::pow(1.08, static_cast<double>(sanitized.rate));
  const double durSec =
      std::clamp((0.18 + 0.045 * static_cast<double>(req.textUtf8.size())) / speedScale, 0.12, 6.0);
  const size_t frames =
      static_cast<size_t>(std::llround(durSec * static_cast<double>(kOutputRate)));
  const double baseFreq = 220.0 * std::pow(2.0, static_cast<double>(sanitized.pitch) / 20.0);
  const double volGain = static_cast<double>(dxca::generated::peripheral_sem::sapiVolumeToGainMilli(
                             static_cast<uint32_t>(sanitized.volume))) *
                         0.001;

  res.pcmMono.resize(frames);
  constexpr double kTwoPi = 6.283185307179586;
  const size_t syllableLen =
      std::max<size_t>(1u, frames / std::max<size_t>(1u, req.textUtf8.size() / 3u));
  for (size_t i = 0; i < frames; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(kOutputRate);
    const size_t chIdx = (i * req.textUtf8.size()) / std::max<size_t>(1u, frames);
    const uint8_t ch =
        static_cast<uint8_t>(req.textUtf8[std::min(chIdx, req.textUtf8.size() - 1u)]);
    const double mod = 1.0 + 0.06 * static_cast<double>(static_cast<int>(ch % 7u) - 3);
    const double f = baseFreq * mod;
    const double sylPhase = static_cast<double>(i % syllableLen) / static_cast<double>(syllableLen);
    const double env = std::sin(3.141592653589793 * sylPhase);
    const double fadeIn = std::min(1.0, static_cast<double>(i) / 220.0);
    const double fadeOut = std::min(1.0, static_cast<double>(frames - 1u - i) / 220.0);
    const double wave = 0.65 * std::sin(kTwoPi * f * t) + 0.25 * std::sin(kTwoPi * f * 2.0 * t);
    const double sample =
        std::clamp(wave * (0.35 + 0.65 * env) * fadeIn * fadeOut * volGain * 0.45, -1.0, 1.0);
    res.pcmMono[i] = static_cast<int16_t>(std::lround(sample * 32767.0));
  }
  return res;
}

void MacosTtsEngine::setIpcSocketPath(std::string_view socketPath) {
  protocol::ScopedHierarchicalLock lk(socketMu_, protocol::LockLevel::Xapo);
  if (!socketPath.empty()) {
    ipcSocketPath_ = std::string(socketPath);
  }
}

std::string MacosTtsEngine::ipcSocketPath() const {
  if (const char* envSock = dxca::config::getenvNonEmpty("DXCA_TTS_IPC_SOCKET")) {
    return std::string(envSock);
  }
  protocol::ScopedHierarchicalLock lk(socketMu_, protocol::LockLevel::Xapo);
  return ipcSocketPath_;
}

std::vector<TtsVoiceEntry> MacosTtsEngine::enumerateVoicesIpc() const {
  uint32_t sr = 0u;
  uint32_t ch = 1u;
  std::vector<uint8_t> payload;
  if (!dttsExchange(ipcSocketPath(), kDttsOpEnumVoices, 0, 0, 100u, "", "", sr, ch, payload)) {
    return {};
  }
  return parseIpcVoiceTable(payload.data(), payload.size());
}

TtsSynthResult MacosTtsEngine::synthesizeIpc(const TtsSynthRequest& req) const {
  TtsSynthResult res{};
  res.activeBackend = DXCA_TTS_BACKEND_IPC;
  res.sampleRate = kOutputRate;
  if (req.textUtf8.empty()) {
    res.ok = true;
    return res;
  }
  uint32_t sr = 0u;
  uint32_t ch = 1u;
  std::vector<uint8_t> payload;
  // Send unity volume (100) to the IPC daemon and apply req.volume once locally in
  // resampleFloatToMono22050 to avoid double-attenuating (v^2) the synthesized speech.
  if (!dttsExchange(ipcSocketPath(), kDttsOpSynthesize, req.rate, req.pitch, 100u,
                    req.voiceNameOrId, req.textUtf8, sr, ch, payload)) {
    return res;
  }
  if (payload.empty() || sr < 8000u || sr > 192000u || ch == 0u || ch > 2u ||
      (payload.size() % (ch * sizeof(int16_t))) != 0u) {
    return res;
  }
  const size_t frames = payload.size() / (ch * sizeof(int16_t));
  std::vector<float> monoFloat(frames, 0.0f);
  const auto* samples = reinterpret_cast<const int16_t*>(payload.data());
  for (size_t i = 0u; i < frames; ++i) {
    double sum = 0.0;
    for (uint32_t c = 0u; c < ch; ++c) {
      sum += static_cast<double>(samples[i * ch + c]) / 32768.0;
    }
    monoFloat[i] = static_cast<float>(sum / static_cast<double>(ch));
  }
  resampleFloatToMono22050(monoFloat.data(), frames, sr, req.volume, res.pcmMono);
  res.ok = !res.pcmMono.empty();
  return res;
}

std::vector<TtsVoiceEntry> MacosTtsEngine::enumerateVoices(uint32_t backend) {
  AvSpeechTtsBackend avBackend;
  SayTtsBackend sayBackend(*this);
  IpcTtsBackend ipcBackend(*this);
  ToneTtsBackend toneBackend;

  if (backend == DXCA_TTS_BACKEND_IPC) {
    auto voices = ipcBackend.enumerateVoices();
    if (!voices.empty()) {
      return voices;
    }
  }
  if (backend == DXCA_TTS_BACKEND_AVSPEECH || backend == DXCA_TTS_BACKEND_AUTO ||
      backend == DXCA_TTS_BACKEND_IPC) {
    auto voices = avBackend.enumerateVoices();
    if (!voices.empty()) {
      return voices;
    }
    voices = sayBackend.enumerateVoices();
    if (!voices.empty()) {
      return voices;
    }
  } else if (backend == DXCA_TTS_BACKEND_SAY) {
    auto voices = sayBackend.enumerateVoices();
    if (!voices.empty()) {
      return voices;
    }
  }

  return toneBackend.enumerateVoices();
}

TtsSynthResult MacosTtsEngine::synthesize(const TtsSynthRequest& req) {
  AvSpeechTtsBackend avBackend;
  SayTtsBackend sayBackend(*this);
  IpcTtsBackend ipcBackend(*this);
  ToneTtsBackend toneBackend;

  if (req.backend == DXCA_TTS_BACKEND_TONE) {
    return toneBackend.synthesize(req);
  }
  if (req.backend == DXCA_TTS_BACKEND_IPC) {
    TtsSynthResult ipcRes = ipcBackend.synthesize(req);
    if (ipcRes.ok || !req.allowFallback) {
      return ipcRes;
    }
    TtsSynthResult avRes = avBackend.synthesize(req);
    if (avRes.ok) {
      return avRes;
    }
    TtsSynthResult sayRes = sayBackend.synthesize(req);
    if (sayRes.ok) {
      return sayRes;
    }
    return toneBackend.synthesize(req);
  }
  if (req.backend == DXCA_TTS_BACKEND_SAY) {
    TtsSynthResult sayRes = sayBackend.synthesize(req);
    if (sayRes.ok || !req.allowFallback) {
      return sayRes;
    }
    return toneBackend.synthesize(req);
  }

  // Default: DXCA_TTS_BACKEND_AVSPEECH (Backend a) or DXCA_TTS_BACKEND_AUTO.
  TtsSynthResult avRes = avBackend.synthesize(req);
  if (avRes.ok || !req.allowFallback) {
    return avRes;
  }
  TtsSynthResult sayRes = sayBackend.synthesize(req);
  if (sayRes.ok) {
    return sayRes;
  }
  return toneBackend.synthesize(req);
}

}  // namespace dxca::coreaudio
