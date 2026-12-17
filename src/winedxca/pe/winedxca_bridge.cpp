#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winternl.h>

#include "dxca/audio_c.h"
#include "dxca/wineunixlib.h"
#include "dxca_bridge_ops.generated.h"
#include "winedxca_bridge_args.h"
#include "winedxca_pe.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using WineInitUnixCallFn = NTSTATUS(WINAPI*)(void);
using WineUnixCallDispatcherFn = NTSTATUS(WINAPI*)(unixlib_handle_t handle,
                                                   unsigned int code,
                                                   void* args);
using NtQueryVirtualMemoryFn = NTSTATUS(WINAPI*)(HANDLE process,
                                                 const void* baseAddress,
                                                 ULONG infoClass,
                                                 void* buffer,
                                                 SIZE_T size,
                                                 SIZE_T* resultSize);

constexpr ULONG kMemoryWineLoadUnixLib = 1000u;
constexpr uint32_t kControlRingCapBytes = 256u * 1024u;
constexpr uint32_t kCaptureRingCapBytes = 65536u;
constexpr uint32_t kPcmPoolBytes = 16u * 1024u * 1024u;
constexpr uint32_t kCursorSlotCount = 256u;

struct PeBridgeState {
  CRITICAL_SECTION cs;
  bool csInitialized = false;
  bool bridgeReady = false;
  HMODULE moduleHandle = nullptr;
  WineUnixCallDispatcherFn dispatcher = nullptr;
  unixlib_handle_t unixHandle = 0u;

  bool sessionOpen = false;
  uint32_t sessionRefCount = 0u;
  uint64_t sessionHandle = 0u;
  DxcaRuntimeConfig config{};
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
  uint32_t nextPacketSeq = 1u;
  uint64_t nextSyncSeq = 1u;

  std::atomic<uint64_t> unixCalls{0u};
  std::atomic<uint64_t> packetsSent{0u};
  std::atomic<uint64_t> doorbellWakes{0u};
  std::atomic<uint64_t> cursorPolls{0u};
  std::atomic<uint64_t> ringStalls{0u};
  std::atomic<uint64_t> coalescedCount{0u};
};

PeBridgeState gState{};

void bridgeLog(const char* fmt, ...) {
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  std::fprintf(stderr, "[winedxca] %s\n", buf);
}

uint32_t parseEnvU32(const char* name, uint32_t fallback, uint32_t minVal, uint32_t maxVal) {
  const char* raw = std::getenv(name);
  if (!raw || !*raw) {
    return fallback;
  }
  char* end = nullptr;
  const unsigned long val = std::strtoul(raw, &end, 10);
  if (end == raw || *end != '\0') {
    bridgeLog("invalid %s='%s'; using default %u", name, raw, fallback);
    return fallback;
  }
  if (val < minVal) {
    return minVal;
  }
  if (val > maxVal) {
    return maxVal;
  }
  return static_cast<uint32_t>(val);
}

uint32_t parseEnvBool(const char* name, uint32_t fallback) {
  const char* raw = std::getenv(name);
  if (!raw || !*raw) {
    return fallback;
  }
  if (std::strcmp(raw, "1") == 0 || std::strcmp(raw, "true") == 0) {
    return 1u;
  }
  if (std::strcmp(raw, "0") == 0 || std::strcmp(raw, "false") == 0) {
    return 0u;
  }
  bridgeLog("invalid boolean %s='%s'; using default %u", name, raw, fallback);
  return fallback;
}

void initConfigFromEnv() {
  gState.config = DxcaRuntimeConfig{};
  gState.config.abiVersion = DXCA_ABI_VERSION;
  gState.config.periodFrames = parseEnvU32("DXCA_PERIOD_FRAMES", 256u, 64u, 2048u);
  const uint32_t rawRate = parseEnvU32("DXCA_SAMPLE_RATE", 0u, 0u, 192000u);
  gState.config.sampleRate = (rawRate != 0u && rawRate < 44100u) ? 48000u : rawRate;
  gState.config.resamplerMode = DXCA_RESAMPLER_LINEAR;
  if (const char* resamp = std::getenv("DXCA_RESAMPLER"); resamp && *resamp) {
    if (std::strcmp(resamp, "cubic") == 0) {
      gState.config.resamplerMode = DXCA_RESAMPLER_CUBIC;
    } else if (std::strcmp(resamp, "sinc") == 0) {
      gState.config.resamplerMode = DXCA_RESAMPLER_SINC;
    } else if (std::strcmp(resamp, "linear") != 0) {
      bridgeLog("invalid DXCA_RESAMPLER='%s'; using linear", resamp);
    }
  }
  gState.config.hrtfMode = 0u;
  gState.config.maxVoices = parseEnvU32("DXCA_MAX_VOICES", 128u, 16u, 256u);
  gState.config.eaxEnabled = parseEnvBool("DXCA_EAX", 1u);
  gState.config.forceStereo = parseEnvBool("DXCA_FORCE_STEREO", 0u);
  gState.config.captureMode = DXCA_CAPTURE_SILENCE;
  if (const char* cap = std::getenv("DXCA_CAPTURE"); cap && *cap) {
    if (std::strcmp(cap, "auto") == 0) {
      gState.config.captureMode = DXCA_CAPTURE_AUTO;
    } else if (std::strcmp(cap, "off") == 0) {
      gState.config.captureMode = DXCA_CAPTURE_OFF;
    } else if (std::strcmp(cap, "silence") != 0) {
      bridgeLog("invalid DXCA_CAPTURE='%s'; using silence", cap);
    }
  }
  gState.config.midiSynthEnabled = parseEnvBool("DXCA_MIDI_SYNTH", 1u);
  gState.config.logLevel = 1u;
  gState.config.metricsEnabled = parseEnvBool("DXCA_METRICS", 0u);
  gState.config.asyncSubmitEnabled = parseEnvBool("DXCA_ASYNC_SUBMIT", 1u);

  const char* tap = std::getenv("DXCA_TAP_WAV_PATH");
  if (tap && *tap) {
    std::snprintf(gState.tapWavPath, sizeof(gState.tapWavPath), "%s", tap);
  } else {
    gState.tapWavPath[0] = '\0';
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
  (void)callUnix(DXCA_OP_RING_DOORBELL, &args);
}

int32_t submitPacketLocked(uint16_t opcode,
                           uint32_t voiceId,
                           const void* payload,
                           uint32_t payloadBytes,
                           int32_t structural,
                           uint32_t* outSeqId) {
  if (!gState.sessionOpen || !gState.ringHdr || !gState.ringData) {
    return 0;
  }
  if ((payloadBytes % 8u) != 0u || payloadBytes > 256u) {
    return 0;
  }

  const uint32_t mask = kControlRingCapBytes - 1u;
  const uint32_t totalBytes = static_cast<uint32_t>(sizeof(DxcaControlPacketHeader)) + payloadBytes;
  uint64_t w = __atomic_load_n(&gState.ringHdr->writeOffset, __ATOMIC_RELAXED);

  for (uint32_t attempt = 0u; attempt < 20000u; ++attempt) {
    const uint64_t r = __atomic_load_n(&gState.ringHdr->readOffset, __ATOMIC_ACQUIRE);
    const uint32_t used = static_cast<uint32_t>(w - r);
    const uint32_t contig = kControlRingCapBytes - static_cast<uint32_t>(w & mask);
    const uint32_t need = (contig < totalBytes) ? (contig + totalBytes) : totalBytes;
    const uint32_t freeBytes = kControlRingCapBytes - used;

    if (freeBytes >= need) {
      if (contig < totalBytes) {
        if (contig >= sizeof(DxcaControlPacketHeader)) {
          DxcaControlPacketHeader nop{};
          nop.opcode = DXCA_CMD_NOP;
          nop.payloadBytes = contig - static_cast<uint32_t>(sizeof(DxcaControlPacketHeader));
          std::memcpy(&gState.ringData[w & mask], &nop, sizeof(nop));
        }
        w += contig;
      }

      const uint32_t seq = gState.nextPacketSeq++;
      DxcaControlPacketHeader pkt{};
      pkt.opcode = opcode;
      pkt.flags = structural ? 1u : 0u;
      pkt.payloadBytes = payloadBytes;
      pkt.voiceId = voiceId;
      pkt.sequenceId = seq;

      std::memcpy(&gState.ringData[w & mask], &pkt, sizeof(pkt));
      if (payload && payloadBytes > 0u) {
        std::memcpy(&gState.ringData[(w + sizeof(pkt)) & mask], payload, payloadBytes);
      }

      __atomic_store_n(&gState.ringHdr->writeOffset, w + totalBytes, __ATOMIC_RELEASE);
      gState.packetsSent.fetch_add(1u, std::memory_order_relaxed);

      if (outSeqId) {
        *outSeqId = seq;
      }

      const uint32_t state =
          __atomic_load_n(&gState.ringHdr->doorbellState, __ATOMIC_SEQ_CST);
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
    w = __atomic_load_n(&gState.ringHdr->writeOffset, __ATOMIC_RELAXED);
  }

  return 0;
}

void flushSyncLocked() {
  if (!gState.sessionOpen || !gState.ringHdr) {
    return;
  }
  const uint64_t targetSeq = gState.nextSyncSeq++;
  DxcaCmdFlushSyncPayload payload{targetSeq};
  if (!submitPacketLocked(DXCA_CMD_FLUSH_SYNC, 0u, &payload, sizeof(payload), 1, nullptr)) {
    return;
  }
  ringDoorbellUnixLocked(3u);

  for (uint32_t spin = 0u; spin < 50000u; ++spin) {
    const uint64_t done = __atomic_load_n(&gState.ringHdr->completedSyncSeq, __ATOMIC_ACQUIRE);
    if (done >= targetSeq) {
      return;
    }
    LeaveCriticalSection(&gState.cs);
    Sleep(spin < 100u ? 0u : 1u);
    EnterCriticalSection(&gState.cs);
  }
}

void cleanupSessionResourcesLocked() {
  if (gState.sessionOpen && gState.sessionHandle != 0u) {
    DxcaArgsSessionDestroy args{};
    args.session = gState.sessionHandle;
    (void)callUnix(DXCA_OP_SESSION_DESTROY, &args);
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
  const NTSTATUS status = ntQueryVirtualMemory(GetCurrentProcess(), instance, kMemoryWineLoadUnixLib,
                                               &handle, sizeof(handle), nullptr);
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
  const NTSTATUS hsStatus = callUnix(DXCA_OP_HANDSHAKE, &hs);
  if (hsStatus != DXCA_STATUS_SUCCESS || hs.result != 0) {
    bridgeLog("abi-hash handshake failed ntstatus=0x%08lx result=%d serverHash=0x%llx",
              static_cast<unsigned long>(hsStatus), hs.result,
              static_cast<unsigned long long>(hs.serverInfo.abiHash));
    gState.bridgeReady = false;
    return 0;
  }

  initConfigFromEnv();
  return 1;
}

void winedxca_pe_detach(void) {
  if (!gState.csInitialized) {
    return;
  }
  EnterCriticalSection(&gState.cs);
  if (gState.config.metricsEnabled && gState.sessionOpen) {
    LeaveCriticalSection(&gState.cs);
    winedxca_report_metrics();
    EnterCriticalSection(&gState.cs);
  }
  cleanupSessionResourcesLocked();
  gState.sessionRefCount = 0u;
  LeaveCriticalSection(&gState.cs);
  DeleteCriticalSection(&gState.cs);
  gState.csInitialized = false;
}

int32_t winedxca_session_open(void) {
  if (!gState.bridgeReady) {
    return 0;
  }
  EnterCriticalSection(&gState.cs);
  if (gState.sessionOpen) {
    ++gState.sessionRefCount;
    LeaveCriticalSection(&gState.cs);
    return 1;
  }

  initConfigFromEnv();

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
  gState.captureRingData =
      region + ringBytes + cursorBytes + sizeof(DxcaSharedCaptureRingHeader);
  gState.pcmPool = region + ringBytes + cursorBytes + captureBytes;
  gState.pcmPoolCursor = 0u;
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
  args.desc.controlRingAddr =
      static_cast<uint64_t>(reinterpret_cast<uintptr_t>(gState.ringHdr));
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

  const NTSTATUS status = callUnix(DXCA_OP_SESSION_CREATE, &args);
  if (status != DXCA_STATUS_SUCCESS || args.result != 0 || args.outSession == 0u) {
    cleanupSessionResourcesLocked();
    LeaveCriticalSection(&gState.cs);
    bridgeLog("session create failed status=0x%08lx result=%d",
              static_cast<unsigned long>(status), args.result);
    return 0;
  }

  gState.sessionHandle = args.outSession;
  gState.sessionOpen = true;
  gState.sessionRefCount = 1u;
  LeaveCriticalSection(&gState.cs);
  return 1;
}

void winedxca_session_close(void) {
  if (!gState.csInitialized) {
    return;
  }
  EnterCriticalSection(&gState.cs);
  if (gState.sessionRefCount > 0u) {
    --gState.sessionRefCount;
  }
  if (gState.sessionRefCount == 0u && gState.sessionOpen) {
    if (gState.config.metricsEnabled) {
      LeaveCriticalSection(&gState.cs);
      winedxca_report_metrics();
      EnterCriticalSection(&gState.cs);
    }
    cleanupSessionResourcesLocked();
  }
  LeaveCriticalSection(&gState.cs);
}

int32_t winedxca_submit_packet(uint16_t opcode,
                               uint32_t voiceId,
                               const void* payload,
                               uint32_t payloadBytes,
                               int32_t structural,
                               uint32_t* outSequenceId) {
  if (!gState.csInitialized) {
    return 0;
  }
  EnterCriticalSection(&gState.cs);
  const int32_t ok =
      submitPacketLocked(opcode, voiceId, payload, payloadBytes, structural, outSequenceId);
  if (ok != 0 && !gState.config.asyncSubmitEnabled && opcode != DXCA_CMD_NOP) {
    flushSyncLocked();
  }
  LeaveCriticalSection(&gState.cs);
  return ok;
}

int32_t winedxca_alloc_pcm_slice(uint32_t byteSize, uint32_t alignment, uint32_t* outPoolOffset) {
  if (!gState.csInitialized || !outPoolOffset || byteSize == 0u) {
    return 0;
  }
  if (byteSize > (kPcmPoolBytes / 2u)) {
    return 0;
  }
  const uint32_t align = alignment < 16u ? 16u : alignment;
  EnterCriticalSection(&gState.cs);
  if (!gState.sessionOpen || !gState.pcmPool) {
    LeaveCriticalSection(&gState.cs);
    return 0;
  }

  uint32_t offset = (gState.pcmPoolCursor + (align - 1u)) & ~(align - 1u);
  if (offset + byteSize > kPcmPoolBytes) {
    // Drain prior control packets before wrapping back to offset 0 of SharedPcmPool.
    flushSyncLocked();
    offset = 0u;
  }
  gState.pcmPoolCursor = offset + byteSize;
  *outPoolOffset = offset;
  LeaveCriticalSection(&gState.cs);
  return 1;
}

int32_t winedxca_upload_buffer_sync(uint32_t bufferId,
                                    uint32_t format,
                                    uint32_t sampleRate,
                                    const void* data,
                                    uint32_t byteSize) {
  if (!gState.csInitialized || !data || byteSize == 0u) {
    return 0;
  }
  EnterCriticalSection(&gState.cs);
  if (!gState.sessionOpen) {
    LeaveCriticalSection(&gState.cs);
    return 0;
  }
  // Preserve ordering with prior queued control commands before bypassing the ring.
  flushSyncLocked();
  DxcaArgsBufferUploadSync args{};
  args.desc.sessionHandle = gState.sessionHandle;
  args.desc.peDataAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(data));
  args.desc.bufferId = bufferId;
  args.desc.format = format;
  args.desc.sampleRate = sampleRate;
  args.desc.byteSize = byteSize;
  const NTSTATUS status = callUnix(DXCA_OP_BUFFER_UPLOAD_SYNC, &args);
  LeaveCriticalSection(&gState.cs);
  return (status == DXCA_STATUS_SUCCESS && args.result == 0) ? 1 : 0;
}

void winedxca_flush_sync(void) {
  if (!gState.csInitialized) {
    return;
  }
  EnterCriticalSection(&gState.cs);
  flushSyncLocked();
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
  DxcaArgsSessionGetMetrics args{};
  args.inOutMetrics.sessionHandle = gState.sessionHandle;
  if (gState.sessionOpen) {
    (void)callUnix(DXCA_OP_SESSION_GET_METRICS, &args);
  }
  const auto& c = args.inOutMetrics.counters;
  std::fprintf(stderr,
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
  const NTSTATUS status = callUnix(DXCA_OP_DEVICE_ENUMERATE, &args);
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

int32_t winedxca_midi_command(uint32_t action,
                              uint32_t shortMsg,
                              const void* data,
                              uint32_t dataBytes,
                              uint32_t* outValue) {
  if (!gState.bridgeReady) {
    return 0;
  }
  DxcaArgsMidiCommand args{};
  args.cmd.action = action;
  args.cmd.shortMsg = shortMsg;
  args.cmd.peDataAddr =
      data ? static_cast<uint64_t>(reinterpret_cast<uintptr_t>(data)) : 0u;
  args.cmd.dataBytes = dataBytes;
  args.cmd.outValue = 0u;
  const NTSTATUS status = callUnix(DXCA_OP_MIDI_COMMAND, &args);
  if (status != DXCA_STATUS_SUCCESS || args.result != 0) {
    return 0;
  }
  if (outValue) {
    *outValue = args.cmd.outValue;
  }
  return 1;
}

}  // extern "C"

extern "C" uint8_t* winedxca_pcm_pool_base(void) {
  return gState.pcmPool;
}
