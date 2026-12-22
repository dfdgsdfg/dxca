// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-CFG-1.1 | lean: DxcaCore.UpperStateMachines, DxcaCore.SystemGuards
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <avrt.h>

#include "avrt_policy.hpp"
#include "generated/frontend_math.generated.hpp"
#include "generated/system_guards.generated.hpp"
#include "protocol/com_lifecycle.hpp"
#include "winedxca_pe.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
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
  uint64_t handleId = 0u;
  GUID groupGuid{};
  uint32_t memberCount = 1u;
  int64_t periodHns = 100000;  // 10 ms default
  int64_t qpcFreq = 0;
  std::atomic<int64_t> nextTickQpc{0};
  std::atomic<bool> deleted{false};
  HANDLE wakeEvent = nullptr;
  std::mutex targetMu{};
  std::vector<std::pair<DWORD, uint64_t>> threadTargets{};

  ~AvrtOrderGroup() {
    if (wakeEvent) {
      CloseHandle(wakeEvent);
      wakeEvent = nullptr;
    }
  }
};

std::mutex& avrtMutex() {
  static std::mutex mu;
  return mu;
}

std::vector<AvrtRegistration*>& avrtRegs() {
  static std::vector<AvrtRegistration*> regs;
  return regs;
}

std::vector<std::shared_ptr<AvrtOrderGroup>>& avrtGroups() {
  static std::vector<std::shared_ptr<AvrtOrderGroup>> groups;
  return groups;
}

std::atomic<uint64_t> gNextGroupHandleId{0x1000u};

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
    dxca::protocol::ScopedHierarchicalLock lock(avrtMutex(), dxca::protocol::LockLevel::Voice);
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

std::shared_ptr<AvrtOrderGroup> findGroupLocked(HANDLE h) {
  if (!h) {
    return {};
  }
  const uint64_t targetId = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(h));
  for (const auto& g : avrtGroups()) {
    if (g && g->handleId == targetId) {
      return g;
    }
  }
  return {};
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

HANDLE WINAPI AvSetMmMaxThreadCharacteristicsA(LPCSTR FirstTask, LPCSTR SecondTask,
                                               LPDWORD TaskIndex) {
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

HANDLE WINAPI AvSetMmMaxThreadCharacteristicsW(LPCWSTR FirstTask, LPCWSTR SecondTask,
                                               LPDWORD TaskIndex) {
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
  bool hasRemainingForThread = false;
  AvrtTaskProfile remainingProfile{};
  {
    dxca::protocol::ScopedHierarchicalLock lock(avrtMutex(), dxca::protocol::LockLevel::Voice);
    auto& regs = avrtRegs();
    bool removedWasOldestForThread = false;
    for (auto it = regs.begin(); it != regs.end(); ++it) {
      if (*it == reinterpret_cast<AvrtRegistration*>(AvrtHandle) &&
          (*it)->handleTag == 0x41565254u) {
        removed = *it;
        removedWasOldestForThread = true;
        for (auto prev = regs.begin(); prev != it; ++prev) {
          if (*prev && (*prev)->threadId == removed->threadId) {
            removedWasOldestForThread = false;
            break;
          }
        }
        regs.erase(it);
        break;
      }
    }
    if (removed) {
      bool propagatedPrevPrio = false;
      for (auto it = regs.begin(); it != regs.end(); ++it) {
        AvrtRegistration* other = *it;
        if (other && other->threadId == removed->threadId) {
          // If the oldest registration on this thread is reverted while newer ones remain,
          // hand off the true pre-MMCSS baseline priority to the oldest surviving handle.
          if (removedWasOldestForThread && !propagatedPrevPrio) {
            other->prevWinPriority = removed->prevWinPriority;
            propagatedPrevPrio = true;
          }
          AvrtTaskProfile eff{};
          (void)resolveAvrtPriority(other->baseProfile, static_cast<int32_t>(other->curPriority),
                                    eff);
          if (!hasRemainingForThread) {
            remainingProfile = eff;
            hasRemainingForThread = true;
          } else {
            remainingProfile = combineMaxAvrtTask(remainingProfile, eff);
          }
        }
      }
    }
  }
  if (!removed) {
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
  }
  if (removed->threadId == GetCurrentThreadId()) {
    if (hasRemainingForThread) {
      SetThreadPriority(GetCurrentThread(), remainingProfile.winThreadPriority);
      (void)winedxca_set_thread_qos(remainingProfile.qosClass, remainingProfile.relativePriority,
                                    remainingProfile.periodUs);
    } else {
      SetThreadPriority(GetCurrentThread(), removed->prevWinPriority);
      (void)winedxca_set_thread_qos(DXCA_THREAD_QOS_DEFAULT, 0, 0u);
    }
  }
  removed->handleTag = 0u;
  delete removed;
  return TRUE;
}

WINBOOL WINAPI AvSetMmThreadPriority(HANDLE AvrtHandle, AVRT_PRIORITY Priority) {
  AvrtTaskProfile effective{};
  bool hasEffective = false;
  DWORD ownerTid = 0u;
  {
    dxca::protocol::ScopedHierarchicalLock lock(avrtMutex(), dxca::protocol::LockLevel::Voice);
    AvrtRegistration* reg = findRegistrationLocked(AvrtHandle);
    if (!reg) {
      SetLastError(ERROR_INVALID_HANDLE);
      return FALSE;
    }
    AvrtTaskProfile probe{};
    if (!resolveAvrtPriority(reg->baseProfile, static_cast<int32_t>(Priority), probe)) {
      SetLastError(ERROR_INVALID_PARAMETER);
      return FALSE;
    }
    reg->curPriority = Priority;
    ownerTid = reg->threadId;
    // Recombine all active registrations for this thread so lowering one handle
    // never downgrades a concurrent higher-priority registration on the same thread.
    for (AvrtRegistration* other : avrtRegs()) {
      if (other && other->threadId == ownerTid) {
        AvrtTaskProfile eff{};
        (void)resolveAvrtPriority(other->baseProfile, static_cast<int32_t>(other->curPriority),
                                  eff);
        if (!hasEffective) {
          effective = eff;
          hasEffective = true;
        } else {
          effective = combineMaxAvrtTask(effective, eff);
        }
      }
    }
  }
  if (hasEffective && ownerTid == GetCurrentThreadId()) {
    SetThreadPriority(GetCurrentThread(), effective.winThreadPriority);
    (void)winedxca_set_thread_qos(effective.qosClass, effective.relativePriority,
                                  effective.periodUs);
  }
  return TRUE;
}

WINBOOL WINAPI AvQuerySystemResponsiveness(HANDLE AvrtHandle, PULONG SystemResponsivenessValue) {
  if (!SystemResponsivenessValue) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
  }
  {
    dxca::protocol::ScopedHierarchicalLock lock(avrtMutex(), dxca::protocol::LockLevel::Voice);
    if (!findRegistrationLocked(AvrtHandle)) {
      SetLastError(ERROR_INVALID_HANDLE);
      return FALSE;
    }
  }
  *SystemResponsivenessValue = 20u;
  return TRUE;
}

WINBOOL WINAPI AvRtCreateThreadOrderingGroup(PHANDLE Context, PLARGE_INTEGER Period,
                                             GUID* ThreadOrderingGuid, PLARGE_INTEGER Timeout) {
  return AvRtCreateThreadOrderingGroupExW(Context, Period, ThreadOrderingGuid, Timeout, nullptr);
}

WINBOOL WINAPI AvRtCreateThreadOrderingGroupExA(PHANDLE Context, PLARGE_INTEGER Period,
                                                GUID* ThreadOrderingGuid, PLARGE_INTEGER Timeout,
                                                LPCSTR TaskName) {
  if (TaskName) {
    wchar_t wideBuf[128] = {};
    const int n = MultiByteToWideChar(CP_ACP, 0, TaskName, -1, wideBuf, 128);
    if (n <= 0) {
      SetLastError(ERROR_INVALID_TASK_NAME);
      return FALSE;
    }
    return AvRtCreateThreadOrderingGroupExW(Context, Period, ThreadOrderingGuid, Timeout, wideBuf);
  }
  return AvRtCreateThreadOrderingGroupExW(Context, Period, ThreadOrderingGuid, Timeout, nullptr);
}

WINBOOL WINAPI AvRtCreateThreadOrderingGroupExW(PHANDLE Context, PLARGE_INTEGER Period,
                                                GUID* ThreadOrderingGuid, PLARGE_INTEGER,
                                                LPCWSTR TaskName) {
  if (!dxca::generated::system_guards::validateAvrtCreateGroupArgs(
          Context != nullptr, Period != nullptr, Period ? Period->QuadPart : 0,
          ThreadOrderingGuid != nullptr)) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
  }
  if (TaskName) {
    AvrtTaskProfile prof{};
    if (!lookupAvrtTaskWide(TaskName, prof)) {
      SetLastError(ERROR_INVALID_TASK_NAME);
      return FALSE;
    }
  }
  auto g = std::make_shared<AvrtOrderGroup>();
  g->handleId = gNextGroupHandleId.fetch_add(1u, std::memory_order_relaxed);
  g->periodHns = Period->QuadPart;
  LARGE_INTEGER freq{}, now{};
  if (QueryPerformanceFrequency(&freq) && freq.QuadPart > 0) {
    g->qpcFreq = freq.QuadPart;
    if (QueryPerformanceCounter(&now)) {
      g->nextTickQpc.store(now.QuadPart, std::memory_order_relaxed);
    }
  }
  // Manual-reset event signaled only upon group deletion to wake blocked waiters.
  g->wakeEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  static std::atomic<uint32_t> gSeq{1u};
  if (ThreadOrderingGuid->Data1 == 0u && ThreadOrderingGuid->Data2 == 0u &&
      ThreadOrderingGuid->Data3 == 0u) {
    ThreadOrderingGuid->Data1 = 0x44584300u + gSeq.fetch_add(1u, std::memory_order_relaxed);
    ThreadOrderingGuid->Data2 = 0x4156u;
    ThreadOrderingGuid->Data3 = 0x5254u;
  }
  g->groupGuid = *ThreadOrderingGuid;
  const HANDLE opaque = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(g->handleId));
  {
    dxca::protocol::ScopedHierarchicalLock lock(avrtMutex(), dxca::protocol::LockLevel::Voice);
    avrtGroups().push_back(std::move(g));
  }
  *Context = opaque;
  return TRUE;
}

WINBOOL WINAPI AvRtDeleteThreadOrderingGroup(HANDLE Context) {
  std::shared_ptr<AvrtOrderGroup> removed;
  {
    dxca::protocol::ScopedHierarchicalLock lock(avrtMutex(), dxca::protocol::LockLevel::Voice);
    const uint64_t targetId = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(Context));
    auto& groups = avrtGroups();
    for (auto it = groups.begin(); it != groups.end(); ++it) {
      if (*it && (*it)->handleId == targetId) {
        removed = std::move(*it);
        groups.erase(it);
        break;
      }
    }
  }
  if (!removed) {
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
  }
  removed->deleted.store(true, std::memory_order_release);
  if (removed->wakeEvent) {
    SetEvent(removed->wakeEvent);
  }
  return TRUE;
}

WINBOOL WINAPI AvRtJoinThreadOrderingGroup(PHANDLE Context, GUID* ThreadOrderingGuid, WINBOOL) {
  if (!Context || !ThreadOrderingGuid) {
    SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
  }
  dxca::protocol::ScopedHierarchicalLock lock(avrtMutex(), dxca::protocol::LockLevel::Voice);
  for (const auto& g : avrtGroups()) {
    if (g && std::memcmp(&g->groupGuid, ThreadOrderingGuid, sizeof(GUID)) == 0) {
      g->memberCount = dxca::generated::system_guards::stepAvrtGroupMembers(g->memberCount, true);
      *Context = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(g->handleId));
      return TRUE;
    }
  }
  SetLastError(ERROR_INVALID_HANDLE);
  return FALSE;
}

WINBOOL WINAPI AvRtLeaveThreadOrderingGroup(HANDLE Context) {
  std::shared_ptr<AvrtOrderGroup> g;
  {
    dxca::protocol::ScopedHierarchicalLock lock(avrtMutex(), dxca::protocol::LockLevel::Voice);
    g = findGroupLocked(Context);
    if (!g) {
      SetLastError(ERROR_INVALID_HANDLE);
      return FALSE;
    }
    g->memberCount = dxca::generated::system_guards::stepAvrtGroupMembers(g->memberCount, false);
  }
  const DWORD tid = GetCurrentThreadId();
  dxca::protocol::ScopedHierarchicalLock tLock(g->targetMu, dxca::protocol::LockLevel::Xapo);
  g->threadTargets.erase(std::remove_if(g->threadTargets.begin(), g->threadTargets.end(),
                                        [tid](const auto& kv) { return kv.first == tid; }),
                         g->threadTargets.end());
  return TRUE;
}

WINBOOL WINAPI AvRtWaitOnThreadOrderingGroup(HANDLE Context) {
  std::shared_ptr<AvrtOrderGroup> g;
  {
    dxca::protocol::ScopedHierarchicalLock lock(avrtMutex(), dxca::protocol::LockLevel::Voice);
    g = findGroupLocked(Context);
  }
  if (!g || g->deleted.load(std::memory_order_acquire)) {
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
  }
  if (g->qpcFreq > 0 && g->periodHns > 0) {
    const uint64_t qpcFreq = static_cast<uint64_t>(g->qpcFreq);
    const uint64_t pHns = static_cast<uint64_t>(g->periodHns);
    const uint64_t periodTicks =
        dxca::generated::system_guards::computeAvrtPeriodTicks(pHns, qpcFreq);
    const DWORD tid = GetCurrentThreadId();
    uint64_t targetTicks = 0ull;
    {
      dxca::protocol::ScopedHierarchicalLock tLock(g->targetMu, dxca::protocol::LockLevel::Xapo);
      bool found = false;
      for (const auto& kv : g->threadTargets) {
        if (kv.first == tid) {
          targetTicks = kv.second;
          found = true;
          break;
        }
      }
      if (!found) {
        LARGE_INTEGER initNow{};
        const uint64_t base = QueryPerformanceCounter(&initNow)
                                  ? static_cast<uint64_t>(std::max<int64_t>(0, initNow.QuadPart))
                                  : 0ull;
        targetTicks = base + periodTicks;
        g->threadTargets.push_back({tid, targetTicks});
      }
    }
    for (;;) {
      LARGE_INTEGER nowLi{};
      if (!QueryPerformanceCounter(&nowLi)) {
        break;
      }
      const uint64_t nowTicks = static_cast<uint64_t>(std::max<int64_t>(0, nowLi.QuadPart));
      const auto step = dxca::generated::frontend_math::avrtComputePacing(
          nowTicks, targetTicks, periodTicks, qpcFreq, 1000u);
      targetTicks = step.nextTargetTicks;
      if (step.waitMs > 0u) {
        const DWORD waitMs = static_cast<DWORD>(step.waitMs);
        if (g->wakeEvent) {
          const DWORD wr = WaitForSingleObject(g->wakeEvent, waitMs);
          if (wr == WAIT_OBJECT_0 || g->deleted.load(std::memory_order_acquire)) {
            SetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
          }
        } else {
          Sleep(waitMs);
        }
      }
      if (step.completed) {
        break;
      }
    }
    {
      dxca::protocol::ScopedHierarchicalLock tLock(g->targetMu, dxca::protocol::LockLevel::Xapo);
      for (auto& kv : g->threadTargets) {
        if (kv.first == tid) {
          kv.second = targetTicks;
          break;
        }
      }
    }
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
