// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <mmddk.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[midi-winmm-harness] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

double qpcToUs(int64_t ticks, int64_t freq) {
  return (static_cast<double>(ticks) * 1.0e6) / static_cast<double>(freq);
}

double percentileSorted(const std::vector<double>& v, double q) {
  if (v.empty()) {
    return 0.0;
  }
  const size_t idx = std::min<size_t>(
      v.size() - 1u, static_cast<size_t>(std::ceil(static_cast<double>(v.size()) * q)) - 1u);
  return v[idx];
}

void fillChordStereo16(int16_t* dst, uint32_t frames, uint32_t startPhaseFrame, uint32_t sampleRate,
                       double rootHz, double amp) {
  constexpr double kTwoPi = 6.28318530717958647692;
  const double freqs[3] = {rootHz, rootHz * 1.25, rootHz * 1.5};
  for (uint32_t i = 0u; i < frames; ++i) {
    const double t = static_cast<double>(startPhaseFrame + i) / static_cast<double>(sampleRate);
    double sum = 0.0;
    for (int f = 0; f < 3; ++f) {
      sum += std::sin(kTwoPi * freqs[f] * t);
    }
    const double pan = 0.15 * std::sin(kTwoPi * 0.5 * t);
    const int16_t sL = static_cast<int16_t>(std::lround((sum / 3.0) * (1.0 - pan) * amp * 32767.0));
    const int16_t sR = static_cast<int16_t>(std::lround((sum / 3.0) * (1.0 + pan) * amp * 32767.0));
    dst[i * 2u] = sL;
    dst[i * 2u + 1u] = sR;
  }
}

uint32_t packShortMsg(uint8_t status, uint8_t data1, uint8_t data2) {
  return static_cast<uint32_t>(status) | (static_cast<uint32_t>(data1) << 8u) |
         (static_cast<uint32_t>(data2) << 16u);
}

}  // namespace

int main() {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

  char envBuf[16] = {};
  const bool expectDxca =
      (GetEnvironmentVariableA("DXCA_METRICS", envBuf, sizeof(envBuf)) > 0 && envBuf[0] == '1');

  LARGE_INTEGER freqLi{};
  QueryPerformanceFrequency(&freqLi);
  const int64_t qpcFreq = freqLi.QuadPart;

  // 1. Multi-channel MIDI workload (DLSSynth under dxca).
  const UINT numMidiDevs = midiOutGetNumDevs();
  if (!check(numMidiDevs >= 1u, "midiOutGetNumDevs returned 0")) {
    return 1;
  }
  MIDIOUTCAPSW caps{};
  if (!check(midiOutGetDevCapsW(0u, &caps, sizeof(caps)) == MMSYSERR_NOERROR &&
                 caps.szPname[0] != L'\0',
             "midiOutGetDevCapsW failed")) {
    return 1;
  }

  HANDLE hMidiEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!check(hMidiEv != nullptr, "CreateEventW(midi) failed")) {
    return 1;
  }

  HMIDIOUT hMidi = nullptr;
  MMRESULT mmr = midiOutOpen(&hMidi, 0u, reinterpret_cast<DWORD_PTR>(hMidiEv), 0u, CALLBACK_EVENT);
  if (!check(mmr == MMSYSERR_NOERROR && hMidi != nullptr, "midiOutOpen failed")) {
    CloseHandle(hMidiEv);
    return 1;
  }

  const bool isDxca = (GetModuleHandleA("winedxca.dll") != nullptr);
  if (!check(!expectDxca || isDxca, "DXCA_METRICS=1 set but winedxca.dll not loaded")) {
    midiOutClose(hMidi);
    CloseHandle(hMidiEv);
    return 1;
  }

  (void)WaitForSingleObject(hMidiEv, 200u);

  // GM System On SysEx.
  static char gmResetSysEx[] = {
      static_cast<char>(0xF0u), static_cast<char>(0x7Eu), static_cast<char>(0x7Fu),
      static_cast<char>(0x09u), static_cast<char>(0x01u), static_cast<char>(0xF7u),
  };
  MIDIHDR sysExHdr{};
  sysExHdr.lpData = gmResetSysEx;
  sysExHdr.dwBufferLength = sizeof(gmResetSysEx);
  if (!check(midiOutPrepareHeader(hMidi, &sysExHdr, sizeof(sysExHdr)) == MMSYSERR_NOERROR &&
                 midiOutLongMsg(hMidi, &sysExHdr, sizeof(sysExHdr)) == MMSYSERR_NOERROR,
             "midiOutLongMsg(GM System On) failed")) {
    midiOutClose(hMidi);
    CloseHandle(hMidiEv);
    return 1;
  }
  (void)WaitForSingleObject(hMidiEv, 200u);
  if (!check((sysExHdr.dwFlags & MHDR_DONE) != 0u &&
                 midiOutUnprepareHeader(hMidi, &sysExHdr, sizeof(sysExHdr)) == MMSYSERR_NOERROR,
             "midiOutUnprepareHeader(SysEx) failed")) {
    midiOutClose(hMidi);
    CloseHandle(hMidiEv);
    return 1;
  }

  // Test MODM_CACHEPATCHES / MODM_CACHEDRUMPATCHES parity (winmm stubs midiOutCache*,
  // while midiOutMessage / modMessage dispatches directly into mmdevapi.dll).
  PATCHARRAY patchArr{};
  KEYARRAY drumArr{};
  patchArr[0] = 0x0001u;
  drumArr[36] = 0x0001u;
  const MMRESULT cpRes = midiOutCachePatches(hMidi, 0u, patchArr, MIDI_CACHE_ALL);
  const MMRESULT cdRes = midiOutCacheDrumPatches(hMidi, 0u, drumArr, MIDI_CACHE_ALL);
  if (!check(cpRes == MMSYSERR_NOERROR || cpRes == MMSYSERR_NOTSUPPORTED,
             "midiOutCachePatches unexpected error") ||
      !check(cdRes == MMSYSERR_NOERROR || cdRes == MMSYSERR_NOTSUPPORTED,
             "midiOutCacheDrumPatches unexpected error")) {
    midiOutClose(hMidi);
    CloseHandle(hMidiEv);
    return 1;
  }
  const DWORD cpMsg = midiOutMessage(hMidi, MODM_CACHEPATCHES,
                                     reinterpret_cast<DWORD_PTR>(patchArr), MIDI_CACHE_ALL);
  const DWORD cdMsg = midiOutMessage(hMidi, MODM_CACHEDRUMPATCHES,
                                     reinterpret_cast<DWORD_PTR>(drumArr), MIDI_CACHE_ALL);
  if (isDxca) {
    if (!check(cpMsg == MMSYSERR_NOERROR && cdMsg == MMSYSERR_NOERROR,
               "midiOutMessage(MODM_CACHE*) failed under dxca")) {
      midiOutClose(hMidi);
      CloseHandle(hMidiEv);
      return 1;
    }
  } else if (cpMsg != MMSYSERR_NOERROR || cdMsg != MMSYSERR_NOERROR) {
    std::printf("[skip-baseline] MODM_CACHEPATCHES=%lu MODM_CACHEDRUMPATCHES=%lu\n",
                static_cast<unsigned long>(cpMsg), static_cast<unsigned long>(cdMsg));
  }

  DWORD midiVol = 0u;
  if (!check(midiOutSetVolume(hMidi, 0xB000B000u) == MMSYSERR_NOERROR &&
                 midiOutGetVolume(hMidi, &midiVol) == MMSYSERR_NOERROR,
             "midiOutSetVolume/GetVolume failed")) {
    midiOutClose(hMidi);
    CloseHandle(hMidiEv);
    return 1;
  }

  // Program changes: Ch0 Piano (0), Ch1 Bass (33), Ch2 Strings (48).
  if (!check(midiOutShortMsg(hMidi, packShortMsg(0xC0u, 0u, 0u)) == MMSYSERR_NOERROR &&
                 midiOutShortMsg(hMidi, packShortMsg(0xC1u, 33u, 0u)) == MMSYSERR_NOERROR &&
                 midiOutShortMsg(hMidi, packShortMsg(0xC2u, 48u, 0u)) == MMSYSERR_NOERROR,
             "midiOutShortMsg(Program Change) failed")) {
    midiOutClose(hMidi);
    CloseHandle(hMidiEv);
    return 1;
  }

  // 2.0-second sequenced multi-channel GM workload (80 ticks x 25 ms).
  static constexpr uint8_t kMelody[8] = {60u, 64u, 67u, 72u, 71u, 67u, 64u, 62u};
  static constexpr uint8_t kBass[4] = {36u, 43u, 41u, 38u};
  std::vector<double> midiTickUs;
  midiTickUs.reserve(80u);

  (void)midiOutShortMsg(hMidi, packShortMsg(0xB0u, 64u, 96u));  // Sustain pedal on
  for (uint32_t step = 0u; step < 80u; ++step) {
    LARGE_INTEGER t0{};
    QueryPerformanceCounter(&t0);

    const uint8_t mNote = kMelody[step % 8u];
    const uint8_t prevM = kMelody[(step + 7u) % 8u];
    if (step > 0u) {
      (void)midiOutShortMsg(hMidi, packShortMsg(0x80u, prevM, 0u));
    }
    if (!check(midiOutShortMsg(hMidi, packShortMsg(0x90u, mNote, 96u)) == MMSYSERR_NOERROR,
               "midiOutShortMsg(NoteOn Ch0) failed")) {
      midiOutClose(hMidi);
      CloseHandle(hMidiEv);
      return 1;
    }

    if ((step % 4u) == 0u) {
      const uint32_t bIdx = (step / 4u) % 4u;
      const uint32_t prevB = (bIdx + 3u) % 4u;
      if (step > 0u) {
        (void)midiOutShortMsg(hMidi, packShortMsg(0x81u, kBass[prevB], 0u));
        (void)midiOutShortMsg(hMidi,
                              packShortMsg(0x82u, static_cast<uint8_t>(kBass[prevB] + 12u), 0u));
      }
      (void)midiOutShortMsg(hMidi, packShortMsg(0x91u, kBass[bIdx], 88u));
      (void)midiOutShortMsg(hMidi,
                            packShortMsg(0x92u, static_cast<uint8_t>(kBass[bIdx] + 12u), 64u));
    }

    // Ch10 percussion pattern.
    if ((step % 4u) == 0u) {
      (void)midiOutShortMsg(hMidi, packShortMsg(0x99u, 36u, 110u));  // Kick
    } else if ((step % 4u) == 2u) {
      (void)midiOutShortMsg(hMidi, packShortMsg(0x99u, 38u, 100u));  // Snare
    }
    (void)midiOutShortMsg(hMidi, packShortMsg(0x99u, 42u, 72u));  // Hi-hat

    // Gentle pitch-bend modulation on Ch0.
    const int bend = 8192 + static_cast<int>(512.0 * std::sin(static_cast<double>(step) * 0.25));
    (void)midiOutShortMsg(hMidi, packShortMsg(0xE0u, static_cast<uint8_t>(bend & 0x7Fu),
                                              static_cast<uint8_t>((bend >> 7u) & 0x7Fu)));

    LARGE_INTEGER t1{};
    QueryPerformanceCounter(&t1);
    midiTickUs.push_back(qpcToUs(t1.QuadPart - t0.QuadPart, qpcFreq));
    Sleep(25u);
  }
  (void)midiOutShortMsg(hMidi, packShortMsg(0xB0u, 64u, 0u));
  (void)midiOutReset(hMidi);
  (void)midiOutClose(hMidi);
  CloseHandle(hMidiEv);

  // 1b. CoreMIDI Out loopback test (MOD_MIDIPORT destination created by host or macOS device).
  {
    char expectExtBuf[16]{};
    const bool expectCoreMidiOut =
        (GetEnvironmentVariableA("DXCA_EXPECT_COREMIDI_OUT", expectExtBuf, sizeof(expectExtBuf)) >
             0 &&
         expectExtBuf[0] == '1');
    const UINT latestDevs = midiOutGetNumDevs();
    UINT extId = UINT_MAX;
    MIDIOUTCAPSW extCaps{};
    for (UINT id = 1u; id < latestDevs; ++id) {
      MIDIOUTCAPSW c{};
      if (midiOutGetDevCapsW(id, &c, sizeof(c)) == MMSYSERR_NOERROR &&
          c.wTechnology == MOD_MIDIPORT) {
        if (std::wcsstr(c.szPname, L"dxca Virtual MT-32 Loopback") != nullptr) {
          extId = id;
          extCaps = c;
          break;
        }
        if (extId == UINT_MAX) {
          extId = id;
          extCaps = c;
        }
      }
    }
    if (extId != UINT_MAX) {
      HANDLE hExtEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
      HMIDIOUT hExt = nullptr;
      if (!check(hExtEv != nullptr &&
                     midiOutOpen(&hExt, extId, reinterpret_cast<DWORD_PTR>(hExtEv), 0u,
                                 CALLBACK_EVENT) == MMSYSERR_NOERROR &&
                     hExt != nullptr,
                 "midiOutOpen(CoreMIDI MOD_MIDIPORT) failed")) {
        if (hExtEv) CloseHandle(hExtEv);
        return 1;
      }
      if (isDxca) {
        DWORD extVol = 0u;
        if (!check(midiOutSetVolume(hExt, 0x80008000u) == MMSYSERR_NOTSUPPORTED &&
                       midiOutGetVolume(hExt, &extVol) == MMSYSERR_NOTSUPPORTED,
                   "CoreMIDI MOD_MIDIPORT volume should return MMSYSERR_NOTSUPPORTED")) {
          midiOutClose(hExt);
          CloseHandle(hExtEv);
          return 1;
        }
      }
      if (!check(midiOutShortMsg(hExt, packShortMsg(0x90u, 60u, 100u)) == MMSYSERR_NOERROR &&
                     midiOutShortMsg(hExt, packShortMsg(0xC1u, 24u, 0u)) == MMSYSERR_NOERROR &&
                     midiOutShortMsg(hExt, packShortMsg(0x80u, 60u, 0u)) == MMSYSERR_NOERROR,
                 "CoreMIDI MOD_MIDIPORT short messages failed")) {
        midiOutClose(hExt);
        CloseHandle(hExtEv);
        return 1;
      }
      static char mt32SysEx[] = {
          static_cast<char>(0xF0u),
          static_cast<char>(0x41u),
          static_cast<char>(0x10u),
          static_cast<char>(0x16u),
          static_cast<char>(0x12u),
          static_cast<char>(0x20u),
          static_cast<char>(0x00u),
          static_cast<char>(0x00u),
          'H',
          'e',
          'l',
          'l',
          'o',
          ' ',
          'M',
          'T',
          '3',
          '2',
          '9',
          static_cast<char>(0xF7u),
      };
      MIDIHDR extHdr{};
      extHdr.lpData = mt32SysEx;
      extHdr.dwBufferLength = sizeof(mt32SysEx);
      if (!check(midiOutPrepareHeader(hExt, &extHdr, sizeof(extHdr)) == MMSYSERR_NOERROR &&
                     midiOutLongMsg(hExt, &extHdr, sizeof(extHdr)) == MMSYSERR_NOERROR,
                 "CoreMIDI MOD_MIDIPORT MT-32 SysEx failed")) {
        midiOutClose(hExt);
        CloseHandle(hExtEv);
        return 1;
      }
      (void)WaitForSingleObject(hExtEv, 200u);
      if (!check((extHdr.dwFlags & MHDR_DONE) != 0u &&
                     midiOutUnprepareHeader(hExt, &extHdr, sizeof(extHdr)) == MMSYSERR_NOERROR,
                 "CoreMIDI MOD_MIDIPORT SysEx MHDR_DONE/Unprepare failed")) {
        midiOutClose(hExt);
        CloseHandle(hExtEv);
        return 1;
      }
      (void)midiOutReset(hExt);
      Sleep(50u);
      (void)midiOutClose(hExt);
      CloseHandle(hExtEv);
      std::printf("[midi-winmm-harness] CoreMIDI Out OK dev=%u name=%ls\n", extId, extCaps.szPname);
    } else if (!check(!expectCoreMidiOut,
                      "DXCA_EXPECT_COREMIDI_OUT=1 but no MOD_MIDIPORT destination found")) {
      return 1;
    } else {
      std::printf("[midi-winmm-harness] CoreMIDI Out skipped (no MOD_MIDIPORT devices)\n");
    }
  }

  // Test midiStream* lifecycle when supported by driver/winmm.
  {
    HMIDISTRM hStrm = nullptr;
    UINT strmDev = 0u;
    const MMRESULT strmOpen = midiStreamOpen(&hStrm, &strmDev, 1u, 0u, 0u, CALLBACK_NULL);
    if (strmOpen == MMSYSERR_NOERROR && hStrm != nullptr) {
      MIDIPROPTIMEDIV td{sizeof(MIDIPROPTIMEDIV), 24u};
      MIDIPROPTEMPO tp{sizeof(MIDIPROPTEMPO), 500000u};
      (void)midiStreamProperty(hStrm, reinterpret_cast<LPBYTE>(&td),
                               MIDIPROP_SET | MIDIPROP_TIMEDIV);
      (void)midiStreamProperty(hStrm, reinterpret_cast<LPBYTE>(&tp), MIDIPROP_SET | MIDIPROP_TEMPO);

      struct SimpleMidiEvent {
        DWORD dwDeltaTime;
        DWORD dwStreamID;
        DWORD dwEvent;
      };
      SimpleMidiEvent events[3] = {
          {0u, 0u, (static_cast<DWORD>(MEVT_SHORTMSG) << 24u) | packShortMsg(0x90u, 60u, 90u)},
          {12u, 0u, (static_cast<DWORD>(MEVT_NOP) << 24u)},
          {0u, 0u, (static_cast<DWORD>(MEVT_SHORTMSG) << 24u) | packShortMsg(0x80u, 60u, 0u)},
      };
      MIDIHDR sh{};
      sh.lpData = reinterpret_cast<LPSTR>(events);
      sh.dwBufferLength = sizeof(events);
      sh.dwBytesRecorded = sizeof(events);
      if (midiOutPrepareHeader(reinterpret_cast<HMIDIOUT>(hStrm), &sh, sizeof(sh)) ==
          MMSYSERR_NOERROR) {
        (void)midiStreamOut(hStrm, &sh, sizeof(sh));
        (void)midiStreamRestart(hStrm);
        Sleep(160u);
        (void)midiStreamStop(hStrm);
        (void)midiOutUnprepareHeader(reinterpret_cast<HMIDIOUT>(hStrm), &sh, sizeof(sh));
      }
      (void)midiStreamClose(hStrm);
      std::printf("[midi-winmm-harness] midiStream lifecycle OK\n");
    } else {
      std::printf("[midi-winmm-harness] midiStreamOpen skipped (mmr=%u)\n", strmOpen);
    }
  }

  // 2. WinMM waveOut 4-buffer streaming workload (~2.4 seconds @ 48kHz stereo).
  constexpr uint32_t kRate = 48000u;
  constexpr uint32_t kChunkFrames = 960u;  // 20 ms
  constexpr uint32_t kRingBufs = 4u;
  constexpr uint32_t kTotalBuffers = 120u;  // 2.4 s

  WAVEFORMATEX wfx{};
  wfx.wFormatTag = WAVE_FORMAT_PCM;
  wfx.nChannels = 2u;
  wfx.nSamplesPerSec = kRate;
  wfx.wBitsPerSample = 16u;
  wfx.nBlockAlign = 4u;
  wfx.nAvgBytesPerSec = kRate * 4u;

  HANDLE hWaveEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!check(hWaveEv != nullptr, "CreateEventW(waveOut) failed")) {
    return 1;
  }
  HWAVEOUT hWo = nullptr;
  if (!check(waveOutOpen(&hWo, WAVE_MAPPER, &wfx, reinterpret_cast<DWORD_PTR>(hWaveEv), 0u,
                         CALLBACK_EVENT) == MMSYSERR_NOERROR &&
                 hWo != nullptr,
             "waveOutOpen failed")) {
    CloseHandle(hWaveEv);
    return 1;
  }

  (void)waveOutSetVolume(hWo, 0xC000C000u);

  std::vector<std::vector<int16_t>> pcmRing(kRingBufs, std::vector<int16_t>(kChunkFrames * 2u, 0));
  WAVEHDR hdrs[kRingBufs]{};
  uint32_t phaseFrame = 0u;
  static constexpr double kRoots[4] = {261.6256, 293.6648, 329.6276, 391.9954};

  for (uint32_t i = 0u; i < kRingBufs; ++i) {
    fillChordStereo16(pcmRing[i].data(), kChunkFrames, phaseFrame, kRate, kRoots[0], 0.25);
    phaseFrame += kChunkFrames;
    hdrs[i].lpData = reinterpret_cast<LPSTR>(pcmRing[i].data());
    hdrs[i].dwBufferLength = static_cast<DWORD>(pcmRing[i].size() * sizeof(int16_t));
    if (!check(waveOutPrepareHeader(hWo, &hdrs[i], sizeof(WAVEHDR)) == MMSYSERR_NOERROR &&
                   waveOutWrite(hWo, &hdrs[i], sizeof(WAVEHDR)) == MMSYSERR_NOERROR,
               "waveOut initial prime failed")) {
      waveOutReset(hWo);
      waveOutClose(hWo);
      CloseHandle(hWaveEv);
      return 1;
    }
  }

  std::vector<double> waveTickUs;
  waveTickUs.reserve(kTotalBuffers);
  uint32_t submitted = kRingBufs;
  uint32_t completed = 0u;
  uint32_t lastSamples = 0u;
  bool midPauseTested = false;

  while (completed < kTotalBuffers) {
    const DWORD w = WaitForSingleObject(hWaveEv, 500u);
    if (!check(w == WAIT_OBJECT_0, "waveOut buffer completion timed out")) {
      waveOutReset(hWo);
      waveOutClose(hWo);
      CloseHandle(hWaveEv);
      return 1;
    }
    for (uint32_t i = 0u; i < kRingBufs; ++i) {
      if ((hdrs[i].dwFlags & WHDR_DONE) == 0u) {
        continue;
      }
      ++completed;
      if (submitted < kTotalBuffers) {
        LARGE_INTEGER t0{};
        QueryPerformanceCounter(&t0);

        const double root = kRoots[(submitted / 30u) % 4u];
        fillChordStereo16(pcmRing[i].data(), kChunkFrames, phaseFrame, kRate, root, 0.25);
        phaseFrame += kChunkFrames;
        if (!check(waveOutWrite(hWo, &hdrs[i], sizeof(WAVEHDR)) == MMSYSERR_NOERROR,
                   "waveOutWrite refill failed")) {
          waveOutReset(hWo);
          waveOutClose(hWo);
          CloseHandle(hWaveEv);
          return 1;
        }
        ++submitted;

        LARGE_INTEGER t1{};
        QueryPerformanceCounter(&t1);
        waveTickUs.push_back(qpcToUs(t1.QuadPart - t0.QuadPart, qpcFreq));
      }
    }

    MMTIME mmt{};
    mmt.wType = TIME_SAMPLES;
    if (!check(waveOutGetPosition(hWo, &mmt, sizeof(mmt)) == MMSYSERR_NOERROR &&
                   mmt.u.sample >= lastSamples,
               "waveOutGetPosition regressed")) {
      waveOutReset(hWo);
      waveOutClose(hWo);
      CloseHandle(hWaveEv);
      return 1;
    }
    lastSamples = mmt.u.sample;

    if (!midPauseTested && completed >= kTotalBuffers / 2u) {
      midPauseTested = true;
      if (!check(waveOutPause(hWo) == MMSYSERR_NOERROR, "waveOutPause failed")) {
        return 1;
      }
      Sleep(20u);
      if (!check(waveOutRestart(hWo) == MMSYSERR_NOERROR, "waveOutRestart failed")) {
        return 1;
      }
    }
  }

  if (!check(lastSamples >= kRate, "waveOutGetPosition advanced less than 1s across 2.4s stream")) {
    waveOutReset(hWo);
    waveOutClose(hWo);
    CloseHandle(hWaveEv);
    return 1;
  }

  (void)waveOutReset(hWo);
  for (uint32_t i = 0u; i < kRingBufs; ++i) {
    (void)waveOutUnprepareHeader(hWo, &hdrs[i], sizeof(WAVEHDR));
  }
  (void)waveOutClose(hWo);
  CloseHandle(hWaveEv);

  std::sort(midiTickUs.begin(), midiTickUs.end());
  std::sort(waveTickUs.begin(), waveTickUs.end());

  std::printf(
      "[midi-winmm-harness] PASS dxca=%d midi_p50=%.1fus midi_p99=%.1fus "
      "wave_bufs=%u wave_pos=%lu wave_p50=%.1fus wave_p99=%.1fus wave_max=%.1fus\n",
      isDxca ? 1 : 0, percentileSorted(midiTickUs, 0.50), percentileSorted(midiTickUs, 0.99),
      static_cast<unsigned>(completed), static_cast<unsigned long>(lastSamples),
      percentileSorted(waveTickUs, 0.50), percentileSorted(waveTickUs, 0.99),
      waveTickUs.empty() ? 0.0 : waveTickUs.back());
  return 0;
}
