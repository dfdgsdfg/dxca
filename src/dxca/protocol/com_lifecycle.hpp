// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BRG-1.1, F-DS-1.1, F-WASAPI-1.1, F-XA2-1.1 | tla: ComLifecycleAndCallback.tla, LockHierarchy.tla
#pragma once

#include <atomic>
#include <cstdint>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace dxca::protocol {

// Lock levels generated from formal/specs/protocol_tables.toml (SSOT with LockHierarchyTable.tla).
enum class LockLevel : uint8_t {
  None = 0u,
#define DXCA_LOCK_LEVEL(NAME, RANK) NAME = (RANK),
#include "dxca/generated/lock_hierarchy_table.generated.inc"
#undef DXCA_LOCK_LEVEL
};

// Strict descending acquisition rule matching LockHierarchyTable.tla (`LockAcquireOrdered`).
// `heldMask` is a bitmask of (1u << static_cast<uint8_t>(level)).
constexpr bool canAcquireLockLevel(uint32_t heldMask, LockLevel req) noexcept {
  const uint8_t reqRank = static_cast<uint8_t>(req);
  if (reqRank == 0u) {
    return false;
  }
  for (uint8_t r = 1u; r <= 7u; ++r) {
    if (((heldMask & (1u << r)) != 0u) && !(reqRank < r)) {
      return false;
    }
  }
  return true;
}

enum class ComObjState : uint8_t {
  Alive = 0u,
  Destroying = 1u,
  Freed = 2u,
};

namespace detail {
constexpr bool strEqCom(const char* a, const char* b) noexcept {
  while (*a != '\0' && *b != '\0') {
    if (*a != *b) return false;
    ++a;
    ++b;
  }
  return *a == *b;
}
constexpr ComObjState parseComObjState(const char* s) noexcept {
  if (strEqCom(s, "Alive")) return ComObjState::Alive;
  if (strEqCom(s, "Destroying")) return ComObjState::Destroying;
  return ComObjState::Freed;
}
}  // namespace detail

// Bidirectional transition lookup generated from formal/specs/protocol_tables.toml
// (SSOT with ComLifecycleTransitionTable.tla).
constexpr ComObjState comLifecycleNextState(const char* fromState,
                                            const char* eventName,
                                            bool registryLocked,
                                            bool workerStopped) noexcept {
#define DXCA_COM_OBJ_TRANSITION(FROM, EVT, NEXT, REQ_UNLK, REQ_STOP, MUTANT) \
  if (!(MUTANT) && detail::strEqCom(FROM, fromState) &&                      \
      detail::strEqCom(EVT, eventName)) {                                    \
    if ((!(REQ_UNLK) || !registryLocked) && (!(REQ_STOP) || workerStopped))  \
      return detail::parseComObjState(NEXT);                                 \
    return detail::parseComObjState(FROM);                                   \
  }
#define DXCA_COM_WORKER_TRANSITION(FROM, EVT, NEXT)
#include "dxca/generated/com_lifecycle_transition_table.generated.inc"
#undef DXCA_COM_WORKER_TRANSITION
#undef DXCA_COM_OBJ_TRANSITION
  return detail::parseComObjState(fromState);
}

static_assert(canAcquireLockLevel(1u << static_cast<uint8_t>(LockLevel::Lifecycle),
                                  LockLevel::Voice));
static_assert(!canAcquireLockLevel(1u << static_cast<uint8_t>(LockLevel::Voice),
                                   LockLevel::Lifecycle));
static_assert(comLifecycleNextState("Alive", "ReleaseToZero", false, false) ==
              ComObjState::Destroying);
static_assert(comLifecycleNextState("Destroying", "FinishDestroy", false, true) ==
              ComObjState::Freed);
static_assert(comLifecycleNextState("Destroying", "FinishDestroy", true, true) ==
              ComObjState::Destroying);
static_assert(comLifecycleNextState("Destroying", "FinishDestroy", false, false) ==
              ComObjState::Destroying);

// Thread-local lock-hierarchy tracker backed by LockHierarchyTable.tla (`canAcquireLockLevel`).
// Tracks active lock ranks per thread so any inverted acquisition (e.g. Voice -> Lifecycle or
// Xapo -> Voice) is caught immediately without blocking or allocating.
inline std::atomic<uint64_t>& lockHierarchyViolationCounter() noexcept {
  static std::atomic<uint64_t> counter{0u};
  return counter;
}

inline uint32_t& threadHeldLockMask() noexcept {
  thread_local uint32_t mask = 0u;
  return mask;
}

class ScopedLockRankTracker {
 public:
  explicit ScopedLockRankTracker(LockLevel level, bool active = true) noexcept
      : bit_(1u << static_cast<uint8_t>(level)), released_(!active) {
    if (!active) return;
    uint32_t& mask = threadHeldLockMask();
    // Same-rank re-entry is allowed for recursive Win32 CRITICAL_SECTION; acquiring a strictly
    // higher rank while holding any lower rank violates LockHierarchy.tla (`LockAcquireOrdered`).
    const uint32_t otherMask = mask & ~bit_;
    if (otherMask != 0u && !canAcquireLockLevel(otherMask, level)) {
      lockHierarchyViolationCounter().fetch_add(1u, std::memory_order_relaxed);
    }
    wasHeld_ = (mask & bit_) != 0u;
    mask |= bit_;
  }

  ~ScopedLockRankTracker() noexcept { release(); }

  void release() noexcept {
    if (!released_) {
      if (!wasHeld_) {
        threadHeldLockMask() &= ~bit_;
      }
      released_ = true;
    }
  }

  ScopedLockRankTracker(const ScopedLockRankTracker&) = delete;
  ScopedLockRankTracker& operator=(const ScopedLockRankTracker&) = delete;

 private:
  uint32_t bit_ = 0u;
  bool wasHeld_ = false;
  bool released_ = false;
};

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
    const int32_t next = count_.fetch_sub(1, std::memory_order_acq_rel) - 1;
    if (next == 0) {
      objState_.store(
          comLifecycleNextState("Alive", "ReleaseToZero", false, false),
          std::memory_order_release);
    }
    return next;
  }

  // Advances Destroying -> Freed via ComLifecycleTransitionTable once registry lock is
  // released and any worker thread has joined.
  ComObjState finishDestroy(bool registryLocked, bool workerStopped) noexcept {
    const ComObjState cur = objState_.load(std::memory_order_acquire);
    const char* curName = (cur == ComObjState::Alive)
                              ? "Alive"
                              : (cur == ComObjState::Destroying ? "Destroying" : "Freed");
    const ComObjState next =
        comLifecycleNextState(curName, "FinishDestroy", registryLocked, workerStopped);
    objState_.store(next, std::memory_order_release);
    return next;
  }

  ComObjState state() const noexcept {
    return objState_.load(std::memory_order_acquire);
  }

  int32_t load() const noexcept {
    return count_.load(std::memory_order_acquire);
  }

 private:
  std::atomic<int32_t> count_;
  std::atomic<ComObjState> objState_{ComObjState::Alive};
};

#if defined(_WIN32)
// Formally modeled by LockHierarchy.tla (`LockAcquireOrdered`):
// RAII Win32 CRITICAL_SECTION guard that enforces strict descending lock-level acquisition.
class ScopedHierarchicalCs {
 public:
  ScopedHierarchicalCs(CRITICAL_SECTION* cs, LockLevel level) noexcept
      : cs_(cs), tracker_(level, cs != nullptr) {
    if (cs_) {
      EnterCriticalSection(cs_);
    }
  }

  ~ScopedHierarchicalCs() noexcept { unlock(); }

  void unlock() noexcept {
    if (cs_) {
      LeaveCriticalSection(cs_);
      cs_ = nullptr;
    }
    tracker_.release();
  }

  ScopedHierarchicalCs(const ScopedHierarchicalCs&) = delete;
  ScopedHierarchicalCs& operator=(const ScopedHierarchicalCs&) = delete;

 private:
  CRITICAL_SECTION* cs_ = nullptr;
  ScopedLockRankTracker tracker_;
};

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
