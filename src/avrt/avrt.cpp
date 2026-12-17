// SPDX-License-Identifier: LGPL-2.1-or-later
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <avrt.h>

#include "avrt_policy.hpp"
#include "winedxca_pe.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <new>
#include <vector>

#ifndef ERROR_INVALID_TASK_NAME
#define ERROR_INVALID_TASK_NAME 1550u
#endif

namespace {

using namespace dxca::avrt;

struct AvrtRegistration {
  uint32_t handleTag = 0u;
  DWORD threadId = 0u;
  int prevWinPriority = THREAD_PRIORITY_NORMAL;
  AvrtTaskProfile baseProfile{};
  AVRT_PRIORITY curPriority = AVRT_PRIORITY_NORMAL;
};

struct AvrtOrderGroup {
  uint32_t handleTag = 0u;
  GUID groupGuid{};
  uint32_t memberCount = 1u;
  HANDLE wakeEvent = nullptr;
};

std::mutex& avrtMutex() {
  static std::mutex mu;
  return mu;
}

std::vector<AvrtRegistration*>& avrtRegs() {
  static std::vector<AvrtRegistration*> regs;
  return regs;
}

std::vector<AvrtOrderGroup*>& avrtGroups() {
  static std::vector<AvrtOrderGroup*> groups;
  return groups;
}

std::atomic<uint32_t> gNextTaskIndex{1u};

HANDLE registerTaskProfile(const AvrtTaskProfile& profile, LPDWORD taskIndex) {
  if (!taskIndex) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return nullptr;
  }
  const HANDLE curThread = GetCurrentThread();
  const int prevPrio = GetThreadPriority(curThread);
  AvrtTaskProfile applied{};
  (void)resolveAvrtPriority(profile, AVRT_PRIORITY_NORMAL, applied);

  auto* reg = new (std::nothrow) AvrtRegistration{};
  if (!reg) {
    SetLastError(ERROR_OUTOFMEMORY);
    return nullptr;
  }
  reg->handleTag = 0x41565254u;
  reg->threadId = GetCurrentThreadId();
  reg->prevWinPriority = prevPrio;
  reg->baseProfile = profile;
  reg->curPriority = AVRT_PRIORITY_NORMAL;

  {
    std::lock_guard<std::mutex> lock(avrtMutex());
    avrtRegs().push_back(reg);
  }

  if (*taskIndex == 0u) {
    *taskIndex = gNextTaskIndex.fetch_add(1u, std::memory_order_relaxed);
  }
  SetThreadPriority(curThread, applied.winThreadPriority);
  (void)winedxca_set_thread_qos(applied.qosClass, applied.relativePriority, applied.periodUs);
  return reinterpret_cast<HANDLE>(reg);
}

AvrtRegistration* findRegistrationLocked(HANDLE h) {
  if (!h) {
    return nullptr;
  }
  auto* target = reinterpret_cast<AvrtRegistration*>(h);
  for (AvrtRegistration* r : avrtRegs()) {
    if (r == target && r->handleTag == 0x41565254u) {
      return r;
    }
  }
  return nullptr;
}

AvrtOrderGroup* findGroupLocked(HANDLE h) {
  if (!h) {
    return nullptr;
  }
  auto* target = reinterpret_cast<AvrtOrderGroup*>(h);
  for (AvrtOrderGroup* g : avrtGroups()) {
    if (g == target && g->handleTag == 0x4F524452u) {
      return g;
    }
  }
  return nullptr;
}

}  // namespace

extern "C" {

HANDLE WINAPI AvSetMmThreadCharacteristicsA(LPCSTR TaskName, LPDWORD TaskIndex) {
  if (!TaskName || !TaskIndex) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return nullptr;
  }
  AvrtTaskProfile profile{};
  if (!lookupAvrtTask(TaskName, profile)) {
    SetLastError(ERROR_INVALID_TASK_NAME);
    return nullptr;
  }
  return registerTaskProfile(profile, TaskIndex);
}

HANDLE WINAPI AvSetMmThreadCharacteristicsW(LPCWSTR TaskName, LPDWORD TaskIndex) {
  if (!TaskName || !TaskIndex) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return nullptr;
  }
  AvrtTaskProfile profile{};
  if (!lookupAvrtTaskWide(TaskName, profile)) {
    SetLastError(ERROR_INVALID_TASK_NAME);
    return nullptr;
  }
  return registerTaskProfile(profile, TaskIndex);
}

HANDLE WINAPI AvSetMmMaxThreadCharacteristicsA(
    LPCSTR FirstTask, LPCSTR SecondTask, LPDWORD TaskIndex) {
  if (!FirstTask || !SecondTask || !TaskIndex) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return nullptr;
  }
  AvrtTaskProfile p1{};
  AvrtTaskProfile p2{};
  if (!lookupAvrtTask(FirstTask, p1) || !lookupAvrtTask(SecondTask, p2)) {
    SetLastError(ERROR_INVALID_TASK_NAME);
    return nullptr;
  }
  return registerTaskProfile(combineMaxAvrtTask(p1, p2), TaskIndex);
}

HANDLE WINAPI AvSetMmMaxThreadCharacteristicsW(
    LPCWSTR FirstTask, LPCWSTR SecondTask, LPDWORD TaskIndex) {
  if (!FirstTask || !SecondTask || !TaskIndex) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return nullptr;
  }
  AvrtTaskProfile p1{};
  AvrtTaskProfile p2{};
  if (!lookupAvrtTaskWide(FirstTask, p1) || !lookupAvrtTaskWide(SecondTask, p2)) {
    SetLastError(ERROR_INVALID_TASK_NAME);
    return nullptr;
  }
  return registerTaskProfile(combineMaxAvrtTask(p1, p2), TaskIndex);
}

WINBOOL WINAPI AvRevertMmThreadCharacteristics(HANDLE AvrtHandle) {
  AvrtRegistration* removed = nullptr;
  {
    std::lock_guard<std::mutex> lock(avrtMutex());
    auto& regs = avrtRegs();
    for (auto it = regs.begin(); it != regs.end(); ++it) {
      if (*it == reinterpret_cast<AvrtRegistration*>(AvrtHandle) &&
          (*it)->handleTag == 0x41565254u) {
        removed = *it;
        regs.erase(it);
        break;
      }
    }
  }
  if (!removed) {
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
  }
  if (removed->threadId == GetCurrentThreadId()) {
    SetThreadPriority(GetCurrentThread(), removed->prevWinPriority);
    (void)winedxca_set_thread_qos(DXCA_THREAD_QOS_DEFAULT, 0, 0u);
  }
  removed->handleTag = 0u;
  delete removed;
  return TRUE;
}

WINBOOL WINAPI AvSetMmThreadPriority(HANDLE AvrtHandle, AVRT_PRIORITY Priority) {
  AvrtTaskProfile target{};
  DWORD ownerTid = 0u;
  {
    std::lock_guard<std::mutex> lock(avrtMutex());
    AvrtRegistration* reg = findRegistrationLocked(AvrtHandle);
    if (!reg) {
      SetLastError(ERROR_INVALID_HANDLE);
      return FALSE;
    }
    if (!resolveAvrtPriority(reg->baseProfile, static_cast<int32_t>(Priority), target)) {
      SetLastError(ERROR_INVALID_PARAMETER);
      return FALSE;
    }
    reg->curPriority = Priority;
    ownerTid = reg->threadId;
  }
  if (ownerTid == GetCurrentThreadId()) {
    SetThreadPriority(GetCurrentThread(), target.winThreadPriority);
    (void)winedxca_set_thread_qos(target.qosClass, target.relativePriority, target.periodUs);
  }
  return TRUE;
}

WINBOOL WINAPI AvQuerySystemResponsiveness(HANDLE AvrtHandle, PULONG SystemResponsivenessValue) {
  if (!SystemResponsivenessValue) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
  }
  {
    std::lock_guard<std::mutex> lock(avrtMutex());
    if (!findRegistrationLocked(AvrtHandle)) {
      SetLastError(ERROR_INVALID_HANDLE);
      return FALSE;
    }
  }
  *SystemResponsivenessValue = 20u;
  return TRUE;
}

WINBOOL WINAPI AvRtCreateThreadOrderingGroup(
    PHANDLE Context, PLARGE_INTEGER Period, GUID* ThreadOrderingGuid, PLARGE_INTEGER Timeout) {
  return AvRtCreateThreadOrderingGroupExW(Context, Period, ThreadOrderingGuid, Timeout, nullptr);
}

WINBOOL WINAPI AvRtCreateThreadOrderingGroupExA(
    PHANDLE Context,
    PLARGE_INTEGER Period,
    GUID* ThreadOrderingGuid,
    PLARGE_INTEGER Timeout,
    LPCSTR) {
  return AvRtCreateThreadOrderingGroupExW(Context, Period, ThreadOrderingGuid, Timeout, nullptr);
}

WINBOOL WINAPI AvRtCreateThreadOrderingGroupExW(
    PHANDLE Context,
    PLARGE_INTEGER Period,
    GUID* ThreadOrderingGuid,
    PLARGE_INTEGER,
    LPCWSTR) {
  if (!Context || !Period || Period->QuadPart <= 0) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
  }
  auto* g = new (std::nothrow) AvrtOrderGroup{};
  if (!g) {
    SetLastError(ERROR_OUTOFMEMORY);
    return FALSE;
  }
  g->handleTag = 0x4F524452u;
  g->wakeEvent = CreateEventW(nullptr, FALSE, TRUE, nullptr);
  if (ThreadOrderingGuid) {
    static std::atomic<uint32_t> gSeq{1u};
    if (ThreadOrderingGuid->Data1 == 0u && ThreadOrderingGuid->Data2 == 0u &&
        ThreadOrderingGuid->Data3 == 0u) {
      ThreadOrderingGuid->Data1 = 0x44584300u + gSeq.fetch_add(1u, std::memory_order_relaxed);
      ThreadOrderingGuid->Data2 = 0x4156u;
      ThreadOrderingGuid->Data3 = 0x5254u;
    }
    g->groupGuid = *ThreadOrderingGuid;
  }
  {
    std::lock_guard<std::mutex> lock(avrtMutex());
    avrtGroups().push_back(g);
  }
  *Context = reinterpret_cast<HANDLE>(g);
  return TRUE;
}

WINBOOL WINAPI AvRtDeleteThreadOrderingGroup(HANDLE Context) {
  AvrtOrderGroup* removed = nullptr;
  {
    std::lock_guard<std::mutex> lock(avrtMutex());
    auto& groups = avrtGroups();
    for (auto it = groups.begin(); it != groups.end(); ++it) {
      if (*it == reinterpret_cast<AvrtOrderGroup*>(Context) &&
          (*it)->handleTag == 0x4F524452u) {
        removed = *it;
        groups.erase(it);
        break;
      }
    }
  }
  if (!removed) {
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
  }
  if (removed->wakeEvent) {
    CloseHandle(removed->wakeEvent);
  }
  removed->handleTag = 0u;
  delete removed;
  return TRUE;
}

WINBOOL WINAPI AvRtJoinThreadOrderingGroup(PHANDLE Context, GUID* ThreadOrderingGuid, WINBOOL) {
  if (!Context || !ThreadOrderingGuid) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
  }
  std::lock_guard<std::mutex> lock(avrtMutex());
  for (AvrtOrderGroup* g : avrtGroups()) {
    if (g->handleTag == 0x4F524452u &&
        std::memcmp(&g->groupGuid, ThreadOrderingGuid, sizeof(GUID)) == 0) {
      ++g->memberCount;
      *Context = reinterpret_cast<HANDLE>(g);
      return TRUE;
    }
  }
  SetLastError(ERROR_INVALID_HANDLE);
  return FALSE;
}

WINBOOL WINAPI AvRtLeaveThreadOrderingGroup(HANDLE Context) {
  std::lock_guard<std::mutex> lock(avrtMutex());
  AvrtOrderGroup* g = findGroupLocked(Context);
  if (!g) {
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
  }
  if (g->memberCount > 0u) {
    --g->memberCount;
  }
  return TRUE;
}

WINBOOL WINAPI AvRtWaitOnThreadOrderingGroup(HANDLE Context) {
  HANDLE ev = nullptr;
  {
    std::lock_guard<std::mutex> lock(avrtMutex());
    AvrtOrderGroup* g = findGroupLocked(Context);
    if (!g) {
      SetLastError(ERROR_INVALID_HANDLE);
      return FALSE;
    }
    ev = g->wakeEvent;
  }
  if (ev) {
    SetEvent(ev);
    WaitForSingleObject(ev, 0u);
  }
  return TRUE;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID) {
  if (fdwReason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(hinstDLL);
  }
  return TRUE;
}

}  // extern "C"
