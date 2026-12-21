// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BRG-1.1, F-WASAPI-1.1, F-XA2-1.1 | tla: ComLifecycleAndCallback.tla, LockHierarchy.tla
#pragma once

#include <atomic>
#include <cstdint>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace dxca::protocol {

// Formally modeled by ComLifecycleAndCallback.tla (NoResurrection invariant):
// CAS-based COM reference counter where tryAddRef() fails whenever count == 0,
// making 0 -> 1 resurrection of a destructing COM object structurally impossible.
class TryAddRefCounter {
 public:
  explicit TryAddRefCounter(int32_t initial = 1) noexcept : count_(initial) {}

  int32_t addRef() noexcept {
    return count_.fetch_add(1, std::memory_order_relaxed) + 1;
  }

  // Returns true and increments refcount iff the object is still alive (count > 0).
  bool tryAddRef() noexcept {
    int32_t cur = count_.load(std::memory_order_acquire);
    while (cur > 0) {
      if (count_.compare_exchange_weak(cur, cur + 1, std::memory_order_acq_rel,
                                       std::memory_order_acquire)) {
        return true;
      }
    }
    return false;
  }

  // Returns the decremented reference count (0 means caller must destroy the object).
  int32_t release() noexcept {
    return count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
  }

  int32_t load() const noexcept {
    return count_.load(std::memory_order_acquire);
  }

 private:
  std::atomic<int32_t> count_;
};

#if defined(_WIN32)
// Formally modeled by ComLifecycleAndCallback.tla (NoWorkerUaf invariant):
// Signals stopEvent and joins workerThread unconditionally (INFINITE) before closing handles.
inline void joinWorkerThread(HANDLE& workerThread, HANDLE& stopEvent) noexcept {
  if (stopEvent) {
    SetEvent(stopEvent);
  }
  if (workerThread) {
    WaitForSingleObject(workerThread, INFINITE);
    CloseHandle(workerThread);
    workerThread = nullptr;
  }
  if (stopEvent) {
    CloseHandle(stopEvent);
    stopEvent = nullptr;
  }
}

// Address-ordered dual CRITICAL_SECTION acquisition (LockHierarchy.tla NoAbbaDeadlock).
inline void enterOrderedCriticalSections(CRITICAL_SECTION* a, CRITICAL_SECTION* b) noexcept {
  if (!a && !b) return;
  if (!b || a == b) {
    EnterCriticalSection(a);
    return;
  }
  if (!a) {
    EnterCriticalSection(b);
    return;
  }
  if (reinterpret_cast<uintptr_t>(a) < reinterpret_cast<uintptr_t>(b)) {
    EnterCriticalSection(a);
    EnterCriticalSection(b);
  } else {
    EnterCriticalSection(b);
    EnterCriticalSection(a);
  }
}

inline void leaveOrderedCriticalSections(CRITICAL_SECTION* a, CRITICAL_SECTION* b) noexcept {
  if (!a && !b) return;
  if (!b || a == b) {
    LeaveCriticalSection(a);
    return;
  }
  if (!a) {
    LeaveCriticalSection(b);
    return;
  }
  if (reinterpret_cast<uintptr_t>(a) < reinterpret_cast<uintptr_t>(b)) {
    LeaveCriticalSection(b);
    LeaveCriticalSection(a);
  } else {
    LeaveCriticalSection(a);
    LeaveCriticalSection(b);
  }
}

// Leak-free process-lifetime Win32 DLL cache (eliminates per-call LoadLibraryW refcount leaks).
inline HMODULE loadCachedSystemModule(std::atomic<HMODULE>& slot, const wchar_t* dllName) noexcept {
  HMODULE mod = slot.load(std::memory_order_acquire);
  if (mod != nullptr) {
    return mod;
  }
  HMODULE loaded = LoadLibraryW(dllName);
  if (!loaded) {
    return nullptr;
  }
  HMODULE expected = nullptr;
  if (!slot.compare_exchange_strong(expected, loaded, std::memory_order_acq_rel,
                                    std::memory_order_acquire)) {
    FreeLibrary(loaded);
    return expected;
  }
  return loaded;
}
#endif

}  // namespace dxca::protocol
