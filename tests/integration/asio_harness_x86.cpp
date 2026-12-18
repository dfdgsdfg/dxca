// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objbase.h>

#include "asio/asio_core.hpp"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

constexpr GUID kClsidDxcaAsio = {
    0xd9ca4510u, 0x7a21u, 0x4e8bu, {0x9cu, 0x31u, 0x44u, 0x58u, 0x43u, 0x41u, 0x01u, 0x01u}};

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "[asio-harness] FAIL: %s\n", msg);
    return false;
  }
  return true;
}

using FnDllRegisterServer = HRESULT(WINAPI*)(void);
using FnDllGetClassObject = HRESULT(WINAPI*)(REFCLSID, REFIID, void**);

IAsioDriverCom* gDriver = nullptr;
dxca::asio::AsioBufferInfo gBufInfos[4]{};
long gBufFrames = 0;
double gSampleRate = 48000.0;
std::atomic<uint32_t> gSwitchCount{0u};
std::atomic<uint64_t> gPhaseFrame{0ull};

dxca::asio::AsioTime* __cdecl onBufferSwitchTimeInfo(dxca::asio::AsioTime*,
                                                     long doubleBufferIndex,
                                                     long) {
  const uint32_t idx = (doubleBufferIndex != 0) ? 1u : 0u;
  auto* outL = static_cast<int32_t*>(gBufInfos[2].buffers[idx]);
  auto* outR = static_cast<int32_t*>(gBufInfos[3].buffers[idx]);
  const uint64_t baseFrame = gPhaseFrame.fetch_add(static_cast<uint64_t>(gBufFrames),
                                                   std::memory_order_acq_rel);
  constexpr double kTwoPi = 6.28318530717958647692;
  for (long i = 0; i < gBufFrames; ++i) {
    const double t = static_cast<double>(baseFrame + static_cast<uint64_t>(i)) / gSampleRate;
    const double sL = 0.25 * std::sin(kTwoPi * 440.0 * t);
    const double sR = 0.25 * std::sin(kTwoPi * 554.365 * t);
    outL[i] = static_cast<int32_t>(std::llround(sL * 2147483647.0));
    outR[i] = static_cast<int32_t>(std::llround(sR * 2147483647.0));
  }
  if (gDriver) {
    (void)gDriver->outputReady();
  }
  gSwitchCount.fetch_add(1u, std::memory_order_release);
  return nullptr;
}

void __cdecl onBufferSwitch(long doubleBufferIndex, long directProcess) {
  dxca::asio::AsioTime dummy{};
  (void)onBufferSwitchTimeInfo(&dummy, doubleBufferIndex, directProcess);
}

void __cdecl onSampleRateDidChange(double sRate) {
  gSampleRate = sRate;
}

long __cdecl onAsioMessage(long selector, long value, void*, double*) {
  if (selector == dxca::asio::kAsioMsgSelectorSupported) {
    return (value == dxca::asio::kAsioMsgEngineVersion ||
            value == dxca::asio::kAsioMsgSupportsTimeInfo)
               ? 1
               : 0;
  }
  if (selector == dxca::asio::kAsioMsgEngineVersion) {
    return 2;
  }
  if (selector == dxca::asio::kAsioMsgSupportsTimeInfo) {
    return 1;
  }
  return 0;
}

}  // namespace

int main() {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);

  HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (!check(SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE, "CoInitializeEx failed")) {
    return 1;
  }

  HMODULE modAsio = LoadLibraryA("dxcaasio.dll");
  if (!check(modAsio != nullptr, "LoadLibraryA(dxcaasio.dll) failed")) {
    CoUninitialize();
    return 1;
  }
  const bool isDxca = (GetModuleHandleA("winedxca.dll") != nullptr);
  if (!check(isDxca, "winedxca.dll not loaded by dxcaasio.dll")) {
    FreeLibrary(modAsio);
    CoUninitialize();
    return 1;
  }

  auto pReg = reinterpret_cast<FnDllRegisterServer>(GetProcAddress(modAsio, "DllRegisterServer"));
  if (!check(pReg != nullptr && SUCCEEDED(pReg()), "DllRegisterServer(dxcaasio.dll) failed")) {
    return 1;
  }

  wchar_t regClsid[128]{};
  DWORD regBytes = sizeof(regClsid);
  const LSTATUS regSt = RegGetValueW(
      HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO\\dxca ASIO", L"CLSID", RRF_RT_REG_SZ, nullptr,
      regClsid, &regBytes);
  if (!check(regSt == ERROR_SUCCESS &&
                 std::wcscmp(regClsid, L"{D9CA4510-7A21-4E8B-9C31-445843410101}") == 0,
             "HKLM\\SOFTWARE\\ASIO\\dxca ASIO registry entry mismatch")) {
    return 1;
  }

  IAsioDriverCom* drv = nullptr;
  hr = CoCreateInstance(kClsidDxcaAsio, nullptr, CLSCTX_INPROC_SERVER, kClsidDxcaAsio,
                        reinterpret_cast<void**>(&drv));
  if (FAILED(hr)) {
    auto pDgc = reinterpret_cast<FnDllGetClassObject>(GetProcAddress(modAsio, "DllGetClassObject"));
    IClassFactory* fac = nullptr;
    if (pDgc && SUCCEEDED(pDgc(kClsidDxcaAsio, IID_IClassFactory, reinterpret_cast<void**>(&fac))) &&
        fac) {
      hr = fac->CreateInstance(nullptr, kClsidDxcaAsio, reinterpret_cast<void**>(&drv));
      fac->Release();
    }
  }
  if (!check(SUCCEEDED(hr) && drv != nullptr, "ASIO COM instantiation failed")) {
    return 1;
  }
  gDriver = drv;

  if (!check(drv->init(nullptr) != 0, "ASIO init failed")) {
    return 1;
  }
  char drvName[64]{};
  drv->getDriverName(drvName);
  if (!check(std::strcmp(drvName, "dxca ASIO") == 0 && drv->getDriverVersion() == 2,
             "ASIO driverName/version mismatch")) {
    return 1;
  }

  long inCh = 0;
  long outCh = 0;
  long minSz = 0;
  long maxSz = 0;
  long prefSz = 0;
  long gran = 0;
  double sr = 0.0;
  if (!check(drv->getChannels(&inCh, &outCh) == dxca::asio::kAsioOk && inCh == 2 && outCh == 2,
             "ASIO getChannels failed") ||
      !check(drv->getBufferSize(&minSz, &maxSz, &prefSz, &gran) == dxca::asio::kAsioOk &&
                 prefSz == 256,
             "ASIO getBufferSize failed") ||
      !check(drv->canSampleRate(48000.0) == dxca::asio::kAsioOk &&
                 drv->setSampleRate(48000.0) == dxca::asio::kAsioOk &&
                 drv->getSampleRate(&sr) == dxca::asio::kAsioOk && std::fabs(sr - 48000.0) < 0.5,
             "ASIO sample rate checks failed")) {
    return 1;
  }

  dxca::asio::AsioClockSource clk{};
  long clkCnt = 1;
  if (!check(drv->getClockSources(&clk, &clkCnt) == dxca::asio::kAsioOk && clkCnt == 1 &&
                 clk.isCurrentSource == 1,
             "ASIO getClockSources failed")) {
    return 1;
  }

  gBufFrames = prefSz;
  gBufInfos[0] = {1, 0, {nullptr, nullptr}};
  gBufInfos[1] = {1, 1, {nullptr, nullptr}};
  gBufInfos[2] = {0, 0, {nullptr, nullptr}};
  gBufInfos[3] = {0, 1, {nullptr, nullptr}};
  dxca::asio::AsioCallbacks cbs{
      &onBufferSwitch,
      &onSampleRateDidChange,
      &onAsioMessage,
      &onBufferSwitchTimeInfo,
  };
  if (!check(drv->createBuffers(gBufInfos, 4, gBufFrames, &cbs) == dxca::asio::kAsioOk &&
                 gBufInfos[2].buffers[0] && gBufInfos[2].buffers[1] &&
                 gBufInfos[3].buffers[0] && gBufInfos[3].buffers[1],
             "ASIO createBuffers failed")) {
    return 1;
  }

  dxca::asio::AsioChannelInfo chInfo{};
  chInfo.isInput = 0;
  chInfo.channel = 0;
  if (!check(drv->getChannelInfo(&chInfo) == dxca::asio::kAsioOk && chInfo.isActive == 1 &&
                 chInfo.type == dxca::asio::kAsioSampleTypeInt32Lsb,
             "ASIO getChannelInfo failed")) {
    return 1;
  }

  long inLat = 0;
  long outLat = 0;
  (void)drv->getLatencies(&inLat, &outLat);
  if (!check(drv->future(dxca::asio::kAsioFutureCanTimeInfo, nullptr) == dxca::asio::kAsioSuccess,
             "ASIO future(CanTimeInfo) failed")) {
    return 1;
  }

  if (!check(drv->start() == dxca::asio::kAsioOk, "ASIO start failed")) {
    return 1;
  }

  uint64_t prevSamplePos = 0ull;
  for (int i = 0; i < 40; ++i) {
    Sleep(50u);
    dxca::asio::AsioSplit64 sp{};
    dxca::asio::AsioSplit64 ts{};
    (void)drv->getSamplePosition(&sp, &ts);
    const uint64_t curPos = dxca::asio::decodeSplit64(sp);
    if (!check(curPos >= prevSamplePos, "ASIO getSamplePosition moved backwards")) {
      return 1;
    }
    prevSamplePos = curPos;
  }

  const uint32_t switches = gSwitchCount.load(std::memory_order_acquire);
  if (!check(switches >= 200u && prevSamplePos >= 48000ull,
             "ASIO callback count / sample position did not advance (~2s expected >= 200)")) {
    return 1;
  }

  if (!check(drv->stop() == dxca::asio::kAsioOk &&
                 drv->disposeBuffers() == dxca::asio::kAsioOk,
             "ASIO stop/disposeBuffers failed")) {
    return 1;
  }

  gDriver = nullptr;
  drv->Release();
  FreeLibrary(modAsio);
  CoUninitialize();

  std::printf(
      "[asio-harness] PASS name=\"%s\" rate=%.0f buf=%ld lat=%ld/%ld switches=%u samples=%llu\n",
      drvName,
      sr,
      gBufFrames,
      inLat,
      outLat,
      static_cast<unsigned>(switches),
      static_cast<unsigned long long>(prevSamplePos));
  return 0;
}
