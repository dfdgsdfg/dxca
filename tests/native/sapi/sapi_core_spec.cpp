// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dxca/coreaudio/macos_tts.hpp"
#include "sapi/sapi_core.hpp"

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace dxca::sapi;
using namespace dxca::coreaudio;

bool require(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[sapi-core-spec] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

double computeRms(const std::vector<int16_t>& pcm) {
  if (pcm.empty()) {
    return 0.0;
  }
  double sumSq = 0.0;
  for (int16_t s : pcm) {
    const double n = static_cast<double>(s) / 32768.0;
    sumSq += n * n;
  }
  return std::sqrt(sumSq / static_cast<double>(pcm.size()));
}

bool testUtfConversionAndXmlParser() {
  const std::u16string origU16 = u"Hello \uC548\uB155 \U0001F50A";
  const std::string utf8 = utf16ToUtf8(origU16);
  const std::u16string roundTrip = utf8ToUtf16(utf8);
  if (!require(roundTrip == origU16, "UTF-16 <-> UTF-8 roundtrip preserves BMP + surrogate pairs")) {
    return false;
  }

  SapiParseContext ctx{};
  ctx.baseRate = 0;
  ctx.basePitch = 0;
  ctx.baseVolume = 80u;
  const std::string xml =
      "<rate absspeed=\"3\">Fast <volume level=\"50\"><pitch absmiddle=\"2\">"
      "Hi &amp; bye</pitch></volume></rate><silence msec=\"250\"/>Tail";
  const auto segs = parseSapiMarkup(xml, kSpfIsXml, ctx);
  if (!require(segs.size() == 4u, "XML split produces expected 4 segments")) {
    return false;
  }
  if (!require(!segs[0].isSilence && segs[0].textUtf8 == "Fast" && segs[0].rate == 3 &&
                   segs[0].volume == 80u,
               "first XML segment inherits rate=3 volume=80")) {
    return false;
  }
  if (!require(!segs[1].isSilence && segs[1].textUtf8 == "Hi & bye" && segs[1].rate == 3 &&
                   segs[1].volume == 50u && segs[1].pitch == 2,
               "nested volume/pitch &amp; entities parsed")) {
    return false;
  }
  if (!require(segs[2].isSilence && segs[2].silenceMs == 250u,
               "self-closing silence tag emits 250 ms pause")) {
    return false;
  }
  if (!require(!segs[3].isSilence && segs[3].textUtf8 == "Tail" && segs[3].rate == 0 &&
                   segs[3].volume == 80u,
               "closing tags restore base voice parameters")) {
    return false;
  }

  // Verify SPF_IS_NOT_XML preserves literal brackets.
  const auto rawSegs = parseSapiMarkup("<rate>literal</rate>", kSpfIsNotXml, ctx);
  if (!require(rawSegs.size() == 1u && rawSegs[0].textUtf8 == "<rate>literal</rate>",
               "SPF_IS_NOT_XML keeps XML tags literal")) {
    return false;
  }

  // Queue + SPF_PURGEBEFORESPEAK state machine.
  SapiQueueState q{};
  const uint32_t s1 = q.enqueue(rawSegs, "", false);
  const uint32_t gen1 = q.generation();
  if (!require(s1 == 1u && q.runningState() == kSprsIsSpeaking && q.pendingCount() == 1u,
               "queue tracks stream number and speaking state")) {
    return false;
  }
  const uint32_t s2 = q.enqueue(segs, "Samantha", true);
  if (!require(s2 == 2u && q.generation() > gen1 && q.pendingCount() == 1u,
               "SPF_PURGEBEFORESPEAK clears pending queue and advances generation")) {
    return false;
  }
  QueuedUtterance popped{};
  if (!require(q.popNext(popped) && popped.streamNumber == 2u, "popNext yields new utterance")) {
    return false;
  }
  q.finishCurrent(2u);
  if (!require(q.isIdle() && q.runningState() == kSprsDone, "finishCurrent returns queue to SPRS_DONE")) {
    return false;
  }
  return true;
}

bool testSayListAndWavParsing() {
  const std::string sampleList =
      "Albert              en_US    # Hello! My name is Albert.\n"
      "Samantha            en_US    # Hello, my name is Samantha.\n"
      "Yuna                ko_KR    # Annyeonghaseyo.\n";
  const auto parsed = MacosTtsEngine::parseSayVoiceList(sampleList);
  if (!require(parsed.size() == 3u && parsed[1].name == "Samantha" && parsed[1].lang == "en-US" &&
                   parsed[2].name == "Yuna" && parsed[2].lang == "ko-KR",
               "parseSayVoiceList parses macOS voice names and normalizes BCP-47 tags")) {
    return false;
  }

  // Build synthetic mono 16-bit 22050 Hz RIFF/WAVE header + 220 frames.
  std::vector<uint8_t> wav(44u + 220u * 2u, 0u);
  std::memcpy(wav.data(), "RIFF", 4u);
  const uint32_t riffSz = static_cast<uint32_t>(wav.size() - 8u);
  std::memcpy(wav.data() + 4u, &riffSz, 4u);
  std::memcpy(wav.data() + 8u, "WAVEfmt ", 8u);
  const uint32_t fmtSz = 16u;
  const uint16_t fmtTag = 1u;
  const uint16_t ch = 1u;
  const uint32_t sr = 22050u;
  const uint32_t br = 44100u;
  const uint16_t ba = 2u;
  const uint16_t bps = 16u;
  std::memcpy(wav.data() + 16u, &fmtSz, 4u);
  std::memcpy(wav.data() + 20u, &fmtTag, 2u);
  std::memcpy(wav.data() + 22u, &ch, 2u);
  std::memcpy(wav.data() + 24u, &sr, 4u);
  std::memcpy(wav.data() + 28u, &br, 4u);
  std::memcpy(wav.data() + 32u, &ba, 2u);
  std::memcpy(wav.data() + 34u, &bps, 2u);
  std::memcpy(wav.data() + 36u, "data", 4u);
  const uint32_t dataSz = 220u * 2u;
  std::memcpy(wav.data() + 40u, &dataSz, 4u);
  for (uint32_t i = 0u; i < 220u; ++i) {
    const int16_t s = static_cast<int16_t>(12000.0 * std::sin(0.1 * static_cast<double>(i)));
    std::memcpy(wav.data() + 44u + i * 2u, &s, 2u);
  }
  std::vector<int16_t> outPcm;
  if (!require(MacosTtsEngine::parseWavToMono22050(wav.data(), wav.size(), 50u, outPcm) &&
                   outPcm.size() == 220u && computeRms(outPcm) > 0.05,
               "parseWavToMono22050 decodes RIFF WAV and applies volume scaling")) {
    return false;
  }
  return true;
}

bool testAllTtsBackends() {
  MacosTtsEngine engine;

  // Deterministic offline tone backend.
  TtsSynthRequest toneReq{};
  toneReq.textUtf8 = "Offline tone verification";
  toneReq.volume = 80u;
  toneReq.backend = DXCA_TTS_BACKEND_TONE;
  toneReq.allowFallback = false;
  const TtsSynthResult toneRes = engine.synthesize(toneReq);
  if (!require(toneRes.ok && toneRes.activeBackend == DXCA_TTS_BACKEND_TONE &&
                   toneRes.sampleRate == 22050u && !toneRes.pcmMono.empty() &&
                   computeRms(toneRes.pcmMono) > 0.01,
               "tone backend produces deterministic non-silent 22050 Hz PCM")) {
    return false;
  }

  TtsSynthRequest zeroVolReq = toneReq;
  zeroVolReq.volume = 0u;
  const TtsSynthResult zeroRes = MacosTtsEngine::synthesizeTone(zeroVolReq);
  if (!require(zeroRes.ok && computeRms(zeroRes.pcmMono) == 0.0,
               "tone backend respects volume=0 silence")) {
    return false;
  }

  // Backend a: AVFAudio AVSpeechSynthesizer (runs directly on main thread in this spec).
  const auto avVoices = engine.enumerateVoices(DXCA_TTS_BACKEND_AVSPEECH);
  if (!require(!avVoices.empty(), "AVSpeech backend enumerates macOS voices")) {
    return false;
  }
  TtsSynthRequest avReq{};
  avReq.textUtf8 = "Hello from A V Speech";
  avReq.voiceNameOrId = "Samantha";
  avReq.volume = 100u;
  avReq.backend = DXCA_TTS_BACKEND_AVSPEECH;
  avReq.allowFallback = false;
  const TtsSynthResult avRes = engine.synthesize(avReq);
  if (!require(avRes.ok && avRes.activeBackend == DXCA_TTS_BACKEND_AVSPEECH &&
                   !avRes.pcmMono.empty() && computeRms(avRes.pcmMono) > 0.005,
               "AVSpeech backend synthesizes non-silent 22050 Hz PCM")) {
    return false;
  }

  // Backend b: /usr/bin/say subprocess backend.
  const auto sayVoices = engine.enumerateVoices(DXCA_TTS_BACKEND_SAY);
  if (!require(!sayVoices.empty(), "say backend enumerates macOS voices")) {
    return false;
  }
  TtsSynthRequest sayReq{};
  sayReq.textUtf8 = "Hello from macOS say";
  sayReq.voiceNameOrId = "Samantha";
  sayReq.volume = 100u;
  sayReq.backend = DXCA_TTS_BACKEND_SAY;
  sayReq.allowFallback = false;
  const TtsSynthResult sayRes = engine.synthesize(sayReq);
  if (!require(sayRes.ok && sayRes.activeBackend == DXCA_TTS_BACKEND_SAY &&
                   !sayRes.pcmMono.empty() && computeRms(sayRes.pcmMono) > 0.005,
               "say backend synthesizes non-silent 22050 Hz PCM")) {
    return false;
  }

  std::printf("[sapi-core-spec] voices: avspeech=%zu say=%zu | frames: tone=%zu av=%zu say=%zu\n",
              avVoices.size(), sayVoices.size(), toneRes.pcmMono.size(), avRes.pcmMono.size(),
              sayRes.pcmMono.size());
  return true;
}

bool testIpcBackendAndFallback() {
  const std::string missingSock =
      "/tmp/dxca-missing-tts-" + std::to_string(static_cast<long>(getpid())) + ".sock";
  unlink(missingSock.c_str());

  MacosTtsEngine engine;
  engine.setIpcSocketPath(missingSock);

  // Missing socket with allowFallback=false must fail cleanly; allowFallback=true must fall back.
  TtsSynthRequest strictReq{};
  strictReq.textUtf8 = "Fallback check";
  strictReq.backend = DXCA_TTS_BACKEND_IPC;
  strictReq.allowFallback = false;
  if (!require(!engine.synthesize(strictReq).ok, "IPC strict mode fails when socket missing")) {
    return false;
  }
  TtsSynthRequest fbReq = strictReq;
  fbReq.allowFallback = true;
  const TtsSynthResult fbRes = engine.synthesize(fbReq);
  if (!require(fbRes.ok && fbRes.activeBackend != DXCA_TTS_BACKEND_IPC && !fbRes.pcmMono.empty(),
               "IPC missing socket gracefully falls back to avspeech/say/tone")) {
    return false;
  }

  // Spin up an in-process AF_UNIX DTTS v1 mock server and verify ENUM_VOICES + SYNTHESIZE + bad magic rejection.
  const std::string sockPath =
      "/tmp/dxca-test-tts-" + std::to_string(static_cast<long>(getpid())) + ".sock";
  unlink(sockPath.c_str());
  const int srvFd = socket(AF_UNIX, SOCK_STREAM, 0);
  if (!require(srvFd >= 0, "create mock AF_UNIX server socket")) {
    return false;
  }
  struct sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sockPath.c_str());
  if (!require(bind(srvFd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0 &&
                   listen(srvFd, 4) == 0,
               "bind/listen mock DTTS v1 socket")) {
    close(srvFd);
    unlink(sockPath.c_str());
    return false;
  }

  std::atomic<bool> sendBadMagic{false};
  std::thread srvThread([&]() {
    for (int connIdx = 0; connIdx < 3; ++connIdx) {
      const int cfd = accept(srvFd, nullptr, nullptr);
      if (cfd < 0) break;
      uint8_t reqHdr[28]{};
      size_t got = 0u;
      while (got < sizeof(reqHdr)) {
        const ssize_t n = recv(cfd, reqHdr + got, sizeof(reqHdr) - got, 0);
        if (n <= 0) break;
        got += static_cast<size_t>(n);
      }
      const uint16_t op =
          static_cast<uint16_t>(reqHdr[6]) | (static_cast<uint16_t>(reqHdr[7]) << 8u);
      const uint32_t vLen = static_cast<uint32_t>(reqHdr[20]) |
                            (static_cast<uint32_t>(reqHdr[21]) << 8u) |
                            (static_cast<uint32_t>(reqHdr[22]) << 16u) |
                            (static_cast<uint32_t>(reqHdr[23]) << 24u);
      const uint32_t tLen = static_cast<uint32_t>(reqHdr[24]) |
                            (static_cast<uint32_t>(reqHdr[25]) << 8u) |
                            (static_cast<uint32_t>(reqHdr[26]) << 16u) |
                            (static_cast<uint32_t>(reqHdr[27]) << 24u);
      std::vector<uint8_t> body(vLen + tLen);
      size_t bg = 0u;
      while (bg < body.size()) {
        const ssize_t n = recv(cfd, body.data() + bg, body.size() - bg, 0);
        if (n <= 0) break;
        bg += static_cast<size_t>(n);
      }

      std::vector<uint8_t> resp;
      uint32_t sr = 24000u;
      uint16_t ch = 1u;
      std::vector<uint8_t> payload;
      if (op == 1u) {
        const std::string vrow = "ipc.kokoro\tKokoro 82M\ten-US\t2\n";
        payload.assign(vrow.begin(), vrow.end());
      } else {
        payload.resize(480u * 2u);
        for (uint32_t i = 0u; i < 480u; ++i) {
          const int16_t s = static_cast<int16_t>(10000.0 * std::sin(0.15 * i));
          payload[i * 2u] = static_cast<uint8_t>(s & 0xFF);
          payload[i * 2u + 1u] = static_cast<uint8_t>((s >> 8) & 0xFF);
        }
      }
      resp.resize(20u + payload.size(), 0u);
      const uint32_t magic = sendBadMagic.load() ? 0x44414221u : 0x53545444u;
      resp[0] = static_cast<uint8_t>(magic & 0xFFu);
      resp[1] = static_cast<uint8_t>((magic >> 8u) & 0xFFu);
      resp[2] = static_cast<uint8_t>((magic >> 16u) & 0xFFu);
      resp[3] = static_cast<uint8_t>((magic >> 24u) & 0xFFu);
      resp[4] = 1u;
      resp[5] = 0u;
      resp[6] = static_cast<uint8_t>(ch & 0xFFu);
      resp[7] = static_cast<uint8_t>((ch >> 8u) & 0xFFu);
      // status = 0 at 8..11
      resp[12] = static_cast<uint8_t>(sr & 0xFFu);
      resp[13] = static_cast<uint8_t>((sr >> 8u) & 0xFFu);
      resp[14] = static_cast<uint8_t>((sr >> 16u) & 0xFFu);
      resp[15] = static_cast<uint8_t>((sr >> 24u) & 0xFFu);
      const uint32_t plen = static_cast<uint32_t>(payload.size());
      resp[16] = static_cast<uint8_t>(plen & 0xFFu);
      resp[17] = static_cast<uint8_t>((plen >> 8u) & 0xFFu);
      resp[18] = static_cast<uint8_t>((plen >> 16u) & 0xFFu);
      resp[19] = static_cast<uint8_t>((plen >> 24u) & 0xFFu);
      if (!payload.empty()) {
        std::memcpy(resp.data() + 20u, payload.data(), payload.size());
      }
      send(cfd, resp.data(), resp.size(), 0);
      close(cfd);
    }
  });

  engine.setIpcSocketPath(sockPath);
  const auto ipcVoices = engine.enumerateVoices(DXCA_TTS_BACKEND_IPC);
  if (!require(ipcVoices.size() == 1u && ipcVoices[0].name == "Kokoro 82M" &&
                   ipcVoices[0].gender == 2u,
               "IPC backend parses DTTS ENUM_VOICES")) {
    close(srvFd);
    srvThread.join();
    unlink(sockPath.c_str());
    return false;
  }

  const TtsSynthResult ipcRes = engine.synthesize(strictReq);
  if (!require(ipcRes.ok && ipcRes.activeBackend == DXCA_TTS_BACKEND_IPC &&
                   !ipcRes.pcmMono.empty() && computeRms(ipcRes.pcmMono) > 0.05,
               "IPC backend synthesizes resampled 22050 Hz PCM over DTTS v1")) {
    close(srvFd);
    srvThread.join();
    unlink(sockPath.c_str());
    return false;
  }

  sendBadMagic.store(true);
  if (!require(!engine.synthesize(strictReq).ok,
               "IPC backend rejects malformed DTTS magic cleanly")) {
    close(srvFd);
    srvThread.join();
    unlink(sockPath.c_str());
    return false;
  }

  close(srvFd);
  srvThread.join();
  unlink(sockPath.c_str());
  return true;
}

}  // namespace

int main() {
  if (!testUtfConversionAndXmlParser()) {
    return 1;
  }
  if (!testSayListAndWavParsing()) {
    return 1;
  }
  if (!testAllTtsBackends()) {
    return 1;
  }
  if (!testIpcBackendAndFallback()) {
    return 1;
  }
  std::printf("[sapi-core-spec] PASS\n");
  return 0;
}
