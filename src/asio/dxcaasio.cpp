// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-ASIO-1.1 | lean: DxcaCore.FrontendProtocols, DxcaCore.IdSpace, DxcaCore.PeripheralGuards | tla: AsioDoubleBufferPump.tla
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>

#include "asio_core.hpp"
#include "dxca/audio_c.h"
#include "generated/id_space.generated.hpp"
#include "generated/peripheral_guards.generated.hpp"
#define DXCA_ABI_CHECK_ASIO
#include "generated/abi_constants_check.generated.hpp"
#include "dxca/id_space.h"
#include "dxca/shared_planes.h"
#include "winedxca_pe.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <new>
#include <vector>

namespace {

using namespace dxca::asio;

struct AsioPumpTableRow {
  const char* fromState;
  const char* event;
  const char* nextState;
  bool reqNotInCb;
  bool mutantOnly;
};

constexpr const char* asioPumpStateName(uint32_t st) noexcept {
  switch (st) {
    case 0u:
      return "Idle";
    case 1u:
      return "Prepared";
    case 2u:
      return "Running";
    default:
      return "Disposing";
  }
}

bool asioPumpTableAllows(uint32_t curState, const char* event, bool hostInCb) noexcept {
  static constexpr AsioPumpTableRow kRows[] = {
#define DXCA_ASIO_PUMP_TRANSITION(FromSt, Evt, NextSt, ReqNotInCb, Mutant) \
  {FromSt, Evt, NextSt, ReqNotInCb, Mutant},
#include "generated/asio_pump_table.generated.inc"
#undef DXCA_ASIO_PUMP_TRANSITION
  };
  const char* cur = asioPumpStateName(curState);
  for (const auto& r : kRows) {
    if (!r.mutantOnly && std::strcmp(r.fromState, cur) == 0 && std::strcmp(r.event, event) == 0) {
      return !r.reqNotInCb || !hostInCb;
    }
  }
  return false;
}

// Clean-room CLSID for dxca ASIO COM server: {D9CA4510-7A21-4E8B-9C31-445843410101}
constexpr GUID kClsidDxcaAsio = {
    0xd9ca4510u, 0x7a21u, 0x4e8bu, {0x9cu, 0x31u, 0x44u, 0x58u, 0x43u, 0x41u, 0x01u, 0x01u}};
constexpr wchar_t kClsidStr[] = L"{D9CA4510-7A21-4E8B-9C31-445843410101}";
constexpr wchar_t kAsioRegSubkey[] = L"SOFTWARE\\ASIO\\dxca ASIO";
constexpr wchar_t kAsioSettingsRegSubkey[] = L"SOFTWARE\\dxca\\ASIO";
constexpr wchar_t kClsidRegSubkey[] = L"CLSID\\{D9CA4510-7A21-4E8B-9C31-445843410101}";

constexpr uint32_t kAsioVoiceBaseId = DXCA_ASIO_VOICE_BASE;
constexpr uint32_t kAsioVoiceCount = DXCA_ASIO_VOICE_COUNT;
constexpr uint32_t kAsioBufferBaseId = DXCA_ASIO_BUFFER_BASE;
constexpr uint32_t kAsioBufferPerVoice = DXCA_ASIO_BUFFER_COUNT / kAsioVoiceCount;
static_assert(kAsioVoiceCount >= 1u && kAsioBufferPerVoice >= 4u,
              "ASIO voice/buffer partition must provide >= 4 buffers per voice");

std::atomic<uint32_t> gAsioVoiceAllocMask{0u};

bool allocAsioVoiceSlot(uint32_t& outSlot) noexcept {
  for (uint32_t s = 0u; s < kAsioVoiceCount && s < 32u; ++s) {
    const uint32_t bit = 1u << s;
    if ((gAsioVoiceAllocMask.fetch_or(bit, std::memory_order_acq_rel) & bit) == 0u) {
      outSlot = s;
      return true;
    }
  }
  return false;
}

void freeAsioVoiceSlot(uint32_t slot) noexcept {
  if (slot < kAsioVoiceCount && slot < 32u) {
    gAsioVoiceAllocMask.fetch_and(~(1u << slot), std::memory_order_acq_rel);
  }
}

constexpr int kCtrlBufComboId = 101;
constexpr int kCtrlRateComboId = 102;

HINSTANCE gModuleHandle = nullptr;
std::atomic<LONG> gActiveObjects{0};

bool isAsioHeadlessEnv() noexcept {
  char buf[8]{};
  const DWORD len = GetEnvironmentVariableA("DXCA_ASIO_HEADLESS", buf, sizeof(buf));
  return len == 1u && buf[0] == '1';
}

AsioPanelSettings loadAsioPanelSettingsFromRegistry() noexcept {
  AsioPanelSettings out{};
  HKEY hKey = nullptr;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kAsioSettingsRegSubkey, 0u, KEY_QUERY_VALUE, &hKey) !=
      ERROR_SUCCESS) {
    return out;
  }
  DWORD bufFrames = static_cast<DWORD>(out.bufferFrames);
  DWORD bufBytes = sizeof(bufFrames);
  DWORD type = 0u;
  if (RegQueryValueExW(hKey, L"BufferFrames", nullptr, &type, reinterpret_cast<BYTE*>(&bufFrames),
                       &bufBytes) == ERROR_SUCCESS &&
      type == REG_DWORD && bufBytes == sizeof(DWORD)) {
    out.bufferFrames = static_cast<long>(bufFrames);
  }
  DWORD rateHz = static_cast<DWORD>(out.sampleRate);
  DWORD rateBytes = sizeof(rateHz);
  if (RegQueryValueExW(hKey, L"SampleRate", nullptr, &type, reinterpret_cast<BYTE*>(&rateHz),
                       &rateBytes) == ERROR_SUCCESS &&
      type == REG_DWORD && rateBytes == sizeof(DWORD)) {
    out.sampleRate = static_cast<double>(rateHz);
  }
  RegCloseKey(hKey);
  return sanitizePanelSettings(out.bufferFrames, out.sampleRate);
}

void saveAsioPanelSettingsToRegistry(const AsioPanelSettings& settings) noexcept {
  const AsioPanelSettings clean = sanitizePanelSettings(settings.bufferFrames, settings.sampleRate);
  HKEY hKey = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kAsioSettingsRegSubkey, 0u, nullptr, 0u, KEY_SET_VALUE,
                      nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
    return;
  }
  const DWORD frames = static_cast<DWORD>(clean.bufferFrames);
  const DWORD rate = static_cast<DWORD>(std::lround(clean.sampleRate));
  (void)RegSetValueExW(hKey, L"BufferFrames", 0u, REG_DWORD, reinterpret_cast<const BYTE*>(&frames),
                       sizeof(frames));
  (void)RegSetValueExW(hKey, L"SampleRate", 0u, REG_DWORD, reinterpret_cast<const BYTE*>(&rate),
                       sizeof(rate));
  RegCloseKey(hKey);
}

struct PanelDialogState {
  HWND dlg = nullptr;
  HWND bufCombo = nullptr;
  HWND rateCombo = nullptr;
  AsioPanelSettings settings{};
  bool accepted = false;
  bool done = false;
};

LRESULT CALLBACK asioPanelWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  auto* st = reinterpret_cast<PanelDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_NCCREATE: {
      const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lp);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
      return TRUE;
    }
    case WM_CREATE: {
      if (!st) return 0;
      const HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
      auto makeCtrl = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w,
                          int h, int id) -> HWND {
        HWND child = CreateWindowExW(0u, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, hwnd,
                                     reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                     gModuleHandle, nullptr);
        if (child && font) {
          SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        }
        return child;
      };
      (void)makeCtrl(L"STATIC", L"Buffer Size (Frames):", SS_LEFT, 16, 18, 130, 20, 0);
      st->bufCombo = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 152, 14,
                              118, 160, kCtrlBufComboId);
      for (long opt : kPanelBufferOptions) {
        char ascii[32]{};
        wchar_t label[32]{};
        std::snprintf(ascii, sizeof(ascii), "%ld frames", opt);
        for (size_t i = 0u; ascii[i] != '\0' && i + 1u < 32u; ++i) {
          label[i] = static_cast<wchar_t>(ascii[i]);
        }
        SendMessageW(st->bufCombo, CB_ADDSTRING, 0u, reinterpret_cast<LPARAM>(label));
      }
      SendMessageW(st->bufCombo, CB_SETCURSEL,
                   static_cast<WPARAM>(nearestBufferOptionIndex(st->settings.bufferFrames)), 0);

      (void)makeCtrl(L"STATIC", L"Sample Rate (Hz):", SS_LEFT, 16, 52, 130, 20, 0);
      st->rateCombo = makeCtrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 152,
                               48, 118, 140, kCtrlRateComboId);
      for (double rate : kPanelSampleRateOptions) {
        char ascii[32]{};
        wchar_t label[32]{};
        std::snprintf(ascii, sizeof(ascii), "%ld Hz", static_cast<long>(std::lround(rate)));
        for (size_t i = 0u; ascii[i] != '\0' && i + 1u < 32u; ++i) {
          label[i] = static_cast<wchar_t>(ascii[i]);
        }
        SendMessageW(st->rateCombo, CB_ADDSTRING, 0u, reinterpret_cast<LPARAM>(label));
      }
      SendMessageW(st->rateCombo, CB_SETCURSEL,
                   static_cast<WPARAM>(nearestSampleRateOptionIndex(st->settings.sampleRate)), 0);

      (void)makeCtrl(L"BUTTON", L"OK", BS_DEFPUSHBUTTON | WS_TABSTOP, 106, 92, 76, 26, IDOK);
      (void)makeCtrl(L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, 194, 92, 76, 26, IDCANCEL);
      return 0;
    }
    case WM_COMMAND: {
      if (!st) break;
      const int id = LOWORD(wp);
      if (id == IDOK) {
        const LRESULT bIdx = SendMessageW(st->bufCombo, CB_GETCURSEL, 0u, 0);
        const LRESULT rIdx = SendMessageW(st->rateCombo, CB_GETCURSEL, 0u, 0);
        if (bIdx >= 0 && static_cast<size_t>(bIdx) < kPanelBufferOptions.size()) {
          st->settings.bufferFrames = kPanelBufferOptions[static_cast<size_t>(bIdx)];
        }
        if (rIdx >= 0 && static_cast<size_t>(rIdx) < kPanelSampleRateOptions.size()) {
          st->settings.sampleRate = kPanelSampleRateOptions[static_cast<size_t>(rIdx)];
        }
        st->accepted = true;
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      if (id == IDCANCEL) {
        st->accepted = false;
        st->done = true;
        DestroyWindow(hwnd);
        return 0;
      }
      break;
    }
    case WM_CLOSE:
      if (st) {
        st->accepted = false;
        st->done = true;
      }
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY:
      if (st) {
        st->done = true;
      }
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

bool showAsioControlPanelDialog(HWND parent, AsioPanelSettings* ioSettings) noexcept {
  if (!ioSettings) {
    return false;
  }
  constexpr wchar_t kPanelClassName[] = L"DxcaAsioSettingsPanelWnd";
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &asioPanelWndProc;
  wc.hInstance = gModuleHandle;
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));  // IDC_ARROW
  wc.hbrBackground = reinterpret_cast<HBRUSH>(static_cast<ULONG_PTR>(COLOR_BTNFACE + 1));
  wc.lpszClassName = kPanelClassName;
  (void)RegisterClassExW(&wc);

  PanelDialogState state{};
  state.settings = sanitizePanelSettings(ioSettings->bufferFrames, ioSettings->sampleRate);

  HWND owner = (parent && IsWindow(parent)) ? parent : nullptr;
  const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
  RECT rc{0, 0, 290, 134};
  AdjustWindowRectEx(&rc, style, FALSE, WS_EX_DLGMODALFRAME);
  const int w = rc.right - rc.left;
  const int h = rc.bottom - rc.top;
  int x = CW_USEDEFAULT;
  int y = CW_USEDEFAULT;
  if (owner) {
    RECT pr{};
    if (GetWindowRect(owner, &pr)) {
      x = pr.left + ((pr.right - pr.left) - w) / 2;
      y = pr.top + ((pr.bottom - pr.top) - h) / 2;
    }
    EnableWindow(owner, FALSE);
  }

  state.dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, kPanelClassName, L"dxca ASIO Settings", style, x,
                              y, w, h, owner, nullptr, gModuleHandle, &state);
  if (!state.dlg) {
    if (owner) EnableWindow(owner, TRUE);
    return false;
  }

  MSG msg{};
  bool gotQuit = false;
  WPARAM quitCode = 0u;
  while (!state.done) {
    const BOOL gm = GetMessageW(&msg, nullptr, 0u, 0u);
    if (gm <= 0) {
      if (gm == 0) {
        gotQuit = true;
        quitCode = msg.wParam;
      }
      break;
    }
    if (!IsDialogMessageW(state.dlg, &msg)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  if (!state.done && state.dlg && IsWindow(state.dlg)) {
    DestroyWindow(state.dlg);
    state.dlg = nullptr;
  }
  if (owner) {
    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
  }
  if (gotQuit) {
    PostQuitMessage(static_cast<int>(quitCode));
  }
  if (!state.accepted) {
    return false;
  }
  *ioSettings = sanitizePanelSettings(state.settings.bufferFrames, state.settings.sampleRate);
  return true;
}

uint64_t qpcToNs(int64_t ticks, int64_t freq) noexcept {
  if (ticks <= 0 || freq <= 0) {
    return 0ull;
  }
  if (freq <= 0xFFFFFFFFLL) {
    return dxca::generated::frontend_math::framesToHns(static_cast<uint64_t>(ticks),
                                                       static_cast<uint32_t>(freq)) *
           100ull;
  }
  const double sec = static_cast<double>(ticks) / static_cast<double>(freq);
  return static_cast<uint64_t>(sec * 1.0e9);
}

void copyAsciiTrunc(char* dst, size_t cap, const char* src) noexcept {
  if (!dst || cap == 0u) {
    return;
  }
  std::snprintf(dst, cap, "%s", src ? src : "");
}

class DxcaAsioDriver final : public IAsioDriverCom {
public:
  DxcaAsioDriver() {
    InitializeCriticalSection(&cs_);
    gActiveObjects.fetch_add(1, std::memory_order_relaxed);
  }
  ~DxcaAsioDriver() {
    stop();
    HANDLE strayThread = nullptr;
    EnterCriticalSection(&cs_);
    strayThread = pumpThread_;
    pumpThread_ = nullptr;
    LeaveCriticalSection(&cs_);
    if (strayThread) {
      stopReq_.store(true, std::memory_order_release);
      WaitForSingleObject(strayThread, INFINITE);
      CloseHandle(strayThread);
      EnterCriticalSection(&cs_);
      teardownSessionLocked();
      LeaveCriticalSection(&cs_);
    }
    disposeBuffers();
    DeleteCriticalSection(&cs_);
    gActiveObjects.fetch_sub(1, std::memory_order_relaxed);
  }

  // IUnknown methods (stdcall on Windows).
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) {
      return E_POINTER;
    }
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kClsidDxcaAsio)) {
      *ppv = static_cast<IAsioDriverCom*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  static DWORD WINAPI reapSelfProc(LPVOID p) {
    delete static_cast<DxcaAsioDriver*>(p);
    return 0u;
  }

  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) {
      if (destroyClaimed_.exchange(true, std::memory_order_acq_rel)) {
        return 0u;
      }
      bool onPumpThread = false;
      EnterCriticalSection(&cs_);
      onPumpThread = (pumpThread_ != nullptr && GetThreadId(pumpThread_) == GetCurrentThreadId());
      if (onPumpThread) {
        stopReq_.store(true, std::memory_order_release);
        running_.store(false, std::memory_order_release);
      }
      LeaveCriticalSection(&cs_);
      if (onPumpThread) {
        HMODULE pinnedMod = nullptr;
        (void)GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&DxcaAsioDriver::reapSelfProc), &pinnedMod);
        HANDLE reaper = CreateThread(nullptr, 0u, &DxcaAsioDriver::reapSelfProc, this, 0u, nullptr);
        if (reaper) {
          CloseHandle(reaper);
        }
        return 0u;
      }
      delete this;
    }
    return static_cast<ULONG>(next);
  }

  // ASIO driver methods (thiscall on i386).
  long DXCA_ASIO_THISCALL init(void* sysHandle) override {
    EnterCriticalSection(&cs_);
    sysHandle_ = static_cast<HWND>(sysHandle);
    const AsioPanelSettings saved = loadAsioPanelSettingsFromRegistry();
    preferredBufferSize_ = saved.bufferFrames;
    if (!buffersCreated_) {
      bufferSize_ = saved.bufferFrames;
    }
    if (!running_.load(std::memory_order_acquire) && !stopping_) {
      sampleRate_ = saved.sampleRate;
    }
    initialized_ = true;
    lastErr_[0] = '\0';
    LeaveCriticalSection(&cs_);
    return 1;
  }

  void DXCA_ASIO_THISCALL getDriverName(char* name) override {
    copyAsciiTrunc(name, 32u, "dxca ASIO");
  }

  long DXCA_ASIO_THISCALL getDriverVersion() override { return 2; }

  void DXCA_ASIO_THISCALL getErrorMessage(char* str) override {
    copyAsciiTrunc(str, 124u, lastErr_[0] ? lastErr_ : "OK");
  }

  long DXCA_ASIO_THISCALL start() override {
    EnterCriticalSection(&cs_);
    if (!initialized_ || !buffersCreated_ || allocatedFrames_ <= 0) {
      copyAsciiTrunc(lastErr_, sizeof(lastErr_), "buffers not created before start");
      LeaveCriticalSection(&cs_);
      return kAsioInvalidMode;
    }
    if (running_.load(std::memory_order_acquire)) {
      LeaveCriticalSection(&cs_);
      return kAsioOk;
    }
    if (!stopping_ && pumpThread_ != nullptr) {
      DWORD exitCode = STILL_ACTIVE;
      if (GetExitCodeThread(pumpThread_, &exitCode) && exitCode != STILL_ACTIVE) {
        // Reap a pump thread that exited cleanly after a callback-initiated stop().
        WaitForSingleObject(pumpThread_, INFINITE);
        CloseHandle(pumpThread_);
        pumpThread_ = nullptr;
        const auto stopStep = dxca::generated::frontend_math::asioPumpStep(
            pumpState_, pumpActiveBuf_, 4u /*Stop*/, pumpHostInCb_, pumpHostBuf_);
        pumpState_ = static_cast<uint32_t>(stopStep.nextState);
        pumpHostInCb_ = stopStep.nextHostInCb;
        teardownSessionLocked();
      }
    }
    if (stopping_ || pumpThread_ != nullptr) {
      copyAsciiTrunc(lastErr_, sizeof(lastErr_), "previous ASIO pump thread still stopping");
      LeaveCriticalSection(&cs_);
      return kAsioHwm;
    }

    const auto startStep = dxca::generated::frontend_math::asioPumpStep(
        pumpState_, pumpActiveBuf_, 1u /*Start*/, pumpHostInCb_, pumpHostBuf_);
    if (!startStep.ok || !asioPumpTableAllows(pumpState_, "StartPump", pumpHostInCb_)) {
      copyAsciiTrunc(lastErr_, sizeof(lastErr_), "ASIO pump FSM rejected start");
      LeaveCriticalSection(&cs_);
      return kAsioInvalidMode;
    }

    if (!allocAsioVoiceSlot(voiceSlot_)) {
      copyAsciiTrunc(lastErr_, sizeof(lastErr_), "no free ASIO voice slots");
      LeaveCriticalSection(&cs_);
      return kAsioHwm;
    }
    voiceSlotOwned_ = true;
    voiceId_ =
        dxca::generated::id_space::slotLeaseId(true, voiceSlot_, kAsioVoiceBaseId, kAsioVoiceCount);
    bufferBaseId_ = dxca::generated::id_space::slotLeaseId(
        true, voiceSlot_ * kAsioBufferPerVoice, kAsioBufferBaseId, DXCA_ASIO_BUFFER_COUNT);

    if (!winedxca_session_open()) {
      freeAsioVoiceSlot(voiceSlot_);
      voiceSlotOwned_ = false;
      copyAsciiTrunc(lastErr_, sizeof(lastErr_), "winedxca_session_open failed");
      LeaveCriticalSection(&cs_);
      return kAsioHwm;
    }
    sessionOpen_ = true;

    winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, voiceId_, nullptr, 0u, 1, nullptr);
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = 1.0f;
    vp.pitch = 1.0f;
    vp.minGain = 0.0f;
    vp.maxGain = 1.0f;
    vp.looping = 0u;
    vp.sourceRelative = 1u;
    vp.paramMask =
        DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING | DXCA_VPARAM_SOURCE_REL;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, voiceId_, &vp, sizeof(vp), 0, nullptr);

    if (activeInputCount_ > 0u) {
      DxcaCmdCaptureControlPayload cap{};
      cap.action = DXCA_CAPTURE_ACT_CONFIGURE;
      cap.sampleRate = static_cast<uint32_t>(std::lround(sampleRate_));
      cap.channels = 2u;
      cap.sampleFormat = DXCA_FMT_STEREO16;
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cap, sizeof(cap), 1, nullptr);
      cap.action = DXCA_CAPTURE_ACT_START;
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cap, sizeof(cap), 1, nullptr);
      captureStarted_ = true;
    }

    samplePos_.store(0ull, std::memory_order_release);
    stopReq_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);
    pumpState_ = static_cast<uint32_t>(startStep.nextState);
    pumpActiveBuf_ = static_cast<uint32_t>(startStep.nextActiveBuf);
    pumpHostInCb_ = startStep.nextHostInCb;
    pumpHostBuf_ = static_cast<uint32_t>(startStep.nextHostBuf);

    pumpThread_ = CreateThread(nullptr, 0u, &DxcaAsioDriver::pumpEntry, this, 0u, nullptr);
    if (!pumpThread_) {
      running_.store(false, std::memory_order_release);
      const auto rollback = dxca::generated::frontend_math::asioPumpStep(
          pumpState_, pumpActiveBuf_, 4u /*Stop*/, pumpHostInCb_, pumpHostBuf_);
      pumpState_ = static_cast<uint32_t>(rollback.nextState);
      teardownSessionLocked();
      copyAsciiTrunc(lastErr_, sizeof(lastErr_), "CreateThread(ASIO pump) failed");
      LeaveCriticalSection(&cs_);
      return kAsioNoMemory;
    }
    LeaveCriticalSection(&cs_);
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL stop() override {
    EnterCriticalSection(&cs_);
    const bool wasRunning = running_.load(std::memory_order_acquire);
    if (pumpThread_ && GetThreadId(pumpThread_) == GetCurrentThreadId()) {
      // Called re-entrantly from bufferSwitch(): request stop without self-joining.
      stopReq_.store(true, std::memory_order_release);
      running_.store(false, std::memory_order_release);
      LeaveCriticalSection(&cs_);
      return kAsioOk;
    }
    while (stopping_) {
      LeaveCriticalSection(&cs_);
      Sleep(1u);
      EnterCriticalSection(&cs_);
    }
    HANDLE hThread = pumpThread_;
    if (hThread) {
      stopping_ = true;
    }
    if (wasRunning || hThread) {
      stopReq_.store(true, std::memory_order_release);
      running_.store(false, std::memory_order_release);
    }
    LeaveCriticalSection(&cs_);

    if (hThread) {
      WaitForSingleObject(hThread, INFINITE);
      CloseHandle(hThread);
    }

    EnterCriticalSection(&cs_);
    if (hThread) {
      pumpThread_ = nullptr;
      stopping_ = false;
    }
    const auto stopStep = dxca::generated::frontend_math::asioPumpStep(
        pumpState_, pumpActiveBuf_, 4u /*Stop*/, pumpHostInCb_, pumpHostBuf_);
    if (stopStep.ok) {
      pumpState_ = static_cast<uint32_t>(stopStep.nextState);
    }
    teardownSessionLocked();
    LeaveCriticalSection(&cs_);
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL getChannels(long* numInputChannels, long* numOutputChannels) override {
    if (numInputChannels) *numInputChannels = static_cast<long>(kMaxInputChannels);
    if (numOutputChannels) *numOutputChannels = static_cast<long>(kMaxOutputChannels);
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL getLatencies(long* inputLatency, long* outputLatency) override {
    computeLatencies(bufferSize_, inputLatency, outputLatency);
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL getBufferSize(long* minSize, long* maxSize, long* preferredSize,
                                        long* granularity) override {
    if (minSize) *minSize = kMinBufferFrames;
    if (maxSize) *maxSize = kMaxBufferFrames;
    if (preferredSize) *preferredSize = preferredBufferSize_;
    if (granularity) *granularity = kBufferGranularity;
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL canSampleRate(double sampleRate) override {
    return isSupportedSampleRate(sampleRate) ? kAsioOk : kAsioNotPresent;
  }

  long DXCA_ASIO_THISCALL getSampleRate(double* sampleRate) override {
    if (!sampleRate) {
      return kAsioInvalidParameter;
    }
    *sampleRate = sampleRate_;
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL setSampleRate(double sampleRate) override {
    if (!isSupportedSampleRate(sampleRate)) {
      return kAsioNotPresent;
    }
    EnterCriticalSection(&cs_);
    if (running_.load(std::memory_order_acquire)) {
      LeaveCriticalSection(&cs_);
      return kAsioInvalidMode;
    }
    const bool changed = std::fabs(sampleRate_ - sampleRate) >= 0.5;
    sampleRate_ = sampleRate;
    const auto cb = callbacks_.sampleRateDidChange;
    LeaveCriticalSection(&cs_);
    if (changed && cb) {
      cb(sampleRate_);
    }
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL getClockSources(AsioClockSource* clocks, long* numSources) override {
    if (!numSources) {
      return kAsioInvalidParameter;
    }
    if (clocks && *numSources >= 1) {
      clocks[0].index = 0;
      clocks[0].associatedChannel = -1;
      clocks[0].associatedGroup = -1;
      clocks[0].isCurrentSource = 1;
      copyAsciiTrunc(clocks[0].name, sizeof(clocks[0].name), "Internal CoreAudio");
    }
    *numSources = 1;
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL setClockSource(long reference) override {
    return (reference == 0) ? kAsioOk : kAsioNotPresent;
  }

  long DXCA_ASIO_THISCALL getSamplePosition(AsioSplit64* sPos, AsioSplit64* tStamp) override {
    LARGE_INTEGER freqLi{};
    LARGE_INTEGER nowLi{};
    QueryPerformanceFrequency(&freqLi);
    QueryPerformanceCounter(&nowLi);
    if (sPos) {
      *sPos = encodeSplit64(samplePos_.load(std::memory_order_acquire));
    }
    if (tStamp) {
      *tStamp = encodeSplit64(qpcToNs(nowLi.QuadPart, freqLi.QuadPart));
    }
    return running_.load(std::memory_order_acquire) ? kAsioOk : kAsioSpNotAdvancing;
  }

  long DXCA_ASIO_THISCALL getChannelInfo(AsioChannelInfo* info) override {
    if (!info) {
      return kAsioInvalidParameter;
    }
    if (info->isInput) {
      if (!dxca::generated::peripheral_guards::validateAsioChannelIndex(info->channel,
                                                                        kMaxInputChannels, false)) {
        return kAsioInvalidParameter;
      }
      info->isActive = (inActive_[static_cast<size_t>(info->channel)]) ? 1 : 0;
      info->channelGroup = 0;
      info->type = kAsioSampleTypeInt32Lsb;
      std::snprintf(info->name, sizeof(info->name), "dxca In %ld", info->channel + 1);
      return kAsioOk;
    }
    if (!dxca::generated::peripheral_guards::validateAsioChannelIndex(info->channel,
                                                                      kMaxOutputChannels, false)) {
      return kAsioInvalidParameter;
    }
    info->isActive = (outActive_[static_cast<size_t>(info->channel)]) ? 1 : 0;
    info->channelGroup = 0;
    info->type = kAsioSampleTypeInt32Lsb;
    std::snprintf(info->name, sizeof(info->name), "dxca Out %ld", info->channel + 1);
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL createBuffers(AsioBufferInfo* bufferInfos, long numChannels,
                                        long bufferSize, AsioCallbacks* callbacks) override {
    const bool hasAnyCb = callbacks != nullptr && (callbacks->bufferSwitch != nullptr ||
                                                   callbacks->bufferSwitchTimeInfo != nullptr);
    if (!dxca::generated::peripheral_guards::validateAsioCreateBuffersArgs(
            bufferInfos != nullptr, numChannels, callbacks != nullptr, hasAnyCb, bufferSize,
            kMinBufferFrames, kMaxBufferFrames, kBufferGranularity)) {
      if (bufferSize < kMinBufferFrames || bufferSize > kMaxBufferFrames ||
          (bufferSize % kBufferGranularity) != 0) {
        copyAsciiTrunc(lastErr_, sizeof(lastErr_), "unsupported ASIO bufferSize");
      }
      return kAsioInvalidParameter;
    }

    EnterCriticalSection(&cs_);
    if (running_.load(std::memory_order_acquire) || stopping_ || pumpThread_ != nullptr) {
      LeaveCriticalSection(&cs_);
      return kAsioInvalidMode;
    }
    freeBuffersLocked();

    const long effFrames = bufferSize;
    allocatedFrames_ = effFrames;
    bufferSize_ = effFrames;
    callbacks_ = *callbacks;

    for (long i = 0; i < numChannels; ++i) {
      AsioBufferInfo& bi = bufferInfos[i];
      if (bi.isInput) {
        const bool alreadyIn =
            (bi.channelNum >= 0 && bi.channelNum < static_cast<long>(kMaxInputChannels)) &&
            inActive_[static_cast<size_t>(bi.channelNum)];
        if (!dxca::generated::peripheral_guards::validateAsioChannelIndex(
                bi.channelNum, kMaxInputChannels, alreadyIn)) {
          freeBuffersLocked();
          LeaveCriticalSection(&cs_);
          return kAsioInvalidParameter;
        }
        const size_t ch = static_cast<size_t>(bi.channelNum);
        inBufs_[ch][0].assign(static_cast<size_t>(effFrames), 0);
        inBufs_[ch][1].assign(static_cast<size_t>(effFrames), 0);
        bi.buffers[0] = inBufs_[ch][0].data();
        bi.buffers[1] = inBufs_[ch][1].data();
        inActive_[ch] = true;
        ++activeInputCount_;
      } else {
        const bool alreadyOut =
            (bi.channelNum >= 0 && bi.channelNum < static_cast<long>(kMaxOutputChannels)) &&
            outActive_[static_cast<size_t>(bi.channelNum)];
        if (!dxca::generated::peripheral_guards::validateAsioChannelIndex(
                bi.channelNum, kMaxOutputChannels, alreadyOut)) {
          freeBuffersLocked();
          LeaveCriticalSection(&cs_);
          return kAsioInvalidParameter;
        }
        const size_t ch = static_cast<size_t>(bi.channelNum);
        outBufs_[ch][0].assign(static_cast<size_t>(effFrames), 0);
        outBufs_[ch][1].assign(static_cast<size_t>(effFrames), 0);
        bi.buffers[0] = outBufs_[ch][0].data();
        bi.buffers[1] = outBufs_[ch][1].data();
        outActive_[ch] = true;
        ++activeOutputCount_;
      }
    }

    captureF32Scratch_.assign(static_cast<size_t>(effFrames) * 2u, 0.0f);
    buffersCreated_ = true;
    const auto prepStep = dxca::generated::frontend_math::asioPumpStep(
        pumpState_, pumpActiveBuf_, 0u /*CreateBuffers*/, pumpHostInCb_, pumpHostBuf_);
    if (prepStep.ok) {
      pumpState_ = static_cast<uint32_t>(prepStep.nextState);
      pumpActiveBuf_ = static_cast<uint32_t>(prepStep.nextActiveBuf);
      pumpHostInCb_ = prepStep.nextHostInCb;
      pumpHostBuf_ = static_cast<uint32_t>(prepStep.nextHostBuf);
    }
    LeaveCriticalSection(&cs_);

    if (callbacks_.asioMessage) {
      supportsTimeInfo_ =
          (callbacks_.asioMessage(kAsioMsgSelectorSupported, kAsioMsgSupportsTimeInfo, nullptr,
                                  nullptr) != 0) &&
          (callbacks_.asioMessage(kAsioMsgSupportsTimeInfo, 0, nullptr, nullptr) != 0);
    }
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL disposeBuffers() override {
    EnterCriticalSection(&cs_);
    if (pumpThread_ && GetThreadId(pumpThread_) == GetCurrentThreadId()) {
      // Never free buffers or self-join from inside bufferSwitch().
      stopReq_.store(true, std::memory_order_release);
      running_.store(false, std::memory_order_release);
      LeaveCriticalSection(&cs_);
      return kAsioInvalidMode;
    }
    LeaveCriticalSection(&cs_);
    const long stopRc = stop();
    if (stopRc != kAsioOk) {
      return stopRc;
    }
    EnterCriticalSection(&cs_);
    if (stopping_ || pumpThread_ != nullptr) {
      LeaveCriticalSection(&cs_);
      return kAsioHwm;
    }
    freeBuffersLocked();
    allocatedFrames_ = 0;
    LeaveCriticalSection(&cs_);
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL controlPanel() override {
    if (isAsioHeadlessEnv()) {
      return kAsioOk;
    }
    EnterCriticalSection(&cs_);
    HWND parent = sysHandle_;
    AsioPanelSettings cur{preferredBufferSize_, sampleRate_};
    const AsioCallbacks cbs = callbacks_;
    LeaveCriticalSection(&cs_);

    if (!showAsioControlPanelDialog(parent, &cur)) {
      return kAsioOk;
    }

    EnterCriticalSection(&cs_);
    const bool bufChanged = (cur.bufferFrames != preferredBufferSize_);
    const bool rateChanged = (std::fabs(cur.sampleRate - sampleRate_) >= 0.5);
    preferredBufferSize_ = cur.bufferFrames;
    bool appliedRate = false;
    if (!running_.load(std::memory_order_acquire) && !stopping_) {
      if (!buffersCreated_) {
        bufferSize_ = cur.bufferFrames;
      }
      if (rateChanged) {
        sampleRate_ = cur.sampleRate;
        appliedRate = true;
      }
    }
    LeaveCriticalSection(&cs_);

    if (bufChanged || rateChanged) {
      saveAsioPanelSettingsToRegistry(cur);
      if (appliedRate && cbs.sampleRateDidChange) {
        cbs.sampleRateDidChange(cur.sampleRate);
      }
      if (cbs.asioMessage &&
          cbs.asioMessage(kAsioMsgSelectorSupported, kAsioMsgResetRequest, nullptr, nullptr) != 0) {
        (void)cbs.asioMessage(kAsioMsgResetRequest, 0, nullptr, nullptr);
      }
    }
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL future(long selector, void* opt) override {
    const int64_t ioFmt = opt ? static_cast<int64_t>(*static_cast<long*>(opt)) : 0;
    const uint32_t action = dxca::generated::peripheral_guards::classifyAsioFutureSelector(
        static_cast<uint32_t>(selector), opt != nullptr, ioFmt);
    if (action == 0u) return kAsioSuccess;
    if (action == 1u) {
      *static_cast<long*>(opt) = 0;  // kASIOPCMFormat
      return kAsioSuccess;
    }
    if (action == 2u) return kAsioInvalidParameter;
    return kAsioNotPresent;
  }

  long DXCA_ASIO_THISCALL outputReady() override {
    outputReadyCount_.fetch_add(1u, std::memory_order_release);
    return kAsioOk;
  }

private:
  void freeBuffersLocked() {
    const auto dispStep = dxca::generated::frontend_math::asioPumpStep(
        pumpState_, pumpActiveBuf_, 5u /*DisposeBuffers*/, pumpHostInCb_, pumpHostBuf_);
    if (dispStep.ok) {
      pumpState_ = static_cast<uint32_t>(dispStep.nextState);
    }
    for (size_t ch = 0u; ch < kMaxInputChannels; ++ch) {
      inBufs_[ch][0].clear();
      inBufs_[ch][1].clear();
      inActive_[ch] = false;
    }
    for (size_t ch = 0u; ch < kMaxOutputChannels; ++ch) {
      outBufs_[ch][0].clear();
      outBufs_[ch][1].clear();
      outActive_[ch] = false;
    }
    activeInputCount_ = 0u;
    activeOutputCount_ = 0u;
    supportsTimeInfo_ = false;
    buffersCreated_ = false;
    callbacks_ = {};
    const auto finStep = dxca::generated::frontend_math::asioPumpStep(
        pumpState_, pumpActiveBuf_, 6u /*FinishDispose*/, pumpHostInCb_, pumpHostBuf_);
    if (finStep.ok) {
      pumpState_ = static_cast<uint32_t>(finStep.nextState);
    }
  }

  void teardownSessionLocked() {
    if (captureStarted_) {
      DxcaCmdCaptureControlPayload cap{};
      cap.action = DXCA_CAPTURE_ACT_STOP;
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cap, sizeof(cap), 1, nullptr);
      captureStarted_ = false;
    }
    if (sessionOpen_) {
      winedxca_submit_packet(DXCA_CMD_VOICE_STOP, voiceId_, nullptr, 0u, 1, nullptr);
      winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, voiceId_, nullptr, 0u, 1, nullptr);
      winedxca_session_close();
      sessionOpen_ = false;
    }
    if (voiceSlotOwned_) {
      freeAsioVoiceSlot(voiceSlot_);
      voiceSlotOwned_ = false;
    }
  }

  void submitOutputBlock(uint32_t bufId, const float* interleavedStereo, uint32_t frames,
                         uint32_t sampleRate, bool ensurePlay) {
    const uint32_t byteSize = frames * 2u * sizeof(float);
    uint32_t poolOff = 0u;
    if (winedxca_alloc_pcm_slice(byteSize, 16u, &poolOff)) {
      uint8_t* base = winedxca_pcm_pool_base();
      if (base) {
        std::memcpy(base + poolOff, interleavedStereo, byteSize);
        DxcaCmdBufferDataPayload bd{};
        bd.bufferId = bufId;
        bd.format = DXCA_FMT_STEREO_F32;
        bd.sampleRate = sampleRate;
        bd.poolOffset = poolOff;
        bd.byteLength = byteSize;
        winedxca_submit_packet(DXCA_CMD_BUFFER_DATA, 0u, &bd, sizeof(bd), 0, nullptr);
      } else {
        winedxca_upload_buffer_sync(bufId, DXCA_FMT_STEREO_F32, sampleRate, interleavedStereo,
                                    byteSize);
      }
    } else {
      winedxca_upload_buffer_sync(bufId, DXCA_FMT_STEREO_F32, sampleRate, interleavedStereo,
                                  byteSize);
    }
    DxcaCmdVoiceBufferPayload vb{bufId, 0u, 0u, 0u, 0u, 0u};
    winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, voiceId_, &vb, sizeof(vb), 0, nullptr);

    if (ensurePlay) {
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
    } else {
      const DxcaSharedCursorSlot* cur = winedxca_get_cursor_slot(voiceId_);
      if (cur && __atomic_load_n(&cur->voiceState, __ATOMIC_RELAXED) == DXCA_VOICE_STOPPED) {
        winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, voiceId_, nullptr, 0u, 1, nullptr);
      }
    }
  }

  void pullCaptureHalf(uint32_t halfIdx, uint32_t frames) {
    for (size_t ch = 0u; ch < kMaxInputChannels; ++ch) {
      if (inActive_[ch]) {
        std::fill(inBufs_[ch][halfIdx].begin(), inBufs_[ch][halfIdx].end(), 0);
      }
    }
    if (activeInputCount_ == 0u) {
      return;
    }
    DxcaSharedCaptureRingHeader* hdr = winedxca_get_capture_ring_hdr();
    const uint8_t* data = winedxca_get_capture_ring_data();
    if (!hdr || !data || hdr->capacityBytes == 0u) {
      return;
    }
    const uint32_t cap = hdr->capacityBytes;
    const uint32_t srcBpf = std::max<uint32_t>(4u, hdr->channels * 2u);
    const uint64_t writeOff = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
    const uint64_t curReadOff = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
    const auto capPlan = dxca::generated::peripheral_guards::planAsioCaptureDrop(
        writeOff, curReadOff, cap, srcBpf, frames);
    const uint64_t readOff = capPlan.alignedReadOff;
    const uint32_t gotFrames = static_cast<uint32_t>(capPlan.gotFrames);
    const uint32_t consumedBytes = static_cast<uint32_t>(capPlan.consumedBytes);
    auto readRingI16 = [data, cap](uint64_t off) noexcept -> int16_t {
      const uint32_t p0 = static_cast<uint32_t>(off % cap);
      const uint32_t p1 = static_cast<uint32_t>((off + 1u) % cap);
      const uint16_t u = static_cast<uint16_t>(data[p0]) | (static_cast<uint16_t>(data[p1]) << 8u);
      return static_cast<int16_t>(u);
    };
    if (gotFrames > 0u && captureF32Scratch_.size() >= static_cast<size_t>(frames) * 2u) {
      std::fill(captureF32Scratch_.begin(), captureF32Scratch_.end(), 0.0f);
      for (uint32_t f = 0u; f < gotFrames; ++f) {
        const uint64_t baseOff = readOff + static_cast<uint64_t>(f) * srcBpf;
        const int16_t sL = readRingI16(baseOff);
        const int16_t sR = readRingI16(baseOff + 2u);
        captureF32Scratch_[f * 2u] = static_cast<float>(sL) / 32768.0f;
        captureF32Scratch_[f * 2u + 1u] = static_cast<float>(sR) / 32768.0f;
      }
      __atomic_store_n(&hdr->readByteOffset, readOff + consumedBytes, __ATOMIC_RELEASE);
      deinterleaveFloat32ToPlanarInt32(captureF32Scratch_.data(),
                                       inActive_[0] ? inBufs_[0][halfIdx].data() : nullptr,
                                       inActive_[1] ? inBufs_[1][halfIdx].data() : nullptr, frames);
    }
  }

  static DWORD WINAPI pumpEntry(LPVOID param) {
    static_cast<DxcaAsioDriver*>(param)->pumpLoop();
    return 0u;
  }

  void pumpLoop() {
    const uint32_t frames = static_cast<uint32_t>(allocatedFrames_);
    if (frames == 0u) {
      return;
    }
    const uint32_t rate = static_cast<uint32_t>(std::lround(sampleRate_));
    const uint32_t blockUs = std::max<uint32_t>(
        500u, static_cast<uint32_t>((static_cast<uint64_t>(frames) * 1000000ull) / rate));

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    (void)winedxca_set_thread_qos(DXCA_THREAD_QOS_REALTIME_AUDIO, 0, blockUs);

    std::vector<float> interleaved(static_cast<size_t>(frames) * 2u, 0.0f);
    // Pre-prime one silent block before starting voice to prevent initial underrun.
    submitOutputBlock(bufferBaseId_, interleaved.data(), frames, rate, true);

    LARGE_INTEGER freqLi{};
    QueryPerformanceFrequency(&freqLi);
    const int64_t qpcFreq = freqLi.QuadPart;
    const double blockTicksD =
        (static_cast<double>(frames) * static_cast<double>(qpcFreq)) / static_cast<double>(rate);

    LARGE_INTEGER startLi{};
    QueryPerformanceCounter(&startLi);
    uint64_t blockSeq = 1ull;
    uint32_t halfIdx = 0u;

    while (!stopReq_.load(std::memory_order_acquire)) {
      const auto swBegin = dxca::generated::frontend_math::asioPumpStep(
          pumpState_, pumpActiveBuf_, 2u /*BeginSwitch*/, pumpHostInCb_, pumpHostBuf_);
      const uint32_t activeHalf = swBegin.ok ? static_cast<uint32_t>(swBegin.nextHostBuf) : halfIdx;
      if (swBegin.ok) {
        pumpActiveBuf_ = static_cast<uint32_t>(swBegin.nextActiveBuf);
        pumpHostInCb_ = swBegin.nextHostInCb;
        pumpHostBuf_ = static_cast<uint32_t>(swBegin.nextHostBuf);
      }

      pullCaptureHalf(activeHalf, frames);

      LARGE_INTEGER nowLi{};
      QueryPerformanceCounter(&nowLi);
      const uint64_t curPos = samplePos_.load(std::memory_order_relaxed);
      AsioTime tInfo{};
      tInfo.timeInfo.speed = 1.0;
      tInfo.timeInfo.systemTime = encodeSplit64(qpcToNs(nowLi.QuadPart, qpcFreq));
      tInfo.timeInfo.samplePosition = encodeSplit64(curPos);
      tInfo.timeInfo.sampleRate = sampleRate_;
      tInfo.timeInfo.flags = kAsioTimeSystemValid | kAsioTimeSamplePosValid |
                             kAsioTimeSampleRateValid | kAsioTimeSpeedValid;

      if (callbacks_.bufferSwitchTimeInfo && (supportsTimeInfo_ || !callbacks_.bufferSwitch)) {
        callbacks_.bufferSwitchTimeInfo(&tInfo, static_cast<long>(activeHalf), 1);
        lastCallbackSysTimeNs_.store(decodeSplit64(tInfo.timeInfo.systemTime),
                                     std::memory_order_relaxed);
      } else if (callbacks_.bufferSwitch) {
        callbacks_.bufferSwitch(static_cast<long>(activeHalf), 1);
      }

      const auto swEnd = dxca::generated::frontend_math::asioPumpStep(
          pumpState_, pumpActiveBuf_, 3u /*EndSwitch*/, pumpHostInCb_, pumpHostBuf_);
      if (swEnd.ok) {
        pumpHostInCb_ = swEnd.nextHostInCb;
      }

      const int32_t* out0 = outActive_[0] ? outBufs_[0][activeHalf].data() : nullptr;
      const int32_t* out1 = outActive_[1] ? outBufs_[1][activeHalf].data() : nullptr;
      if (out0 || out1) {
        interleaveOutputPlanarInt32ToFloat32(out0, out1, interleaved.data(), frames);
      } else {
        std::fill(interleaved.begin(), interleaved.end(), 0.0f);
      }

      const uint32_t bufId = bufferBaseId_ + static_cast<uint32_t>(blockSeq % kAsioBufferPerVoice);
      submitOutputBlock(bufId, interleaved.data(), frames, rate, false);

      samplePos_.fetch_add(frames, std::memory_order_release);
      // After pre-priming block 0 and submitting block 1, pace to (blockSeq) * blockTicksD
      // BEFORE incrementing blockSeq so steady-state keeps exact 1-block headroom (not 2).
      const int64_t nextTarget =
          startLi.QuadPart +
          static_cast<int64_t>(std::llround(static_cast<double>(blockSeq) * blockTicksD));
      ++blockSeq;
      halfIdx ^= 1u;
      for (;;) {
        if (stopReq_.load(std::memory_order_acquire)) {
          break;
        }
        LARGE_INTEGER curLi{};
        QueryPerformanceCounter(&curLi);
        const int64_t remTicks = nextTarget - curLi.QuadPart;
        if (remTicks <= 0) {
          break;
        }
        const double remMs =
            (static_cast<double>(remTicks) * 1000.0) / static_cast<double>(qpcFreq);
        if (remMs > 1.5) {
          Sleep(static_cast<DWORD>(remMs - 1.0));
        } else {
          Sleep(0u);
        }
      }
    }

    (void)winedxca_set_thread_qos(DXCA_THREAD_QOS_DEFAULT, 0, 0u);
  }

  LONG refCount_ = 1;
  std::atomic<bool> destroyClaimed_{false};
  CRITICAL_SECTION cs_{};
  bool initialized_ = false;
  bool buffersCreated_ = false;
  uint32_t pumpState_ = 0u;
  uint32_t pumpActiveBuf_ = 0u;
  bool pumpHostInCb_ = false;
  uint32_t pumpHostBuf_ = 0u;
  bool sessionOpen_ = false;
  bool captureStarted_ = false;
  bool voiceSlotOwned_ = false;
  uint32_t voiceSlot_ = 0u;
  uint32_t voiceId_ = kAsioVoiceBaseId;
  uint32_t bufferBaseId_ = kAsioBufferBaseId;
  bool supportsTimeInfo_ = true;
  double sampleRate_ = 48000.0;
  long preferredBufferSize_ = kPreferredBufferFrames;
  long bufferSize_ = kPreferredBufferFrames;
  long allocatedFrames_ = 0;
  bool stopping_ = false;
  HWND sysHandle_ = nullptr;
  AsioCallbacks callbacks_{};
  char lastErr_[128]{};

  std::array<std::array<std::vector<int32_t>, 2>, kMaxInputChannels> inBufs_{};
  std::array<std::array<std::vector<int32_t>, 2>, kMaxOutputChannels> outBufs_{};
  std::array<bool, kMaxInputChannels> inActive_{};
  std::array<bool, kMaxOutputChannels> outActive_{};
  uint32_t activeInputCount_ = 0u;
  uint32_t activeOutputCount_ = 0u;
  std::vector<float> captureF32Scratch_{};

  std::atomic<bool> running_{false};
  std::atomic<bool> stopReq_{false};
  std::atomic<uint64_t> samplePos_{0ull};
  std::atomic<uint64_t> lastCallbackSysTimeNs_{0ull};
  std::atomic<uint32_t> outputReadyCount_{0u};
  HANDLE pumpThread_ = nullptr;
};

class DxcaAsioClassFactory final : public IClassFactory {
public:
  DxcaAsioClassFactory() { gActiveObjects.fetch_add(1, std::memory_order_relaxed); }
  ~DxcaAsioClassFactory() { gActiveObjects.fetch_sub(1, std::memory_order_relaxed); }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IClassFactory)) {
      *ppv = static_cast<IClassFactory*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) delete this;
    return static_cast<ULONG>(next);
  }
  HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    auto* drv = new (std::nothrow) DxcaAsioDriver();
    if (!drv) return E_OUTOFMEMORY;
    const HRESULT hr = drv->QueryInterface(riid, ppv);
    drv->Release();
    return hr;
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL) override { return S_OK; }

private:
  LONG refCount_ = 1;
};

bool writeRegSz(HKEY root, const wchar_t* subkey, const wchar_t* valName, const wchar_t* val) {
  HKEY hKey = nullptr;
  if (RegCreateKeyExW(root, subkey, 0u, nullptr, 0u, KEY_SET_VALUE, nullptr, &hKey, nullptr) !=
      ERROR_SUCCESS) {
    return false;
  }
  const DWORD bytes = static_cast<DWORD>((std::wcslen(val) + 1u) * sizeof(wchar_t));
  const LSTATUS st =
      RegSetValueExW(hKey, valName, 0u, REG_SZ, reinterpret_cast<const BYTE*>(val), bytes);
  RegCloseKey(hKey);
  return st == ERROR_SUCCESS;
}

}  // namespace

extern "C" {

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    gModuleHandle = hinstDLL;
    DisableThreadLibraryCalls(hinstDLL);
  }
  return TRUE;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
  if (!ppv) return E_POINTER;
  *ppv = nullptr;
  if (!IsEqualGUID(rclsid, kClsidDxcaAsio)) {
    return CLASS_E_CLASSNOTAVAILABLE;
  }
  auto* fac = new (std::nothrow) DxcaAsioClassFactory();
  if (!fac) return E_OUTOFMEMORY;
  const HRESULT hr = fac->QueryInterface(riid, ppv);
  fac->Release();
  return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) {
  return (gActiveObjects.load(std::memory_order_acquire) == 0) ? S_OK : S_FALSE;
}

HRESULT WINAPI DllRegisterServer(void) {
  wchar_t modPath[MAX_PATH] = L"C:\\windows\\system32\\dxcaasio.dll";
  if (gModuleHandle) {
    wchar_t queried[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(gModuleHandle, queried, MAX_PATH);
    if (len > 0u && len < MAX_PATH) {
      wcsncpy(modPath, queried, MAX_PATH - 1u);
      modPath[MAX_PATH - 1u] = L'\0';
    }
  }

  bool ok = true;
  ok &= writeRegSz(HKEY_CLASSES_ROOT, kClsidRegSubkey, nullptr, L"dxca ASIO Driver");
  ok &= writeRegSz(HKEY_CLASSES_ROOT,
                   L"CLSID\\{D9CA4510-7A21-4E8B-9C31-445843410101}\\InprocServer32", nullptr,
                   modPath);
  ok &= writeRegSz(HKEY_CLASSES_ROOT,
                   L"CLSID\\{D9CA4510-7A21-4E8B-9C31-445843410101}\\InprocServer32",
                   L"ThreadingModel", L"Apartment");
  ok &= writeRegSz(HKEY_LOCAL_MACHINE, kAsioRegSubkey, L"CLSID", kClsidStr);
  ok &= writeRegSz(HKEY_LOCAL_MACHINE, kAsioRegSubkey, L"Description", L"dxca CoreAudio ASIO");
  return ok ? S_OK : E_FAIL;
}

HRESULT WINAPI DllUnregisterServer(void) {
  (void)RegDeleteTreeW(HKEY_CLASSES_ROOT, kClsidRegSubkey);
  (void)RegDeleteTreeW(HKEY_LOCAL_MACHINE, kAsioRegSubkey);
  return S_OK;
}

}  // extern "C"
