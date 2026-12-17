#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>

#include <cstdint>
#include <cstdio>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[midi-probe] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

}  // namespace

int main() {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

  const UINT numDevs = midiOutGetNumDevs();
  if (!check(numDevs >= 1u, "midiOutGetNumDevs returned 0")) {
    return 1;
  }

  MIDIOUTCAPSW caps{};
  if (!check(midiOutGetDevCapsW(0u, &caps, sizeof(caps)) == MMSYSERR_NOERROR &&
                 caps.szPname[0] != L'\0',
             "midiOutGetDevCapsW failed")) {
    return 1;
  }

  HANDLE hEv = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  if (!check(hEv != nullptr, "CreateEventW failed")) {
    return 1;
  }

  HMIDIOUT hMidi = nullptr;
  MMRESULT mmr = midiOutOpen(&hMidi, 0u, reinterpret_cast<DWORD_PTR>(hEv), 0u, CALLBACK_EVENT);
  if (!check(mmr == MMSYSERR_NOERROR && hMidi != nullptr, "midiOutOpen failed")) {
    CloseHandle(hEv);
    return 1;
  }

  (void)WaitForSingleObject(hEv, 200u);

  DWORD vol = 0u;
  if (!check(midiOutSetVolume(hMidi, 0xA000A000u) == MMSYSERR_NOERROR &&
                 midiOutGetVolume(hMidi, &vol) == MMSYSERR_NOERROR && vol == 0xA000A000u,
             "midiOutSetVolume/GetVolume failed")) {
    midiOutClose(hMidi);
    CloseHandle(hEv);
    return 1;
  }

  if (!check(midiOutShortMsg(hMidi, 0x000000C0u) == MMSYSERR_NOERROR &&
                 midiOutShortMsg(hMidi, 0x007F3C90u) == MMSYSERR_NOERROR &&
                 midiOutShortMsg(hMidi, 0x004000E0u) == MMSYSERR_NOERROR &&
                 midiOutShortMsg(hMidi, 0x00003C80u) == MMSYSERR_NOERROR,
             "midiOutShortMsg failed")) {
    midiOutClose(hMidi);
    CloseHandle(hEv);
    return 1;
  }

  static char sysExBytes[] = {
      static_cast<char>(0xF0u),
      static_cast<char>(0x7Eu),
      static_cast<char>(0x7Fu),
      static_cast<char>(0x09u),
      static_cast<char>(0x01u),
      static_cast<char>(0xF7u),
  };
  MIDIHDR hdr{};
  hdr.lpData = sysExBytes;
  hdr.dwBufferLength = sizeof(sysExBytes);
  if (!check(midiOutPrepareHeader(hMidi, &hdr, sizeof(hdr)) == MMSYSERR_NOERROR &&
                 midiOutLongMsg(hMidi, &hdr, sizeof(hdr)) == MMSYSERR_NOERROR,
             "midiOutPrepareHeader/LongMsg failed")) {
    midiOutClose(hMidi);
    CloseHandle(hEv);
    return 1;
  }
  (void)WaitForSingleObject(hEv, 200u);
  if (!check((hdr.dwFlags & MHDR_DONE) != 0u &&
                 midiOutUnprepareHeader(hMidi, &hdr, sizeof(hdr)) == MMSYSERR_NOERROR,
             "midiOutLongMsg MHDR_DONE / Unprepare failed")) {
    midiOutClose(hMidi);
    CloseHandle(hEv);
    return 1;
  }

  if (!check(midiOutReset(hMidi) == MMSYSERR_NOERROR &&
                 midiOutClose(hMidi) == MMSYSERR_NOERROR,
             "midiOutReset/Close failed")) {
    CloseHandle(hEv);
    return 1;
  }

  CloseHandle(hEv);
  std::printf("[midi-probe] PASS (devs=%u, name=%ls, vol=0x%08lx)\n",
              numDevs, caps.szPname, static_cast<unsigned long>(vol));
  return 0;
}
