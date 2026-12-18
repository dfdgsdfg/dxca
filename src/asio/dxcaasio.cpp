// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>

#include "asio_core.hpp"
#include "dxca/audio_c.h"
#include "dxca/shared_planes.h"
#include "winedxca_pe.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>

namespace {

using namespace dxca::asio;

// Clean-room CLSID for dxca ASIO COM server: {D9CA4510-7A21-4E8B-9C31-445843410101}
constexpr GUID kClsidDxcaAsio = {
    0xd9ca4510u, 0x7a21u, 0x4e8bu, {0x9cu, 0x31u, 0x44u, 0x58u, 0x43u, 0x41u, 0x01u, 0x01u}};
constexpr wchar_t kClsidStr[] = L"{D9CA4510-7A21-4E8B-9C31-445843410101}";
constexpr wchar_t kAsioRegSubkey[] = L"SOFTWARE\\ASIO\\dxca ASIO";
constexpr wchar_t kClsidRegSubkey[] = L"CLSID\\{D9CA4510-7A21-4E8B-9C31-445843410101}";

constexpr uint32_t kAsioVoiceId = 199u;
constexpr uint32_t kAsioBufferBaseId = 3760u;
constexpr uint32_t kAsioBufferPoolCount = 32u;

HINSTANCE gModuleHandle = nullptr;
std::atomic<LONG> gActiveObjects{0};

uint64_t qpcToNs(int64_t ticks, int64_t freq) noexcept {
  if (ticks <= 0 || freq <= 0) {
    return 0ull;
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
  ULONG STDMETHODCALLTYPE Release() override {
    const LONG next = InterlockedDecrement(&refCount_);
    if (next == 0) {
      delete this;
    }
    return static_cast<ULONG>(next);
  }

  // ASIO driver methods (thiscall on i386).
  long DXCA_ASIO_THISCALL init(void*) override {
    initialized_ = true;
    lastErr_[0] = '\0';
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
    if (!initialized_ || !buffersCreated_) {
      copyAsciiTrunc(lastErr_, sizeof(lastErr_), "buffers not created before start");
      LeaveCriticalSection(&cs_);
      return kAsioInvalidMode;
    }
    if (running_.load(std::memory_order_acquire)) {
      LeaveCriticalSection(&cs_);
      return kAsioOk;
    }

    if (!winedxca_session_open()) {
      copyAsciiTrunc(lastErr_, sizeof(lastErr_), "winedxca_session_open failed");
      LeaveCriticalSection(&cs_);
      return kAsioHwm;
    }
    sessionOpen_ = true;

    winedxca_submit_packet(DXCA_CMD_VOICE_CREATE, kAsioVoiceId, nullptr, 0u, 1, nullptr);
    DxcaCmdVoiceParamsPayload vp{};
    vp.gain = 1.0f;
    vp.pitch = 1.0f;
    vp.minGain = 0.0f;
    vp.maxGain = 1.0f;
    vp.looping = 0u;
    vp.sourceRelative = 1u;
    vp.paramMask = DXCA_VPARAM_GAIN | DXCA_VPARAM_PITCH | DXCA_VPARAM_LOOPING |
                   DXCA_VPARAM_SOURCE_REL;
    winedxca_submit_packet(DXCA_CMD_VOICE_SET_PARAMS, kAsioVoiceId, &vp, sizeof(vp), 0, nullptr);

    if (activeInputCount_ > 0u) {
      DxcaCmdCaptureControlPayload cap{};
      cap.action = DXCA_CAPTURE_ACT_START;
      cap.sampleRate = static_cast<uint32_t>(std::lround(sampleRate_));
      cap.channels = 2u;
      cap.sampleFormat = DXCA_FMT_STEREO16;
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cap, sizeof(cap), 1, nullptr);
      captureStarted_ = true;
    }

    samplePos_.store(0ull, std::memory_order_release);
    stopReq_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);

    pumpThread_ = CreateThread(nullptr, 0u, &DxcaAsioDriver::pumpEntry, this, 0u, nullptr);
    if (!pumpThread_) {
      running_.store(false, std::memory_order_release);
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
    HANDLE hThread = pumpThread_;
    pumpThread_ = nullptr;
    if (wasRunning) {
      stopReq_.store(true, std::memory_order_release);
      running_.store(false, std::memory_order_release);
    }
    LeaveCriticalSection(&cs_);

    if (hThread) {
      WaitForSingleObject(hThread, 2000u);
      CloseHandle(hThread);
    }

    EnterCriticalSection(&cs_);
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

  long DXCA_ASIO_THISCALL getBufferSize(
      long* minSize, long* maxSize, long* preferredSize, long* granularity) override {
    if (minSize) *minSize = kMinBufferFrames;
    if (maxSize) *maxSize = kMaxBufferFrames;
    if (preferredSize) *preferredSize = kPreferredBufferFrames;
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
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL getChannelInfo(AsioChannelInfo* info) override {
    if (!info) {
      return kAsioInvalidParameter;
    }
    if (info->isInput) {
      if (info->channel < 0 || info->channel >= static_cast<long>(kMaxInputChannels)) {
        return kAsioInvalidParameter;
      }
      info->isActive = (inActive_[static_cast<size_t>(info->channel)]) ? 1 : 0;
      info->channelGroup = 0;
      info->type = kAsioSampleTypeInt32Lsb;
      std::snprintf(info->name, sizeof(info->name), "dxca In %ld", info->channel + 1);
      return kAsioOk;
    }
    if (info->channel < 0 || info->channel >= static_cast<long>(kMaxOutputChannels)) {
      return kAsioInvalidParameter;
    }
    info->isActive = (outActive_[static_cast<size_t>(info->channel)]) ? 1 : 0;
    info->channelGroup = 0;
    info->type = kAsioSampleTypeInt32Lsb;
    std::snprintf(info->name, sizeof(info->name), "dxca Out %ld", info->channel + 1);
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL createBuffers(AsioBufferInfo* bufferInfos,
                                        long numChannels,
                                        long bufferSize,
                                        AsioCallbacks* callbacks) override {
    if (!bufferInfos || numChannels <= 0 || !callbacks ||
        (!callbacks->bufferSwitch && !callbacks->bufferSwitchTimeInfo)) {
      return kAsioInvalidParameter;
    }

    EnterCriticalSection(&cs_);
    if (running_.load(std::memory_order_acquire)) {
      LeaveCriticalSection(&cs_);
      return kAsioInvalidMode;
    }
    freeBuffersLocked();

    const long effFrames = clampBufferFrames(bufferSize);
    bufferSize_ = effFrames;
    callbacks_ = *callbacks;

    for (long i = 0; i < numChannels; ++i) {
      AsioBufferInfo& bi = bufferInfos[i];
      if (bi.isInput) {
        if (bi.channelNum < 0 || bi.channelNum >= static_cast<long>(kMaxInputChannels)) {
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
        if (bi.channelNum < 0 || bi.channelNum >= static_cast<long>(kMaxOutputChannels)) {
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

    buffersCreated_ = true;
    LeaveCriticalSection(&cs_);

    if (callbacks_.asioMessage) {
      supportsTimeInfo_ =
          (callbacks_.asioMessage(kAsioMsgSelectorSupported, kAsioMsgSupportsTimeInfo, nullptr,
                                  nullptr) != 0);
    }
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL disposeBuffers() override {
    stop();
    EnterCriticalSection(&cs_);
    freeBuffersLocked();
    LeaveCriticalSection(&cs_);
    return kAsioOk;
  }

  long DXCA_ASIO_THISCALL controlPanel() override { return kAsioOk; }

  long DXCA_ASIO_THISCALL future(long selector, void*) override {
    switch (selector) {
      case kAsioFutureCanTimeInfo:
      case kAsioFutureEnableTimeCodeRead:
      case kAsioFutureDisableTimeCodeRead:
      case kAsioFutureCanDoIoFormat:
        return kAsioSuccess;
      default:
        return kAsioNotPresent;
    }
  }

  long DXCA_ASIO_THISCALL outputReady() override {
    outputReadyCount_.fetch_add(1u, std::memory_order_release);
    return kAsioOk;
  }

 private:
  void freeBuffersLocked() {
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
    buffersCreated_ = false;
    callbacks_ = {};
  }

  void teardownSessionLocked() {
    if (captureStarted_) {
      DxcaCmdCaptureControlPayload cap{};
      cap.action = DXCA_CAPTURE_ACT_STOP;
      winedxca_submit_packet(DXCA_CMD_CAPTURE_CONTROL, 0u, &cap, sizeof(cap), 1, nullptr);
      captureStarted_ = false;
    }
    if (sessionOpen_) {
      winedxca_submit_packet(DXCA_CMD_VOICE_STOP, kAsioVoiceId, nullptr, 0u, 1, nullptr);
      winedxca_submit_packet(DXCA_CMD_VOICE_DELETE, kAsioVoiceId, nullptr, 0u, 1, nullptr);
      winedxca_session_close();
      sessionOpen_ = false;
    }
  }

  void submitOutputBlock(uint32_t bufId,
                         const float* interleavedStereo,
                         uint32_t frames,
                         uint32_t sampleRate,
                         bool ensurePlay) {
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
    DxcaCmdVoiceBufferPayload vb{bufId, 0u};
    winedxca_submit_packet(DXCA_CMD_VOICE_QUEUE_BUFFER, kAsioVoiceId, &vb, sizeof(vb), 0, nullptr);

    if (ensurePlay) {
      winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, kAsioVoiceId, nullptr, 0u, 1, nullptr);
    } else {
      const DxcaSharedCursorSlot* cur = winedxca_get_cursor_slot(kAsioVoiceId);
      if (cur && __atomic_load_n(&cur->voiceState, __ATOMIC_RELAXED) == DXCA_VOICE_STOPPED) {
        winedxca_submit_packet(DXCA_CMD_VOICE_PLAY, kAsioVoiceId, nullptr, 0u, 1, nullptr);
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
    const uint64_t writeOff = __atomic_load_n(&hdr->writeByteOffset, __ATOMIC_ACQUIRE);
    const uint64_t readOff = __atomic_load_n(&hdr->readByteOffset, __ATOMIC_RELAXED);
    const uint32_t srcBpf = std::max<uint32_t>(4u, hdr->channels * 2u);
    const uint64_t availBytes = (writeOff > readOff) ? (writeOff - readOff) : 0ull;
    const uint32_t wantBytes = frames * srcBpf;
    const uint32_t takeBytes = static_cast<uint32_t>(std::min<uint64_t>(availBytes, wantBytes));
    const uint32_t gotFrames = takeBytes / srcBpf;
    if (gotFrames > 0u) {
      std::vector<float> f32(static_cast<size_t>(frames) * 2u, 0.0f);
      for (uint32_t f = 0u; f < gotFrames; ++f) {
        const uint64_t byteOff = (readOff + static_cast<uint64_t>(f) * srcBpf) % hdr->capacityBytes;
        int16_t sL = 0;
        int16_t sR = 0;
        std::memcpy(&sL, data + byteOff, sizeof(int16_t));
        std::memcpy(&sR, data + ((byteOff + 2u) % hdr->capacityBytes), sizeof(int16_t));
        f32[f * 2u] = static_cast<float>(sL) / 32768.0f;
        f32[f * 2u + 1u] = static_cast<float>(sR) / 32768.0f;
      }
      __atomic_store_n(&hdr->readByteOffset, readOff + takeBytes, __ATOMIC_RELEASE);
      deinterleaveFloat32ToPlanarInt32(f32.data(),
                                       inActive_[0] ? inBufs_[0][halfIdx].data() : nullptr,
                                       inActive_[1] ? inBufs_[1][halfIdx].data() : nullptr, frames);
    }
  }

  static DWORD WINAPI pumpEntry(LPVOID param) {
    static_cast<DxcaAsioDriver*>(param)->pumpLoop();
    return 0u;
  }

  void pumpLoop() {
    const uint32_t frames = static_cast<uint32_t>(bufferSize_);
    const uint32_t rate = static_cast<uint32_t>(std::lround(sampleRate_));
    const uint32_t blockUs =
        std::max<uint32_t>(500u, static_cast<uint32_t>((static_cast<uint64_t>(frames) * 1000000ull) / rate));

    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    (void)winedxca_set_thread_qos(DXCA_THREAD_QOS_REALTIME_AUDIO, 0, blockUs);

    std::vector<float> interleaved(static_cast<size_t>(frames) * 2u, 0.0f);
    // Pre-prime one silent block before starting voice to prevent initial underrun.
    submitOutputBlock(kAsioBufferBaseId, interleaved.data(), frames, rate, true);

    LARGE_INTEGER freqLi{};
    QueryPerformanceFrequency(&freqLi);
    const int64_t qpcFreq = freqLi.QuadPart;
    const double blockTicksD = (static_cast<double>(frames) * static_cast<double>(qpcFreq)) /
                               static_cast<double>(rate);

    LARGE_INTEGER startLi{};
    QueryPerformanceCounter(&startLi);
    uint64_t blockSeq = 1ull;
    uint32_t halfIdx = 0u;

    while (!stopReq_.load(std::memory_order_acquire)) {
      pullCaptureHalf(halfIdx, frames);

      LARGE_INTEGER nowLi{};
      QueryPerformanceCounter(&nowLi);
      const uint64_t curPos = samplePos_.load(std::memory_order_relaxed);
      AsioTime tInfo{};
      tInfo.timeInfo.speed = 1.0;
      tInfo.timeInfo.systemTime = encodeSplit64(qpcToNs(nowLi.QuadPart, qpcFreq));
      tInfo.timeInfo.samplePosition = encodeSplit64(curPos);
      tInfo.timeInfo.sampleRate = sampleRate_;
      tInfo.timeInfo.flags = kAsioTimeSystemValid | kAsioTimeSamplePosValid | kAsioTimeSampleRateValid;

      if (callbacks_.bufferSwitchTimeInfo && (supportsTimeInfo_ || !callbacks_.bufferSwitch)) {
        callbacks_.bufferSwitchTimeInfo(&tInfo, static_cast<long>(halfIdx), 1);
      } else if (callbacks_.bufferSwitch) {
        callbacks_.bufferSwitch(static_cast<long>(halfIdx), 1);
      }

      const int32_t* out0 = outActive_[0] ? outBufs_[0][halfIdx].data() : nullptr;
      const int32_t* out1 = outActive_[1] ? outBufs_[1][halfIdx].data() : nullptr;
      if (out0 || out1) {
        interleaveOutputPlanarInt32ToFloat32(out0, out1, interleaved.data(), frames);
      } else {
        std::fill(interleaved.begin(), interleaved.end(), 0.0f);
      }

      const uint32_t bufId = kAsioBufferBaseId + static_cast<uint32_t>(blockSeq % kAsioBufferPoolCount);
      submitOutputBlock(bufId, interleaved.data(), frames, rate, false);

      samplePos_.fetch_add(frames, std::memory_order_release);
      ++blockSeq;
      halfIdx ^= 1u;

      const int64_t nextTarget =
          startLi.QuadPart + static_cast<int64_t>(std::llround(static_cast<double>(blockSeq) * blockTicksD));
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
        const double remMs = (static_cast<double>(remTicks) * 1000.0) / static_cast<double>(qpcFreq);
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
  CRITICAL_SECTION cs_{};
  bool initialized_ = false;
  bool buffersCreated_ = false;
  bool sessionOpen_ = false;
  bool captureStarted_ = false;
  bool supportsTimeInfo_ = true;
  double sampleRate_ = 48000.0;
  long bufferSize_ = kPreferredBufferFrames;
  AsioCallbacks callbacks_{};
  char lastErr_[128]{};

  std::array<std::array<std::vector<int32_t>, 2>, kMaxInputChannels> inBufs_{};
  std::array<std::array<std::vector<int32_t>, 2>, kMaxOutputChannels> outBufs_{};
  std::array<bool, kMaxInputChannels> inActive_{};
  std::array<bool, kMaxOutputChannels> outActive_{};
  uint32_t activeInputCount_ = 0u;
  uint32_t activeOutputCount_ = 0u;

  std::atomic<bool> running_{false};
  std::atomic<bool> stopReq_{false};
  std::atomic<uint64_t> samplePos_{0ull};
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
                   L"CLSID\\{D9CA4510-7A21-4E8B-9C31-445843410101}\\InprocServer32",
                   nullptr, modPath);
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
