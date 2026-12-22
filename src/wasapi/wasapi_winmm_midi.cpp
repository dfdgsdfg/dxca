// Layer 1: WinMM MIDI and aux driver entry points hosted by mmdevapi.dll.
#include "wasapi_state.hpp"

using namespace dxca::wasapi::detail;

extern "C" {

DWORD WINAPI auxMessage(UINT, UINT uMsg, DWORD_PTR, DWORD_PTR, DWORD_PTR) {
  return (uMsg == AUXDM_GETNUMDEVS) ? 0u : MMSYSERR_NOTSUPPORTED;
}

struct MidiOpenState {
  HMIDI hMidi = nullptr;
  DWORD_PTR callback = 0u;
  DWORD_PTR instance = 0u;
  DWORD flags = 0u;
  bool isCoreMidiOut = false;
  uint32_t coreMidiSlot = 0u;
};

void invokeMidiCallback(const MidiOpenState* state, UINT msg, DWORD_PTR param1,
                        DWORD_PTR param2) noexcept {
  if (!state || state->callback == 0u) {
    return;
  }
  const DWORD type = state->flags & CALLBACK_TYPEMASK;
  if (type == CALLBACK_FUNCTION) {
    using MidiCb = void(CALLBACK*)(HMIDI, UINT, DWORD_PTR, DWORD_PTR, DWORD_PTR);
    auto fn = reinterpret_cast<MidiCb>(state->callback);
    fn(state->hMidi, msg, state->instance, param1, param2);
  } else if (type == CALLBACK_EVENT) {
    SetEvent(reinterpret_cast<HANDLE>(state->callback));
  } else if (type == CALLBACK_WINDOW) {
    PostMessageW(reinterpret_cast<HWND>(state->callback), msg,
                 reinterpret_cast<WPARAM>(state->hMidi), static_cast<LPARAM>(param1));
  } else if (type == CALLBACK_THREAD) {
    PostThreadMessageW(static_cast<DWORD>(state->callback), msg,
                       reinterpret_cast<WPARAM>(state->hMidi), static_cast<LPARAM>(param1));
  }
}

struct MidiInOpenState {
  MidiOpenState cb{};
  CRITICAL_SECTION cs{};
  std::vector<MIDIHDR*> buffers{};
  std::atomic<bool> started{false};
  std::atomic<bool> stopThread{false};
  std::atomic<bool> deferredDelete{false};
  HANDLE pollThread = nullptr;
};

DWORD WINAPI midiInPollThreadProc(LPVOID param) {
  auto* st = static_cast<MidiInOpenState*>(param);
  if (!st) {
    return 0u;
  }
  while (!st->stopThread.load(std::memory_order_acquire)) {
    if (!st->started.load(std::memory_order_acquire)) {
      Sleep(4u);
      continue;
    }
    bool drainedAny = false;
    for (;;) {
      DxcaMidiInEvent ev{};
      uint32_t hasEv = 0u;
      if (!winedxca_midi_command(DXCA_MIDI_ACT_IN_POLL, 0u, &ev, sizeof(ev), &hasEv) ||
          hasEv == 0u) {
        break;
      }
      drainedAny = true;
      if (st->stopThread.load(std::memory_order_acquire) ||
          !st->started.load(std::memory_order_acquire)) {
        break;
      }
      if (!ev.isSysEx) {
        invokeMidiCallback(&st->cb, MIM_DATA, static_cast<DWORD_PTR>(ev.shortMsg),
                           static_cast<DWORD_PTR>(ev.timestampMs));
      } else {
        MIDIHDR* hdr = nullptr;
        EnterCriticalSection(&st->cs);
        if (!st->buffers.empty()) {
          hdr = st->buffers.front();
          st->buffers.erase(st->buffers.begin());
        }
        if (hdr && hdr->lpData && hdr->dwBufferLength > 0u) {
          const uint32_t copyLen =
              std::min<uint32_t>(ev.dataBytes, static_cast<uint32_t>(hdr->dwBufferLength));
          std::memcpy(hdr->lpData, ev.data, copyLen);
          hdr->dwBytesRecorded = copyLen;
          hdr->dwFlags &= ~static_cast<DWORD>(MHDR_INQUEUE);
          hdr->dwFlags |= MHDR_DONE;
        }
        LeaveCriticalSection(&st->cs);
        if (hdr) {
          invokeMidiCallback(&st->cb, MIM_LONGDATA, reinterpret_cast<DWORD_PTR>(hdr),
                             static_cast<DWORD_PTR>(ev.timestampMs));
        }
      }
    }
    if (!drainedAny) {
      Sleep(2u);
    }
  }
  if (st->deferredDelete.load(std::memory_order_acquire)) {
    DeleteCriticalSection(&st->cs);
    delete st;
  }
  return 0u;
}

DWORD WINAPI midMessage(UINT uDeviceID, UINT uMsg, DWORD_PTR dwUser, DWORD_PTR dwParam1,
                        DWORD_PTR dwParam2) {
  if (uMsg == MIDM_INIT || uMsg == MIDM_INIT_EX || uMsg == DRVM_EXIT || uMsg == DRVM_ENABLE ||
      uMsg == DRVM_DISABLE) {
    return MMSYSERR_NOERROR;
  }
  if (uMsg == MIDM_GETNUMDEVS) {
    uint32_t count = 1u;
    if (winedxca_midi_command(DXCA_MIDI_ACT_IN_GET_NUM_DEVS, 0u, nullptr, 0u, &count)) {
      return count;
    }
    return 1u;
  }

  switch (uMsg) {
    case MIDM_GETDEVCAPS: {
      if (!dwParam1) {
        return MMSYSERR_INVALPARAM;
      }
      uint32_t count = 1u;
      (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_GET_NUM_DEVS, 0u, nullptr, 0u, &count);
      if (uDeviceID >= count) {
        return MMSYSERR_BADDEVICEID;
      }
      char nameUtf8[128] = "dxca CoreMIDI In";
      (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_GET_NAME, uDeviceID, nameUtf8, sizeof(nameUtf8),
                                  nullptr);
      const auto plan = dxca::generated::frontend_math::selectWinmmCapsWrite(
          static_cast<uint32_t>(std::min<DWORD_PTR>(dwParam2, UINT32_MAX)),
          static_cast<uint32_t>(sizeof(MIDIINCAPSA)), static_cast<uint32_t>(sizeof(MIDIINCAPSW)));
      if (plan.mode == 2u) {
        auto* caps = reinterpret_cast<MIDIINCAPSW*>(dwParam1);
        std::memset(caps, 0, static_cast<size_t>(plan.writeBytes));
        caps->wMid = 0xFFFFu;
        caps->wPid = 0xFFFFu;
        caps->vDriverVersion = 0x0100u;
        utf8ToWide(nameUtf8, caps->szPname, MAXPNAMELEN);
        caps->dwSupport = 0u;
        return MMSYSERR_NOERROR;
      }
      if (plan.mode == 1u) {
        auto* caps = reinterpret_cast<MIDIINCAPSA*>(dwParam1);
        std::memset(caps, 0, static_cast<size_t>(plan.writeBytes));
        caps->wMid = 0xFFFFu;
        caps->wPid = 0xFFFFu;
        caps->vDriverVersion = 0x0100u;
        std::snprintf(caps->szPname, MAXPNAMELEN, "%s", nameUtf8);
        caps->dwSupport = 0u;
        return MMSYSERR_NOERROR;
      }
      return MMSYSERR_INVALPARAM;
    }

    case MIDM_OPEN: {
      if (!dwUser || !dwParam1) {
        return MMSYSERR_INVALPARAM;
      }
      if (!winedxca_midi_command(DXCA_MIDI_ACT_IN_OPEN, uDeviceID, nullptr, 0u, nullptr)) {
        return MMSYSERR_BADDEVICEID;
      }
      const auto* desc = reinterpret_cast<const MIDIOPENDESC*>(dwParam1);
      auto* state = new (std::nothrow) MidiInOpenState{};
      if (!state) {
        (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_CLOSE, 0u, nullptr, 0u, nullptr);
        return MMSYSERR_NOMEM;
      }
      state->cb.hMidi = desc->hMidi;
      state->cb.callback = desc->dwCallback;
      state->cb.instance = desc->dwInstance;
      state->cb.flags = static_cast<DWORD>(dwParam2);
      InitializeCriticalSection(&state->cs);
      state->pollThread = CreateThread(nullptr, 0u, midiInPollThreadProc, state, 0u, nullptr);
      if (!state->pollThread) {
        DeleteCriticalSection(&state->cs);
        delete state;
        (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_CLOSE, 0u, nullptr, 0u, nullptr);
        return MMSYSERR_NOMEM;
      }
      *reinterpret_cast<DWORD_PTR*>(dwUser) = reinterpret_cast<DWORD_PTR>(state);
      invokeMidiCallback(&state->cb, MIM_OPEN, 0u, 0u);
      return MMSYSERR_NOERROR;
    }

    case MIDM_CLOSE: {
      auto* state = reinterpret_cast<MidiInOpenState*>(dwUser);
      bool selfClose = false;
      if (state) {
        EnterCriticalSection(&state->cs);
        const bool hasQueued = !state->buffers.empty();
        LeaveCriticalSection(&state->cs);
        if (hasQueued) {
          return MIDIERR_STILLPLAYING;
        }
        state->started.store(false, std::memory_order_release);
        state->stopThread.store(true, std::memory_order_release);
        if (state->pollThread) {
          // Guard against self-join deadlock and UAF when MIDM_CLOSE is invoked from a callback.
          if (GetThreadId(state->pollThread) == GetCurrentThreadId()) {
            selfClose = true;
            state->deferredDelete.store(true, std::memory_order_release);
          } else {
            WaitForSingleObject(state->pollThread, INFINITE);
          }
          CloseHandle(state->pollThread);
          state->pollThread = nullptr;
        }
      }
      (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_CLOSE, 0u, nullptr, 0u, nullptr);
      if (state) {
        invokeMidiCallback(&state->cb, MIM_CLOSE, 0u, 0u);
        if (!selfClose) {
          DeleteCriticalSection(&state->cs);
          delete state;
        }
      }
      return MMSYSERR_NOERROR;
    }

    case MIDM_PREPARE: {
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      if (dxca::generated::wasapi_guards::validateWinmmMidiHdrOp(0u, true, hdr != nullptr,
                                                                 hdr && hdr->lpData != nullptr, 0u,
                                                                 hdr ? hdr->dwFlags : 0u) != 0u) {
        return MMSYSERR_INVALPARAM;
      }
      hdr->dwBytesRecorded = 0u;
      hdr->dwFlags |= MHDR_PREPARED;
      return MMSYSERR_NOERROR;
    }

    case MIDM_UNPREPARE: {
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      const uint32_t uv = dxca::generated::wasapi_guards::validateWinmmMidiHdrOp(
          1u, true, hdr != nullptr, true, 0u, hdr ? hdr->dwFlags : 0u);
      if (uv != 0u) {
        return (uv == 3u) ? MIDIERR_STILLPLAYING : MMSYSERR_INVALPARAM;
      }
      hdr->dwFlags &= ~static_cast<DWORD>(MHDR_PREPARED);
      return MMSYSERR_NOERROR;
    }

    case MIDM_ADDBUFFER: {
      auto* state = reinterpret_cast<MidiInOpenState*>(dwUser);
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      const uint32_t av = dxca::generated::wasapi_guards::validateWinmmMidiHdrOp(
          2u, state != nullptr, hdr != nullptr, hdr && hdr->lpData != nullptr,
          hdr ? hdr->dwBufferLength : 0u, hdr ? hdr->dwFlags : 0u);
      if (av != 0u) {
        return (av == 2u) ? MIDIERR_UNPREPARED
                          : ((av == 3u) ? MIDIERR_STILLPLAYING : MMSYSERR_INVALPARAM);
      }
      hdr->dwBytesRecorded = 0u;
      hdr->dwFlags &= ~static_cast<DWORD>(MHDR_DONE);
      hdr->dwFlags |= MHDR_INQUEUE;
      EnterCriticalSection(&state->cs);
      state->buffers.push_back(hdr);
      LeaveCriticalSection(&state->cs);
      return MMSYSERR_NOERROR;
    }

    case MIDM_START: {
      auto* state = reinterpret_cast<MidiInOpenState*>(dwUser);
      if (!state) {
        return MMSYSERR_INVALHANDLE;
      }
      if (!winedxca_midi_command(DXCA_MIDI_ACT_IN_START, 0u, nullptr, 0u, nullptr)) {
        return MMSYSERR_ERROR;
      }
      state->started.store(true, std::memory_order_release);
      return MMSYSERR_NOERROR;
    }

    case MIDM_STOP: {
      auto* state = reinterpret_cast<MidiInOpenState*>(dwUser);
      if (!state) {
        return MMSYSERR_INVALHANDLE;
      }
      state->started.store(false, std::memory_order_release);
      return winedxca_midi_command(DXCA_MIDI_ACT_IN_STOP, 0u, nullptr, 0u, nullptr)
                 ? MMSYSERR_NOERROR
                 : MMSYSERR_ERROR;
    }

    case MIDM_RESET: {
      auto* state = reinterpret_cast<MidiInOpenState*>(dwUser);
      if (!state) {
        return MMSYSERR_INVALHANDLE;
      }
      state->started.store(false, std::memory_order_release);
      (void)winedxca_midi_command(DXCA_MIDI_ACT_IN_RESET, 0u, nullptr, 0u, nullptr);
      std::vector<MIDIHDR*> returned;
      EnterCriticalSection(&state->cs);
      for (MIDIHDR* hdr : state->buffers) {
        if (hdr) {
          hdr->dwBytesRecorded = 0u;
          hdr->dwFlags &= ~static_cast<DWORD>(MHDR_INQUEUE);
          hdr->dwFlags |= MHDR_DONE;
          returned.push_back(hdr);
        }
      }
      state->buffers.clear();
      LeaveCriticalSection(&state->cs);
      for (MIDIHDR* hdr : returned) {
        invokeMidiCallback(&state->cb, MIM_LONGDATA, reinterpret_cast<DWORD_PTR>(hdr), 0u);
      }
      return MMSYSERR_NOERROR;
    }

    default:
      return MMSYSERR_NOTSUPPORTED;
  }
}

DWORD WINAPI modMessage(UINT uDeviceID, UINT uMsg, DWORD_PTR dwUser, DWORD_PTR dwParam1,
                        DWORD_PTR dwParam2) {
  const DxcaRuntimeConfig* cfg = winedxca_get_config();
  const bool midiEnabled = (!cfg || cfg->midiSynthEnabled != 0u);
  const uint32_t synthCount = midiEnabled ? 1u : 0u;
  uint32_t coreOutCount = 0u;
  (void)winedxca_midi_command(DXCA_MIDI_ACT_OUT_GET_NUM_DEVS, 0u, nullptr, 0u, &coreOutCount);
  const uint32_t totalDevs = synthCount + coreOutCount;

  if (uMsg == MODM_GETNUMDEVS) {
    return totalDevs;
  }
  if (uMsg == MODM_INIT || uMsg == MODM_INIT_EX || uMsg == DRVM_EXIT || uMsg == DRVM_ENABLE ||
      uMsg == DRVM_DISABLE || uMsg == MODM_CACHEPATCHES || uMsg == MODM_CACHEDRUMPATCHES) {
    return MMSYSERR_NOERROR;
  }

  switch (uMsg) {
    case MODM_GETDEVCAPS: {
      const auto dev = dxca::generated::wasapi_guards::resolveWinmmMidiOutDevice(
          uDeviceID, synthCount, coreOutCount);
      if (!dev.valid) {
        return MMSYSERR_BADDEVICEID;
      }
      if (!dwParam1) {
        return MMSYSERR_INVALPARAM;
      }
      const bool isSynth = dev.isSynth;
      char nameUtf8[MAXPNAMELEN * 3]{};
      if (isSynth) {
        std::snprintf(nameUtf8, sizeof(nameUtf8), "dxca macOS DLSSynth");
      } else {
        const uint32_t coreIdx = static_cast<uint32_t>(dev.coreIdx);
        if (!winedxca_midi_command(DXCA_MIDI_ACT_OUT_GET_NAME, coreIdx, nameUtf8, sizeof(nameUtf8),
                                   nullptr)) {
          std::snprintf(nameUtf8, sizeof(nameUtf8), "CoreMIDI Output %u", coreIdx);
        }
      }
      const WORD tech = isSynth ? MOD_SYNTH : MOD_MIDIPORT;
      const WORD voices = isSynth ? 64u : 0u;
      const WORD notes = isSynth ? 64u : 0u;
      const DWORD support = isSynth ? (MIDICAPS_VOLUME | MIDICAPS_LRVOLUME | MIDICAPS_CACHE) : 0u;

      const auto plan = dxca::generated::frontend_math::selectWinmmCapsWrite(
          static_cast<uint32_t>(std::min<DWORD_PTR>(dwParam2, UINT32_MAX)),
          static_cast<uint32_t>(sizeof(MIDIOUTCAPSA)), static_cast<uint32_t>(sizeof(MIDIOUTCAPSW)));
      if (plan.mode == 2u) {
        auto* caps = reinterpret_cast<MIDIOUTCAPSW*>(dwParam1);
        std::memset(caps, 0, static_cast<size_t>(plan.writeBytes));
        caps->wMid = 0xFFFFu;
        caps->wPid = 0xFFFFu;
        caps->vDriverVersion = 0x0100u;
        if (MultiByteToWideChar(CP_UTF8, 0u, nameUtf8, -1, caps->szPname, MAXPNAMELEN) == 0) {
          wcsncpy(caps->szPname, L"CoreMIDI Output", MAXPNAMELEN - 1u);
        }
        caps->szPname[MAXPNAMELEN - 1u] = L'\0';
        caps->wTechnology = tech;
        caps->wVoices = voices;
        caps->wNotes = notes;
        caps->wChannelMask = 0xFFFFu;
        caps->dwSupport = support;
        return MMSYSERR_NOERROR;
      }
      if (plan.mode == 1u) {
        auto* caps = reinterpret_cast<MIDIOUTCAPSA*>(dwParam1);
        std::memset(caps, 0, static_cast<size_t>(plan.writeBytes));
        caps->wMid = 0xFFFFu;
        caps->wPid = 0xFFFFu;
        caps->vDriverVersion = 0x0100u;
        std::snprintf(caps->szPname, MAXPNAMELEN, "%s", nameUtf8);
        caps->szPname[MAXPNAMELEN - 1u] = '\0';
        caps->wTechnology = tech;
        caps->wVoices = voices;
        caps->wNotes = notes;
        caps->wChannelMask = 0xFFFFu;
        caps->dwSupport = support;
        return MMSYSERR_NOERROR;
      }
      return MMSYSERR_INVALPARAM;
    }

    case MODM_OPEN: {
      const auto dev = dxca::generated::wasapi_guards::resolveWinmmMidiOutDevice(
          uDeviceID, synthCount, coreOutCount);
      if (!dev.valid) {
        return MMSYSERR_BADDEVICEID;
      }
      if (!dwUser || !dwParam1) {
        return MMSYSERR_INVALPARAM;
      }
      const auto* desc = reinterpret_cast<const MIDIOPENDESC*>(dwParam1);
      const bool isSynth = dev.isSynth;
      uint32_t coreSlot = 0u;
      if (isSynth) {
        if (!winedxca_midi_command(DXCA_MIDI_ACT_OPEN, 0u, nullptr, 0u, nullptr)) {
          return MMSYSERR_NODRIVER;
        }
      } else {
        const uint32_t coreIdx = static_cast<uint32_t>(dev.coreIdx);
        if (!winedxca_midi_command(DXCA_MIDI_ACT_OUT_OPEN, coreIdx, nullptr, 0u, &coreSlot) ||
            coreSlot == 0u) {
          return MMSYSERR_NODRIVER;
        }
      }
      auto* state = new (std::nothrow) MidiOpenState{};
      if (!state) {
        if (isSynth) {
          (void)winedxca_midi_command(DXCA_MIDI_ACT_CLOSE, 0u, nullptr, 0u, nullptr);
        } else {
          (void)winedxca_midi_command(DXCA_MIDI_ACT_OUT_CLOSE, coreSlot, nullptr, 0u, nullptr);
        }
        return MMSYSERR_NOMEM;
      }
      state->hMidi = desc->hMidi;
      state->callback = desc->dwCallback;
      state->instance = desc->dwInstance;
      state->flags = static_cast<DWORD>(dwParam2);
      state->isCoreMidiOut = !isSynth;
      state->coreMidiSlot = coreSlot;
      *reinterpret_cast<DWORD_PTR*>(dwUser) = reinterpret_cast<DWORD_PTR>(state);
      invokeMidiCallback(state, MOM_OPEN, 0u, 0u);
      return MMSYSERR_NOERROR;
    }

    case MODM_CLOSE: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      if (state && state->isCoreMidiOut) {
        (void)winedxca_midi_command(DXCA_MIDI_ACT_OUT_CLOSE, state->coreMidiSlot, nullptr, 0u,
                                    nullptr);
      } else {
        (void)winedxca_midi_command(DXCA_MIDI_ACT_CLOSE, 0u, nullptr, 0u, nullptr);
      }
      if (state) {
        invokeMidiCallback(state, MOM_CLOSE, 0u, 0u);
        delete state;
      }
      return MMSYSERR_NOERROR;
    }

    case MODM_PREPARE: {
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      if (!hdr) {
        return MMSYSERR_INVALPARAM;
      }
      hdr->dwFlags |= MHDR_PREPARED;
      return MMSYSERR_NOERROR;
    }

    case MODM_UNPREPARE: {
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      if (!hdr) {
        return MMSYSERR_INVALPARAM;
      }
      hdr->dwFlags &= ~static_cast<DWORD>(MHDR_PREPARED);
      return MMSYSERR_NOERROR;
    }

    case MODM_DATA: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      const uint32_t msg = static_cast<uint32_t>(dwParam1);
      if (state && state->isCoreMidiOut) {
        const uint32_t packed = ((state->coreMidiSlot & 0xFFu) << 24u) | (msg & 0x00FFFFFFu);
        return winedxca_midi_command(DXCA_MIDI_ACT_OUT_SHORT_MSG, packed, nullptr, 0u, nullptr)
                   ? MMSYSERR_NOERROR
                   : MMSYSERR_ERROR;
      }
      return winedxca_midi_command(DXCA_MIDI_ACT_SHORT_MSG, msg, nullptr, 0u, nullptr)
                 ? MMSYSERR_NOERROR
                 : MMSYSERR_ERROR;
    }

    case MODM_LONGDATA: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      auto* hdr = reinterpret_cast<MIDIHDR*>(dwParam1);
      const uint32_t lv = dxca::generated::wasapi_guards::validateWinmmMidiHdrOp(
          3u, true, hdr != nullptr, hdr && hdr->lpData != nullptr && hdr->dwBufferLength > 0u,
          hdr ? hdr->dwBufferLength : 0u, hdr ? hdr->dwFlags : 0u);
      if (lv != 0u) {
        return (lv == 2u) ? MIDIERR_UNPREPARED : MMSYSERR_INVALPARAM;
      }
      const bool ok = (state && state->isCoreMidiOut)
                          ? (winedxca_midi_command(DXCA_MIDI_ACT_OUT_SYSEX, state->coreMidiSlot,
                                                   hdr->lpData, hdr->dwBufferLength, nullptr) != 0)
                          : (winedxca_midi_command(DXCA_MIDI_ACT_SYSEX, 0u, hdr->lpData,
                                                   hdr->dwBufferLength, nullptr) != 0);
      if (!ok) {
        return MMSYSERR_ERROR;
      }
      hdr->dwFlags |= MHDR_DONE;
      invokeMidiCallback(state, MOM_DONE, reinterpret_cast<DWORD_PTR>(hdr), 0u);
      return MMSYSERR_NOERROR;
    }

    case MODM_RESET: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      if (state && state->isCoreMidiOut) {
        return winedxca_midi_command(DXCA_MIDI_ACT_OUT_RESET, state->coreMidiSlot, nullptr, 0u,
                                     nullptr)
                   ? MMSYSERR_NOERROR
                   : MMSYSERR_ERROR;
      }
      return winedxca_midi_command(DXCA_MIDI_ACT_RESET, 0u, nullptr, 0u, nullptr) ? MMSYSERR_NOERROR
                                                                                  : MMSYSERR_ERROR;
    }

    case MODM_SETVOLUME: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      if (state && state->isCoreMidiOut) {
        return MMSYSERR_NOTSUPPORTED;
      }
      return winedxca_midi_command(DXCA_MIDI_ACT_SET_VOLUME, static_cast<uint32_t>(dwParam1),
                                   nullptr, 0u, nullptr)
                 ? MMSYSERR_NOERROR
                 : MMSYSERR_ERROR;
    }

    case MODM_GETVOLUME: {
      auto* state = reinterpret_cast<MidiOpenState*>(dwUser);
      if (state && state->isCoreMidiOut) {
        return MMSYSERR_NOTSUPPORTED;
      }
      if (!dwParam1) {
        return MMSYSERR_INVALPARAM;
      }
      uint32_t vol = 0xFFFFFFFFu;
      if (!winedxca_midi_command(DXCA_MIDI_ACT_GET_VOLUME, 0u, nullptr, 0u, &vol)) {
        return MMSYSERR_ERROR;
      }
      *reinterpret_cast<DWORD*>(dwParam1) = vol;
      return MMSYSERR_NOERROR;
    }

    default:
      return MMSYSERR_NOTSUPPORTED;
  }
}

}  // extern "C"
