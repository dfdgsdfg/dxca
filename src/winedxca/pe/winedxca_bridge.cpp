// @formal-binding: F-BRG-1.1, F-BRG-1.2, F-BRG-1.3, F-BRG-1.4 | lean: DxcaCore.ControlRing, DxcaCore.BridgeRoundTrip, DxcaCore.PoolAndQueue, DxcaCore.IdSpace, DxcaCore.SystemGuards | tla: SharedControlRing.tla
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>

#include "dxca/audio_c.h"
#include "config/config_parser.hpp"
#include "config/env.hpp"
#include "generated/system_guards.generated.hpp"
#include "dxca/id_space.h"
#include "protocol/wire_validate.hpp"
#include "dxca/wineunixlib.h"
#include "dxca_bridge_ops.generated.h"
#include "dxca_wine_pe_dispatch.generated.h"
#include "winedxca_bridge_args.h"
#include "winedxca_pe.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using WineInitUnixCallFn = NTSTATUS(WINAPI*)(void);
using WineUnixCallDispatcherFn = NTSTATUS(WINAPI*)(unixlib_handle_t handle, unsigned int code,
                                                   void* args);
using NtQueryVirtualMemoryFn = NTSTATUS(WINAPI*)(HANDLE process, const void* baseAddress,
                                                 ULONG infoClass, void* buffer, SIZE_T size,
                                                 SIZE_T* resultSize);

constexpr ULONG kMemoryWineLoadUnixLib = 1000u;
constexpr uint32_t kControlRingCapBytes = 256u * 1024u;
constexpr uint32_t kCaptureRingCapBytes = 65536u;
constexpr uint32_t kPcmPoolBytes = 16u * 1024u * 1024u;
constexpr uint32_t kCursorSlotCount = DXCA_ID_MAX_VOICES;

struct PeBridgeState {
  CRITICAL_SECTION cs;
  bool csInitialized = false;
  bool bridgeReady = false;
  HMODULE moduleHandle = nullptr;
  WineUnixCallDispatcherFn dispatcher = nullptr;
  unixlib_handle_t unixHandle = 0u;

  std::atomic<bool> configResolved{false};
  bool ttsSocketSynced = false;
  bool sessionOpen = false;
  bool sessionClosing = false;
  bool pcmPoolWrapping = false;
  uint32_t sessionRefCount = 0u;
  uint32_t inFlightPcmSlices = 0u;
  uint64_t sessionGen = 0u;
  uint64_t sessionHandle = 0u;
  DxcaRuntimeConfig config{};
  char soundFontPath[256] = {};
  char ttsVoice[128] = {};
  char ttsIpcSocket[256] = {};
  char hrtfSofaPath[256] = {};
  char headTrackingSocket[256] = {};
  char logPath[256] = {};
  char tapWavPath[256] = {};

  uint8_t* sharedRegion = nullptr;
  SIZE_T sharedRegionBytes = 0u;
  DxcaSharedControlRingHeader* ringHdr = nullptr;
  uint8_t* ringData = nullptr;
  uint8_t* pcmPool = nullptr;
  DxcaSharedCursorSlot* cursorTable = nullptr;
  DxcaSharedCaptureRingHeader* captureRingHdr = nullptr;
  uint8_t* captureRingData = nullptr;

  uint32_t pcmPoolCursor = 0u;
  uint64_t pcmPoolEpoch = 0u;
  uint32_t nextPacketSeq = 1u;
  uint64_t nextSyncSeq = 1u;

  std::atomic<uint64_t> unixCalls{0u};
  std::atomic<uint64_t> packetsSent{0u};
  std::atomic<uint64_t> doorbellWakes{0u};
  std::atomic<uint64_t> cursorPolls{0u};
  std::atomic<uint64_t> ringStalls{0u};
  std::atomic<uint64_t> coalescedCount{0u};

  HANDLE focusStopEvent = nullptr;
  HANDLE focusThread = nullptr;
};

PeBridgeState gState{};

using GetForegroundWindowFn = HWND(WINAPI*)(void);
using GetWindowThreadProcessIdFn = DWORD(WINAPI*)(HWND, LPDWORD);

uint32_t computeFocusAttenMilli(bool muteEnabled, uint32_t bgVolumeMilli, bool hasOwnedWindow,
                                bool isForeground) noexcept {
  return dxca::generated::system_guards::computeFocusAttenMilli(muteEnabled, bgVolumeMilli,
                                                                hasOwnedWindow, isForeground);
}

DWORD WINAPI focusWatcherProc(LPVOID) {
  HANDLE stopEv = gState.focusStopEvent;
  DxcaSharedControlRingHeader* hdr = gState.ringHdr;
  const uint32_t bgMilli = gState.config.bgVolumeMilli;
  if (!stopEv || !hdr) {
    return 0u;
  }

  const DWORD selfPid = GetCurrentProcessId();
  bool hasOwnedWindow = false;
  GetForegroundWindowFn getFg = nullptr;
  GetWindowThreadProcessIdFn getWinPid = nullptr;

  while (WaitForSingleObject(stopEv, 100u) == WAIT_TIMEOUT) {
    if (!getFg || !getWinPid) {
      if (HMODULE u32 = GetModuleHandleA("user32.dll")) {
        getFg = reinterpret_cast<GetForegroundWindowFn>(
            reinterpret_cast<void*>(GetProcAddress(u32, "GetForegroundWindow")));
        getWinPid = reinterpret_cast<GetWindowThreadProcessIdFn>(
            reinterpret_cast<void*>(GetProcAddress(u32, "GetWindowThreadProcessId")));
      }
    }
    if (!getFg || !getWinPid) {
      continue;
    }
    HWND fg = getFg();
    DWORD fgPid = 0u;
    if (fg) {
      (void)getWinPid(fg, &fgPid);
    }
    const bool isFg = (fg != nullptr && fgPid == selfPid);
    if (isFg) {
      hasOwnedWindow = true;
    }
    const uint32_t atten = computeFocusAttenMilli(true, bgMilli, hasOwnedWindow, isFg);
    __atomic_store_n(&hdr->focusAttenMilli, atten, __ATOMIC_RELEASE);
  }
  return 0u;
}

void stopFocusWatcherRelocking() {
  HANDLE th = gState.focusThread;
  HANDLE ev = gState.focusStopEvent;
  gState.focusThread = nullptr;
  gState.focusStopEvent = nullptr;
  if (gState.ringHdr) {
    __atomic_store_n(&gState.ringHdr->focusAttenMilli, 0u, __ATOMIC_RELEASE);
  }
  if (!th && !ev) {
    return;
  }
  LeaveCriticalSection(&gState.cs);
  if (ev) {
    SetEvent(ev);
  }
  if (th) {
    // Wait indefinitely so focusWatcherProc cannot write focusAttenMilli after VirtualFree.
    WaitForSingleObject(th, INFINITE);
    CloseHandle(th);
  }
  if (ev) {
    CloseHandle(ev);
  }
  EnterCriticalSection(&gState.cs);
}

void bridgeLogLevel(uint32_t minLevel, const char* fmt, ...) {
  if (gState.configResolved.load(std::memory_order_acquire) && gState.config.logLevel < minLevel) {
    return;
  }
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (gState.logPath[0] != '\0') {
    if (std::FILE* fp = std::fopen(gState.logPath, "ab")) {
      std::fprintf(fp, "[winedxca] %s\n", buf);
      std::fclose(fp);
    }
  }
  std::fprintf(stderr, "[winedxca] %s\n", buf);
}

void bridgeLog(const char* fmt, ...) {
  if (gState.configResolved.load(std::memory_order_acquire) && gState.config.logLevel == 0u) {
    return;
  }
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  if (gState.logPath[0] != '\0') {
    if (std::FILE* fp = std::fopen(gState.logPath, "ab")) {
      std::fprintf(fp, "[winedxca] %s\n", buf);
      std::fclose(fp);
    }
  }
  std::fprintf(stderr, "[winedxca] %s\n", buf);
}

void initConfigCold() {
  char exePath[512] = {};
  (void)GetModuleFileNameA(nullptr, exePath, sizeof(exePath));
  const char* userCfgRoot = dxca::config::getenvNonEmpty("APPDATA");
  if (!userCfgRoot) {
    userCfgRoot = dxca::config::getenvNonEmpty("USERPROFILE");
  }
  if (!userCfgRoot) {
    userCfgRoot = dxca::config::getenvNonEmpty("HOME");
  }
  dxca::config::ProcessEnvLookup env{};
  dxca::config::ResolvedConfig resolved =
      dxca::config::resolveRuntimeConfig(exePath, userCfgRoot ? userCfgRoot : "", env);

  gState.config = resolved.pod;
  // Clamp runtime mixer voices to active MixerRt slot capacity (DXCA_ID_MAX_VOICES).
  if (gState.config.maxVoices > DXCA_ID_MAX_VOICES) {
    gState.config.maxVoices = DXCA_ID_MAX_VOICES;
  }
  dxca::config::copyStrBounded(gState.soundFontPath, sizeof(gState.soundFontPath),
                               resolved.soundFontPath);
  dxca::config::copyStrBounded(gState.ttsVoice, sizeof(gState.ttsVoice), resolved.ttsVoice);
  dxca::config::copyStrBounded(gState.ttsIpcSocket, sizeof(gState.ttsIpcSocket),
                               resolved.ttsIpcSocket);
  dxca::config::copyStrBounded(gState.hrtfSofaPath, sizeof(gState.hrtfSofaPath),
                               resolved.hrtfSofaPath);
  dxca::config::copyStrBounded(gState.headTrackingSocket, sizeof(gState.headTrackingSocket),
                               resolved.headTrackingSocket);
  dxca::config::copyStrBounded(gState.logPath, sizeof(gState.logPath), resolved.logPath);
  dxca::config::copyStrBounded(gState.tapWavPath, sizeof(gState.tapWavPath), resolved.tapWavPath);
  gState.configResolved.store(true, std::memory_order_release);

  for (const auto& w : resolved.warnings) {
    bridgeLogLevel(2u, "%s", w.c_str());
  }
  if (!resolved.sourceFile.empty()) {
    bridgeLogLevel(3u, "loaded config from %s", resolved.sourceFile.c_str());
  }
}

NTSTATUS callUnix(uint32_t op, void* args) {
  if (!gState.bridgeReady || !gState.dispatcher || !gState.unixHandle) {
    return DXCA_STATUS_NOT_SUPPORTED;
  }
  gState.unixCalls.fetch_add(1u, std::memory_order_relaxed);
  return gState.dispatcher(gState.unixHandle, op, args);
}

void ringDoorbellUnixLocked(uint32_t reason) {
  DxcaArgsRingDoorbell args{};
  args.session = gState.sessionHandle;
  args.wakeReason = reason;
  gState.doorbellWakes.fetch_add(1u, std::memory_order_relaxed);
  (void)dxcaBridgeCallRingDoorbell(callUnix, &args);
}

int32_t submitPacketLocked(uint16_t opcode, uint32_t voiceId, const void* payload,
                           uint32_t payloadBytes, int32_t structural, uint32_t* outSeqId,
                           uint64_t* outAssignedSyncSeq = nullptr) {
  if (!gState.sessionOpen || !gState.ringHdr || !gState.ringData) {
    return 0;
  }
  if (!dxca::generated::system_guards::validateBridgePacketPayload(payloadBytes, 256u)) {
    return 0;
  }

  const uint32_t mask = kControlRingCapBytes - 1u;
  uint64_t w = __atomic_load_n(&gState.ringHdr->writeOffset, __ATOMIC_RELAXED);

  const uint64_t genStart = gState.sessionGen;
  for (uint32_t attempt = 0u; attempt < 20000u; ++attempt) {
    const uint64_t r = __atomic_load_n(&gState.ringHdr->readOffset, __ATOMIC_ACQUIRE);
    const auto plan = dxca::protocol::planPeControlWrite(kControlRingCapBytes, r, w, payloadBytes);

    if (plan.ok) {
      if (plan.mode == dxca::protocol::PeWriteMode::WrapNop) {
        DxcaControlPacketHeader nop{};
        nop.opcode = DXCA_CMD_NOP;
        nop.payloadBytes = plan.nopPayloadBytes;
        std::memcpy(&gState.ringData[w & mask], &nop, sizeof(nop));
      }

      const uint32_t seq = gState.nextPacketSeq++;
      DxcaControlPacketHeader pkt{};
      pkt.opcode = opcode;
      pkt.flags = structural ? 1u : 0u;
      pkt.payloadBytes = payloadBytes;
      pkt.voiceId = voiceId;
      pkt.sequenceId = seq;

      std::memcpy(&gState.ringData[plan.pktRingPos], &pkt, sizeof(pkt));
      if (opcode == DXCA_CMD_FLUSH_SYNC && outAssignedSyncSeq != nullptr &&
          payloadBytes == sizeof(DxcaCmdFlushSyncPayload)) {
        // Assign flush syncSeq strictly at ring-insertion time so stalled flushers never enqueue
        // out-of-order sequence numbers.
        const uint64_t assignedSeq = gState.nextSyncSeq++;
        DxcaCmdFlushSyncPayload flushP{assignedSeq};
        std::memcpy(&gState.ringData[plan.pktRingPos + sizeof(pkt)], &flushP, sizeof(flushP));
        *outAssignedSyncSeq = assignedSeq;
      } else if (payload && payloadBytes > 0u) {
        std::memcpy(&gState.ringData[plan.pktRingPos + sizeof(pkt)], payload, payloadBytes);
      }

      __atomic_store_n(&gState.ringHdr->writeOffset, plan.nextWrite, __ATOMIC_SEQ_CST);
      gState.packetsSent.fetch_add(1u, std::memory_order_relaxed);

      if (outSeqId) {
        *outSeqId = seq;
      }

      const uint32_t state = __atomic_load_n(&gState.ringHdr->doorbellState, __ATOMIC_SEQ_CST);
      if (state != DXCA_DOORBELL_AWAKE) {
        ringDoorbellUnixLocked(1u);
      }
      return 1;
    }

    gState.ringStalls.fetch_add(1u, std::memory_order_relaxed);
    ringDoorbellUnixLocked(2u);
    LeaveCriticalSection(&gState.cs);
    Sleep(attempt < 50u ? 0u : 1u);
    EnterCriticalSection(&gState.cs);
    if (!gState.sessionOpen || gState.sessionGen != genStart || !gState.ringHdr ||
        !gState.ringData) {
      return 0;
    }
    w = __atomic_load_n(&gState.ringHdr->writeOffset, __ATOMIC_RELAXED);
  }

  return 0;
}

bool flushSyncLocked() {
  if (!gState.sessionOpen || !gState.ringHdr) {
    return false;
  }
  uint64_t targetSeq = 0u;
  DxcaCmdFlushSyncPayload placeholder{0u};
  if (!submitPacketLocked(DXCA_CMD_FLUSH_SYNC, 0u, &placeholder, sizeof(placeholder), 1, nullptr,
                          &targetSeq)) {
    return false;
  }
  ringDoorbellUnixLocked(3u);

  const uint64_t genStart = gState.sessionGen;
  for (uint32_t spin = 0u; spin < 50000u; ++spin) {
    const uint64_t done = __atomic_load_n(&gState.ringHdr->completedSyncSeq, __ATOMIC_ACQUIRE);
    if (done >= targetSeq) {
      return true;
    }
    LeaveCriticalSection(&gState.cs);
    Sleep(spin < 100u ? 0u : 1u);
    EnterCriticalSection(&gState.cs);
    if (!gState.sessionOpen || gState.sessionGen != genStart || !gState.ringHdr) {
      return false;
    }
  }
  return false;
}

void cleanupSessionResourcesLocked() {
  if (gState.sessionOpen && gState.sessionHandle != 0u) {
    DxcaArgsSessionDestroy args{};
    args.session = gState.sessionHandle;
    (void)dxcaBridgeCallSessionDestroy(callUnix, &args);
    gState.sessionHandle = 0u;
    gState.sessionOpen = false;
  }
  if (gState.sharedRegion) {
    VirtualFree(gState.sharedRegion, 0u, MEM_RELEASE);
    gState.sharedRegion = nullptr;
    gState.sharedRegionBytes = 0u;
    gState.ringHdr = nullptr;
    gState.ringData = nullptr;
    gState.pcmPool = nullptr;
    gState.cursorTable = nullptr;
    gState.captureRingHdr = nullptr;
    gState.captureRingData = nullptr;
  }
}

}  // namespace

extern "C" {

int winedxca_pe_attach(HINSTANCE instance) {
  if (!gState.csInitialized) {
    InitializeCriticalSection(&gState.cs);
    gState.csInitialized = true;
  }
  gState.moduleHandle = instance;

  HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
  if (!ntdll) {
    bridgeLog("ntdll.dll not found");
    return 0;
  }

  auto initUnixCall =
      reinterpret_cast<WineInitUnixCallFn>(GetProcAddress(ntdll, "__wine_init_unix_call"));
  if (initUnixCall) {
    (void)initUnixCall();
  }

  auto* dispatcherVar = reinterpret_cast<WineUnixCallDispatcherFn*>(
      GetProcAddress(ntdll, "__wine_unix_call_dispatcher"));
  auto ntQueryVirtualMemory =
      reinterpret_cast<NtQueryVirtualMemoryFn>(GetProcAddress(ntdll, "NtQueryVirtualMemory"));
  if (!dispatcherVar || !*dispatcherVar || !ntQueryVirtualMemory) {
    bridgeLog("missing wine unix call dispatcher or NtQueryVirtualMemory");
    return 0;
  }
  gState.dispatcher = *dispatcherVar;

  unixlib_handle_t handle = 0u;
  const NTSTATUS status = ntQueryVirtualMemory(
      GetCurrentProcess(), instance, kMemoryWineLoadUnixLib, &handle, sizeof(handle), nullptr);
  if (status != DXCA_STATUS_SUCCESS || handle == 0u) {
    bridgeLog("unixlib load failed status=0x%08lx handle=0x%llx",
              static_cast<unsigned long>(status), static_cast<unsigned long long>(handle));
    return 0;
  }
  gState.unixHandle = handle;
  gState.bridgeReady = true;

  DxcaArgsHandshake hs{};
  hs.clientInfo.abiHash = DXCA_WINEDXCA_CALL_ABI_HASH;
  hs.clientInfo.abiVersion = DXCA_ABI_VERSION;
  const NTSTATUS hsStatus = dxcaBridgeCallHandshake(callUnix, &hs);
  if (hsStatus != DXCA_STATUS_SUCCESS || hs.result != 0) {
    bridgeLog("abi-hash handshake failed ntstatus=0x%08lx result=%d serverHash=0x%llx",
              static_cast<unsigned long>(hsStatus), hs.result,
              static_cast<unsigned long long>(hs.serverInfo.abiHash));
    gState.bridgeReady = false;
    return 0;
  }

  initConfigCold();
  return 1;
}

void winedxca_pe_detach(int processTerminating) {
  if (!gState.csInitialized) {
    return;
  }
  // Never block on worker threads or acquire cross-thread locks during process teardown
  // (DLL_PROCESS_DETACH under PE loader lock): OS reclaims threads and mappings safely.
  if (processTerminating != 0) {
    if (gState.focusStopEvent) {
      SetEvent(gState.focusStopEvent);
    }
    return;
  }
  // On explicit FreeLibrary, never block under the PE loader lock. If focusThread is still
  // present (not already joined by winedxca_session_close), signal stop and check exit code
  // without waiting; never call VirtualFree(sharedRegion) while the thread may still write it.
  bool focusThreadStillAlive = false;
  if (gState.focusStopEvent) {
    SetEvent(gState.focusStopEvent);
  }
  if (gState.focusThread) {
    DWORD exitCode = STILL_ACTIVE;
    if (GetExitCodeThread(gState.focusThread, &exitCode) && exitCode != STILL_ACTIVE) {
      CloseHandle(gState.focusThread);
      gState.focusThread = nullptr;
      if (gState.focusStopEvent) {
        CloseHandle(gState.focusStopEvent);
        gState.focusStopEvent = nullptr;
      }
    } else {
      focusThreadStillAlive = true;
    }
  } else if (gState.focusStopEvent) {
    CloseHandle(gState.focusStopEvent);
    gState.focusStopEvent = nullptr;
  }
  if (TryEnterCriticalSection(&gState.cs)) {
    if (gState.config.metricsEnabled && gState.sessionOpen) {
      LeaveCriticalSection(&gState.cs);
      winedxca_report_metrics();
      EnterCriticalSection(&gState.cs);
    }
    if (!focusThreadStillAlive) {
      cleanupSessionResourcesLocked();
    } else {
      // Tear down Unix session handle safely without unmapping sharedRegion while worker exits.
      if (gState.sessionOpen && gState.sessionHandle != 0u) {
        DxcaArgsSessionDestroy args{};
        args.session = gState.sessionHandle;
        (void)dxcaBridgeCallSessionDestroy(callUnix, &args);
        gState.sessionHandle = 0u;
        gState.sessionOpen = false;
      }
    }
    gState.sessionRefCount = 0u;
    LeaveCriticalSection(&gState.cs);
    if (!focusThreadStillAlive) {
      DeleteCriticalSection(&gState.cs);
      gState.csInitialized = false;
    }
  }
}

int32_t winedxca_session_open(void) {
  if (!gState.bridgeReady) {
    return 0;
  }
  EnterCriticalSection(&gState.cs);
  // Wait for any in-progress teardown (including focusWatcherProc join) before opening/reusing.
  while (gState.sessionClosing) {
    LeaveCriticalSection(&gState.cs);
    Sleep(1u);
    EnterCriticalSection(&gState.cs);
  }
  const auto openStep = dxca::generated::system_guards::stepBridgeSessionRef(
      gState.sessionRefCount, gState.sessionOpen, true);
  if (!openStep.shouldCreate) {
    gState.sessionRefCount = static_cast<uint32_t>(openStep.nextRef);
    LeaveCriticalSection(&gState.cs);
    return 1;
  }

  initConfigCold();

  const SIZE_T ringBytes = sizeof(DxcaSharedControlRingHeader) + kControlRingCapBytes;
  const SIZE_T cursorBytes = kCursorSlotCount * sizeof(DxcaSharedCursorSlot);
  const SIZE_T captureBytes = sizeof(DxcaSharedCaptureRingHeader) + kCaptureRingCapBytes;
  const SIZE_T totalBytes = ringBytes + cursorBytes + captureBytes + kPcmPoolBytes;

  auto* region = static_cast<uint8_t*>(
      VirtualAlloc(nullptr, totalBytes, MEM_COMMIT | MEM_RESERVE | MEM_TOP_DOWN, PAGE_READWRITE));
  if (!region) {
    region = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, totalBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  }
  if (!region) {
    LeaveCriticalSection(&gState.cs);
    return 0;
  }
  std::memset(region, 0, totalBytes);

  gState.sharedRegion = region;
  gState.sharedRegionBytes = totalBytes;
  gState.ringHdr = reinterpret_cast<DxcaSharedControlRingHeader*>(region);
  gState.ringData = region + sizeof(DxcaSharedControlRingHeader);
  gState.cursorTable = reinterpret_cast<DxcaSharedCursorSlot*>(region + ringBytes);
  gState.captureRingHdr =
      reinterpret_cast<DxcaSharedCaptureRingHeader*>(region + ringBytes + cursorBytes);
  gState.captureRingData = region + ringBytes + cursorBytes + sizeof(DxcaSharedCaptureRingHeader);
  gState.pcmPool = region + ringBytes + cursorBytes + captureBytes;
  gState.pcmPoolCursor = 0u;
  gState.pcmPoolEpoch = 0u;
  gState.inFlightPcmSlices = 0u;
  gState.nextPacketSeq = 1u;
  gState.nextSyncSeq = 1u;

  gState.ringHdr->magic = DXCA_CONTROL_RING_MAGIC;
  gState.ringHdr->abiVersion = DXCA_ABI_VERSION;
  gState.ringHdr->capacityBytes = kControlRingCapBytes;
  gState.ringHdr->doorbellState = DXCA_DOORBELL_AWAKE;

  gState.captureRingHdr->magic = DXCA_CAPTURE_RING_MAGIC;
  gState.captureRingHdr->capacityBytes = kCaptureRingCapBytes;
  gState.captureRingHdr->sampleRate = 48000u;
  gState.captureRingHdr->channels = 1u;
  gState.captureRingHdr->sampleFormat = DXCA_FMT_MONO16;

  DxcaArgsSessionCreate args{};
  args.desc.config = gState.config;
  args.desc.controlRingAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(gState.ringHdr));
  args.desc.pcmPoolAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(gState.pcmPool));
  args.desc.cursorTableAddr =
      static_cast<uint64_t>(reinterpret_cast<uintptr_t>(gState.cursorTable));
  args.desc.captureRingAddr =
      static_cast<uint64_t>(reinterpret_cast<uintptr_t>(gState.captureRingHdr));
  args.desc.controlRingBytes = static_cast<uint32_t>(ringBytes);
  args.desc.pcmPoolBytes = kPcmPoolBytes;
  args.desc.cursorSlotCount = kCursorSlotCount;
  args.desc.captureRingBytes = static_cast<uint32_t>(captureBytes);
  std::memcpy(args.desc.tapWavPathUtf8, gState.tapWavPath, sizeof(args.desc.tapWavPathUtf8));
  std::memcpy(args.desc.hrtfSofaPathUtf8, gState.hrtfSofaPath, sizeof(args.desc.hrtfSofaPathUtf8));
  std::memcpy(args.desc.headTrackingSocketUtf8, gState.headTrackingSocket,
              sizeof(args.desc.headTrackingSocketUtf8));

  const NTSTATUS status = dxcaBridgeCallSessionCreate(callUnix, &args);
  if (status != DXCA_STATUS_SUCCESS || args.result != 0 || args.outSession == 0u) {
    cleanupSessionResourcesLocked();
    LeaveCriticalSection(&gState.cs);
    bridgeLog("session create failed status=0x%08lx result=%d", static_cast<unsigned long>(status),
              args.result);
    return 0;
  }

  gState.sessionHandle = args.outSession;
  gState.sessionOpen = true;
  ++gState.sessionGen;
  gState.pcmPoolWrapping = false;
  gState.sessionRefCount = static_cast<uint32_t>(openStep.nextRef);
  if (gState.config.muteOnFocusLost != 0u) {
    gState.focusStopEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    if (gState.focusStopEvent) {
      // Pin winedxca.dll before spawning focusWatcherProc so an ungraceful FreeLibrary cannot
      // unmap the code pages while the watcher thread is sleeping in WaitForSingleObject.
      HMODULE pinnedMod = nullptr;
      (void)GetModuleHandleExW(
          GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
          reinterpret_cast<LPCWSTR>(&focusWatcherProc), &pinnedMod);
      gState.focusThread = CreateThread(nullptr, 0u, &focusWatcherProc, nullptr, 0u, nullptr);
      if (!gState.focusThread) {
        CloseHandle(gState.focusStopEvent);
        gState.focusStopEvent = nullptr;
      }
    }
  }
  LeaveCriticalSection(&gState.cs);
  return 1;
}

void winedxca_session_close(void) {
  if (!gState.csInitialized) {
    return;
  }
  EnterCriticalSection(&gState.cs);
  while (gState.sessionClosing) {
    LeaveCriticalSection(&gState.cs);
    Sleep(1u);
    EnterCriticalSection(&gState.cs);
  }
  const auto closeStep = dxca::generated::system_guards::stepBridgeSessionRef(
      gState.sessionRefCount, gState.sessionOpen, false);
  gState.sessionRefCount = static_cast<uint32_t>(closeStep.nextRef);
  if (closeStep.shouldDestroy) {
    gState.sessionClosing = true;
    if (gState.config.metricsEnabled) {
      LeaveCriticalSection(&gState.cs);
      winedxca_report_metrics();
      EnterCriticalSection(&gState.cs);
    }
    stopFocusWatcherRelocking();
    if (gState.sessionRefCount == 0u && gState.sessionOpen) {
      cleanupSessionResourcesLocked();
    }
    gState.sessionClosing = false;
  }
  LeaveCriticalSection(&gState.cs);
}

int32_t winedxca_submit_packet(uint16_t opcode, uint32_t voiceId, const void* payload,
                               uint32_t payloadBytes, int32_t structural, uint32_t* outSequenceId) {
  if (!gState.csInitialized) {
    return 0;
  }
  EnterCriticalSection(&gState.cs);
  const int32_t ok =
      submitPacketLocked(opcode, voiceId, payload, payloadBytes, structural, outSequenceId);
  bool consumesPcmSlice = false;
  if (opcode == DXCA_CMD_BUFFER_DATA && payload &&
      payloadBytes >= sizeof(DxcaCmdBufferDataPayload)) {
    consumesPcmSlice = reinterpret_cast<const DxcaCmdBufferDataPayload*>(payload)->byteLength > 0u;
  } else if (opcode == DXCA_CMD_BUFFER_PATCH && payload &&
             payloadBytes >= sizeof(DxcaCmdBufferPatchPayload)) {
    consumesPcmSlice = reinterpret_cast<const DxcaCmdBufferPatchPayload*>(payload)->byteLength > 0u;
  }
  if (consumesPcmSlice && gState.inFlightPcmSlices > 0u) {
    --gState.inFlightPcmSlices;
  }
  if (ok != 0 && !gState.config.asyncSubmitEnabled && opcode != DXCA_CMD_NOP) {
    (void)flushSyncLocked();
  }
  LeaveCriticalSection(&gState.cs);
  return ok;
}

int32_t winedxca_alloc_pcm_slice(uint32_t byteSize, uint32_t alignment, uint32_t* outPoolOffset) {
  if (!gState.csInitialized || !outPoolOffset || byteSize == 0u) {
    return 0;
  }
  EnterCriticalSection(&gState.cs);
  for (uint32_t attempt = 0u; attempt < 4u; ++attempt) {
    // Wait for any in-progress wrap/flush to finish before checking space, preventing a
    // concurrent non-wrapping allocator from grabbing a slice while flushSyncLocked drops cs.
    for (uint32_t wrapSpin = 0u; wrapSpin < 5000u && gState.pcmPoolWrapping; ++wrapSpin) {
      LeaveCriticalSection(&gState.cs);
      Sleep(wrapSpin < 50u ? 0u : 1u);
      EnterCriticalSection(&gState.cs);
    }
    if (gState.pcmPoolWrapping || !gState.sessionOpen || !gState.pcmPool) {
      LeaveCriticalSection(&gState.cs);
      return 0;
    }
    const auto plan =
        dxca::protocol::planPcmPoolAlloc(kPcmPoolBytes, gState.pcmPoolCursor, byteSize, alignment);
    if (!plan.ok) {
      LeaveCriticalSection(&gState.cs);
      return 0;
    }
    if (!plan.needsFlush) {
      gState.pcmPoolCursor = plan.nextCursor;
      ++gState.inFlightPcmSlices;
      *outPoolOffset = plan.offset;
      LeaveCriticalSection(&gState.cs);
      return 1;
    }
    // Block all other pool allocators while draining in-flight slices and flushing to Unix.
    gState.pcmPoolWrapping = true;
    const uint64_t genStart = gState.sessionGen;
    for (uint32_t waitSpin = 0u; waitSpin < 5000u && gState.inFlightPcmSlices > 0u; ++waitSpin) {
      LeaveCriticalSection(&gState.cs);
      Sleep(waitSpin < 50u ? 0u : 1u);
      EnterCriticalSection(&gState.cs);
      if (!gState.sessionOpen || gState.sessionGen != genStart || !gState.pcmPool) {
        gState.pcmPoolWrapping = false;
        LeaveCriticalSection(&gState.cs);
        return 0;
      }
    }
    if (gState.inFlightPcmSlices > 0u) {
      // Never wrap over still-in-flight slices; caller will use its sync upload fallback.
      gState.pcmPoolWrapping = false;
      LeaveCriticalSection(&gState.cs);
      return 0;
    }
    const uint64_t epochBefore = gState.pcmPoolEpoch;
    const bool flushed = flushSyncLocked();
    if (!flushed || !gState.sessionOpen || gState.sessionGen != genStart || !gState.pcmPool) {
      gState.pcmPoolWrapping = false;
      LeaveCriticalSection(&gState.cs);
      return 0;
    }
    if (gState.pcmPoolEpoch == epochBefore) {
      gState.pcmPoolCursor = 0u;
      ++gState.pcmPoolEpoch;
    }
    gState.pcmPoolWrapping = false;
  }
  LeaveCriticalSection(&gState.cs);
  return 0;
}

int32_t winedxca_upload_buffer_sync(uint32_t bufferId, uint32_t format, uint32_t sampleRate,
                                    const void* data, uint32_t byteSize) {
  constexpr uint32_t kMaxSyncUploadBytes = 64u * 1024u * 1024u;
  if (!gState.csInitialized || !dxca::generated::system_guards::validateBridgeSyncUpload(
                                   true, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(data)),
                                   byteSize, kMaxSyncUploadBytes)) {
    return 0;
  }
  EnterCriticalSection(&gState.cs);
  if (!gState.sessionOpen) {
    LeaveCriticalSection(&gState.cs);
    return 0;
  }
  // Preserve ordering with prior queued control commands before bypassing the ring.
  if (!flushSyncLocked() || !gState.sessionOpen) {
    LeaveCriticalSection(&gState.cs);
    return 0;
  }
  DxcaArgsBufferUploadSync args{};
  args.desc.sessionHandle = gState.sessionHandle;
  args.desc.peDataAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(data));
  args.desc.bufferId = bufferId;
  args.desc.format = format;
  args.desc.sampleRate = sampleRate;
  args.desc.byteSize = byteSize;
  const NTSTATUS status = dxcaBridgeCallBufferUploadSync(callUnix, &args);
  LeaveCriticalSection(&gState.cs);
  return (status == DXCA_STATUS_SUCCESS && args.result == 0) ? 1 : 0;
}

void winedxca_flush_sync(void) {
  if (!gState.csInitialized) {
    return;
  }
  EnterCriticalSection(&gState.cs);
  (void)flushSyncLocked();
  LeaveCriticalSection(&gState.cs);
}

const DxcaSharedCursorSlot* winedxca_get_cursor_slot(uint32_t voiceId) {
  if (!gState.sessionOpen || !gState.cursorTable || voiceId >= kCursorSlotCount) {
    return nullptr;
  }
  return &gState.cursorTable[voiceId];
}

const DxcaRuntimeConfig* winedxca_get_config(void) {
  return &gState.config;
}

void winedxca_inc_cursor_poll(void) {
  gState.cursorPolls.fetch_add(1u, std::memory_order_relaxed);
}

void winedxca_inc_coalesced(void) {
  gState.coalescedCount.fetch_add(1u, std::memory_order_relaxed);
}

void winedxca_report_metrics(void) {
  bool isOpen = false;
  uint64_t handle = 0u;
  if (gState.csInitialized) {
    EnterCriticalSection(&gState.cs);
    isOpen = gState.sessionOpen;
    handle = gState.sessionHandle;
    LeaveCriticalSection(&gState.cs);
  }
  DxcaArgsSessionGetMetrics args{};
  args.inOutMetrics.sessionHandle = handle;
  if (isOpen) {
    (void)dxcaBridgeCallSessionGetMetrics(callUnix, &args);
  }
  const auto& c = args.inOutMetrics.counters;
  std::fprintf(
      stderr,
      "[dxca-metrics] bridge_unix_calls=%llu ring_packets_sent=%llu "
      "doorbell_wakes=%llu cursor_atomic_polls=%llu rt_underruns=%llu "
      "epoch_reclaimed_slabs=%llu control_ring_stalls=%llu control_ring_coalesced=%llu\n",
      static_cast<unsigned long long>(gState.unixCalls.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(gState.packetsSent.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(gState.doorbellWakes.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(gState.cursorPolls.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(c.rt_underruns),
      static_cast<unsigned long long>(c.epoch_reclaimed_slabs),
      static_cast<unsigned long long>(gState.ringStalls.load(std::memory_order_relaxed)),
      static_cast<unsigned long long>(gState.coalescedCount.load(std::memory_order_relaxed)));
}

int32_t winedxca_enumerate_device(uint32_t isCapture, uint32_t index, char* outName, uint32_t cap) {
  if (!gState.bridgeReady || !outName || cap == 0u) {
    return 0;
  }
  DxcaArgsDeviceEnumerate args{};
  args.isCapture = isCapture;
  args.index = index;
  const NTSTATUS status = dxcaBridgeCallDeviceEnumerate(callUnix, &args);
  if (status != DXCA_STATUS_SUCCESS || args.result != 0) {
    return 0;
  }
  std::snprintf(outName, cap, "%s", args.outInfo.nameUtf8);
  return 1;
}

DxcaSharedCaptureRingHeader* winedxca_get_capture_ring_hdr(void) {
  return gState.sessionOpen ? gState.captureRingHdr : nullptr;
}

const uint8_t* winedxca_get_capture_ring_data(void) {
  return gState.sessionOpen ? gState.captureRingData : nullptr;
}

uint64_t winedxca_get_pe_unix_call_count(void) {
  return gState.unixCalls.load(std::memory_order_acquire);
}

static void ensureConfigAndTtsSocketSynced() {
  if (!gState.csInitialized) {
    return;
  }
  if (!gState.configResolved.load(std::memory_order_acquire)) {
    EnterCriticalSection(&gState.cs);
    if (!gState.configResolved.load(std::memory_order_relaxed)) {
      initConfigCold();
    }
    LeaveCriticalSection(&gState.cs);
  }
  EnterCriticalSection(&gState.cs);
  if (!gState.ttsSocketSynced && gState.ttsIpcSocket[0] != '\0') {
    DxcaArgsTtsCommand sockArgs{};
    sockArgs.cmd.action = DXCA_TTS_ACT_SET_IPC_SOCKET;
    sockArgs.cmd.peTextAddr =
        static_cast<uint64_t>(reinterpret_cast<uintptr_t>(gState.ttsIpcSocket));
    sockArgs.cmd.textBytes = static_cast<uint32_t>(std::strlen(gState.ttsIpcSocket));
    (void)dxcaBridgeCallTtsCommand(callUnix, &sockArgs);
    gState.ttsSocketSynced = true;
  }
  LeaveCriticalSection(&gState.cs);
}

int32_t winedxca_midi_command(uint32_t action, uint32_t shortMsg, const void* data,
                              uint32_t dataBytes, uint32_t* outValue) {
  if (!gState.bridgeReady) {
    return 0;
  }
  ensureConfigAndTtsSocketSynced();
  DxcaArgsMidiCommand args{};
  args.cmd.action = action;
  args.cmd.shortMsg = shortMsg;
  args.cmd.peDataAddr = data ? static_cast<uint64_t>(reinterpret_cast<uintptr_t>(data)) : 0u;
  args.cmd.dataBytes = dataBytes;
  if (action == DXCA_MIDI_ACT_OPEN) {
    args.cmd.shortMsg = gState.config.midiSynthEnabled ? 1u : 2u;
    args.cmd.gainCentiDb = gState.config.midiGainCentiDb;
    args.cmd.flags = gState.config.soundFontAutoEnabled ? 1u : 0u;
    if (!data && gState.soundFontPath[0] != '\0') {
      args.cmd.peDataAddr =
          static_cast<uint64_t>(reinterpret_cast<uintptr_t>(gState.soundFontPath));
      args.cmd.dataBytes = static_cast<uint32_t>(std::strlen(gState.soundFontPath));
    }
  } else if (action == DXCA_MIDI_ACT_IN_GET_NUM_DEVS || action == DXCA_MIDI_ACT_IN_GET_NAME ||
             action == DXCA_MIDI_ACT_IN_OPEN || action == DXCA_MIDI_ACT_OUT_GET_NUM_DEVS ||
             action == DXCA_MIDI_ACT_OUT_GET_NAME || action == DXCA_MIDI_ACT_OUT_OPEN) {
    if (gState.config.coreMidiVirtualPorts != 0u) {
      args.cmd.flags |= 0x2u;
    }
  }
  args.cmd.outValue = 0u;
  const NTSTATUS status = dxcaBridgeCallMidiCommand(callUnix, &args);
  if (status != DXCA_STATUS_SUCCESS || args.result != 0) {
    return 0;
  }
  if (outValue) {
    *outValue = args.cmd.outValue;
  }
  return 1;
}

int32_t winedxca_set_thread_qos(uint32_t qosClass, int32_t relativePriority, uint32_t periodUs) {
  if (!gState.bridgeReady) {
    return 0;
  }
  DxcaArgsSetThreadQos args{};
  args.desc.qosClass = qosClass;
  args.desc.relativePriority = relativePriority;
  args.desc.periodUs = periodUs;
  const NTSTATUS status = dxcaBridgeCallSetThreadQos(callUnix, &args);
  return (status == DXCA_STATUS_SUCCESS && args.result == 0) ? 1 : 0;
}

int32_t winedxca_tts_command(DxcaTtsCommandDesc* inOutCmd) {
  if (!gState.bridgeReady || !inOutCmd) {
    return 0;
  }
  ensureConfigAndTtsSocketSynced();
  DxcaArgsTtsCommand args{};
  args.cmd = *inOutCmd;
  if ((args.cmd.flags & 0x4u) != 0u) {
    args.cmd.backend = gState.config.ttsBackend;
  }
  if (args.cmd.peVoiceAddr == 0u && args.cmd.voiceBytes == 0u && gState.ttsVoice[0] != '\0') {
    args.cmd.peVoiceAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(gState.ttsVoice));
    args.cmd.voiceBytes = static_cast<uint32_t>(std::strlen(gState.ttsVoice));
  }
  const NTSTATUS status = dxcaBridgeCallTtsCommand(callUnix, &args);
  if (status != DXCA_STATUS_SUCCESS) {
    return 0;
  }
  // Always copy out-fields (including required outBytes on args.result == -2 buffer-too-small).
  *inOutCmd = args.cmd;
  return args.result == 0 ? 1 : 0;
}

int32_t winedxca_get_tts_voice(char* outUtf8, uint32_t cap) {
  if (!gState.bridgeReady || !outUtf8 || cap == 0u) {
    return 0;
  }
  ensureConfigAndTtsSocketSynced();
  std::snprintf(outUtf8, cap, "%s", gState.ttsVoice);
  return gState.ttsVoice[0] != '\0' ? 1 : 0;
}

}  // extern "C"

extern "C" uint8_t* winedxca_pcm_pool_base(void) {
  return gState.pcmPool;
}
