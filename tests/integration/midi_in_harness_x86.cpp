// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

#include "dxca/audio_c.h"
#include "winedxca_pe.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[midi-in-harness] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

struct CaptureTracker {
  CRITICAL_SECTION cs{};
  std::atomic<uint32_t> openCount{0u};
  std::atomic<uint32_t> closeCount{0u};
  std::atomic<uint32_t> shortCount{0u};
  std::atomic<uint32_t> longCount{0u};
  std::vector<uint32_t> shortMsgs{};
  std::vector<uint32_t> timestamps{};
  std::vector<std::vector<uint8_t>> sysExPayloads{};
};

void CALLBACK midiInCallback(HMIDIIN,
                             UINT wMsg,
                             DWORD_PTR dwInstance,
                             DWORD_PTR dwParam1,
                             DWORD_PTR dwParam2) {
  auto* tr = reinterpret_cast<CaptureTracker*>(dwInstance);
  if (!tr) {
    return;
  }
  if (wMsg == MIM_OPEN) {
    tr->openCount.fetch_add(1u, std::memory_order_acq_rel);
  } else if (wMsg == MIM_CLOSE) {
    tr->closeCount.fetch_add(1u, std::memory_order_acq_rel);
  } else if (wMsg == MIM_DATA) {
    EnterCriticalSection(&tr->cs);
    tr->shortMsgs.push_back(static_cast<uint32_t>(dwParam1));
    tr->timestamps.push_back(static_cast<uint32_t>(dwParam2));
    LeaveCriticalSection(&tr->cs);
    tr->shortCount.fetch_add(1u, std::memory_order_acq_rel);
  } else if (wMsg == MIM_LONGDATA) {
    auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
    if (hdr && hdr->dwBytesRecorded > 0u && hdr->lpData) {
      const auto* ptr = reinterpret_cast<const uint8_t*>(hdr->lpData);
      EnterCriticalSection(&tr->cs);
      tr->sysExPayloads.emplace_back(ptr, ptr + hdr->dwBytesRecorded);
      LeaveCriticalSection(&tr->cs);
      tr->longCount.fetch_add(1u, std::memory_order_acq_rel);
    }
  }
}

}  // namespace

int main() {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

  const UINT numDevs = midiInGetNumDevs();
  if (!check(numDevs >= 1u, "midiInGetNumDevs returned 0")) {
    return 1;
  }

  MIDIINCAPSW caps{};
  if (!check(midiInGetDevCapsW(0u, &caps, sizeof(caps)) == MMSYSERR_NOERROR &&
                 caps.szPname[0] != L'\0',
             "midiInGetDevCapsW failed")) {
    return 1;
  }

  CaptureTracker tracker{};
  InitializeCriticalSection(&tracker.cs);

  HMIDIIN hIn = nullptr;
  const MMRESULT openRes = midiInOpen(
      &hIn, 0u, reinterpret_cast<DWORD_PTR>(&midiInCallback),
      reinterpret_cast<DWORD_PTR>(&tracker), CALLBACK_FUNCTION);
  if (!check(openRes == MMSYSERR_NOERROR && hIn != nullptr, "midiInOpen failed")) {
    DeleteCriticalSection(&tracker.cs);
    return 1;
  }
  if (!check(GetModuleHandleA("winedxca.dll") != nullptr,
             "winedxca.dll not loaded after midiInOpen")) {
    midiInClose(hIn);
    DeleteCriticalSection(&tracker.cs);
    return 1;
  }

  uint8_t buf0[64]{};
  uint8_t buf1[64]{};
  MIDIHDR hdr0{};
  MIDIHDR hdr1{};
  hdr0.lpData = reinterpret_cast<LPSTR>(buf0);
  hdr0.dwBufferLength = sizeof(buf0);
  hdr1.lpData = reinterpret_cast<LPSTR>(buf1);
  hdr1.dwBufferLength = sizeof(buf1);

  if (!check(midiInPrepareHeader(hIn, &hdr0, sizeof(hdr0)) == MMSYSERR_NOERROR &&
                 midiInPrepareHeader(hIn, &hdr1, sizeof(hdr1)) == MMSYSERR_NOERROR &&
                 midiInAddBuffer(hIn, &hdr0, sizeof(hdr0)) == MMSYSERR_NOERROR &&
                 midiInAddBuffer(hIn, &hdr1, sizeof(hdr1)) == MMSYSERR_NOERROR,
             "midiInPrepareHeader / AddBuffer failed")) {
    midiInReset(hIn);
    midiInClose(hIn);
    DeleteCriticalSection(&tracker.cs);
    return 1;
  }

  if (!check(midiInStart(hIn) == MMSYSERR_NOERROR, "midiInStart failed")) {
    return 1;
  }

  // Inject 16 short MIDI messages + 2 SysEx payloads through the Unix CoreMIDI input queue.
  for (uint32_t i = 0u; i < 16u; ++i) {
    const uint32_t msg = 0x00403C90u + (i << 8u);
    if (!check(winedxca_midi_command(DXCA_MIDI_ACT_IN_INJECT, msg, nullptr, 0u, nullptr) != 0,
               "inject short MIDI event failed")) {
      return 1;
    }
  }
  static const uint8_t kSysEx0[5] = {0xF0u, 0x7Du, 0x01u, 0x02u, 0xF7u};
  static const uint8_t kSysEx1[6] = {0xF0u, 0x7Eu, 0x7Fu, 0x09u, 0x01u, 0xF7u};
  if (!check(winedxca_midi_command(DXCA_MIDI_ACT_IN_INJECT, 0u, kSysEx0, sizeof(kSysEx0), nullptr) != 0 &&
                 winedxca_midi_command(DXCA_MIDI_ACT_IN_INJECT, 0u, kSysEx1, sizeof(kSysEx1), nullptr) != 0,
             "inject SysEx MIDI event failed")) {
    return 1;
  }

  for (int spin = 0; spin < 100; ++spin) {
    if (tracker.shortCount.load(std::memory_order_acquire) >= 16u &&
        tracker.longCount.load(std::memory_order_acquire) >= 2u) {
      break;
    }
    Sleep(15u);
  }

  if (!check(tracker.openCount.load() >= 1u, "MIM_OPEN not received") ||
      !check(tracker.shortCount.load() == 16u, "expected 16 MIM_DATA callbacks") ||
      !check(tracker.longCount.load() == 2u, "expected 2 MIM_LONGDATA callbacks")) {
    return 1;
  }

  EnterCriticalSection(&tracker.cs);
  for (uint32_t i = 0u; i < 16u; ++i) {
    if (!check(tracker.shortMsgs[i] == (0x00403C90u + (i << 8u)), "MIM_DATA payload mismatch")) {
      LeaveCriticalSection(&tracker.cs);
      return 1;
    }
    if (i > 0u && !check(tracker.timestamps[i] >= tracker.timestamps[i - 1u],
                         "MIM_DATA timestamp regression")) {
      LeaveCriticalSection(&tracker.cs);
      return 1;
    }
  }
  if (!check(tracker.sysExPayloads[0].size() == sizeof(kSysEx0) &&
                 std::memcmp(tracker.sysExPayloads[0].data(), kSysEx0, sizeof(kSysEx0)) == 0 &&
                 tracker.sysExPayloads[1].size() == sizeof(kSysEx1) &&
                 std::memcmp(tracker.sysExPayloads[1].data(), kSysEx1, sizeof(kSysEx1)) == 0,
             "MIM_LONGDATA SysEx payload mismatch")) {
    LeaveCriticalSection(&tracker.cs);
    return 1;
  }
  LeaveCriticalSection(&tracker.cs);

  if (!check(midiInStop(hIn) == MMSYSERR_NOERROR &&
                 midiInReset(hIn) == MMSYSERR_NOERROR &&
                 midiInUnprepareHeader(hIn, &hdr0, sizeof(hdr0)) == MMSYSERR_NOERROR &&
                 midiInUnprepareHeader(hIn, &hdr1, sizeof(hdr1)) == MMSYSERR_NOERROR &&
                 midiInClose(hIn) == MMSYSERR_NOERROR,
             "midiInStop/Reset/Unprepare/Close failed")) {
    return 1;
  }

  if (!check(tracker.closeCount.load() >= 1u, "MIM_CLOSE not received")) {
    DeleteCriticalSection(&tracker.cs);
    return 1;
  }

  DeleteCriticalSection(&tracker.cs);
  std::printf("[midi-in-harness] PASS devs=%u name=%ls short=16 sysex=2\n", numDevs, caps.szPname);
  return 0;
}
