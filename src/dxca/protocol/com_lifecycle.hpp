// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BRG-1.1, F-DS-1.1, F-WASAPI-1.1, F-XA2-1.1 | tla: ComLifecycleAndCallback.tla, LockHierarchy.tla
#pragma once

#include "dxca/rt_annotations.hpp"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <shared_mutex>
#include <type_traits>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace dxca::protocol {

// Lock levels generated from formal/specs/protocol_tables.toml (SSOT with LockHierarchyTable.tla).
enum class LockLevel : uint8_t {
  None = 0u,
#define DXCA_LOCK_LEVEL(NAME, RANK) NAME = (RANK),
#include "generated/lock_hierarchy_table.generated.inc"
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
constexpr ComObjState comLifecycleNextState(const char* fromState, const char* eventName,
                                            bool registryLocked, bool workerStopped) noexcept {
#define DXCA_COM_OBJ_TRANSITION(FROM, EVT, NEXT, REQ_UNLK, REQ_STOP, MUTANT)                \
  if (!(MUTANT) && detail::strEqCom(FROM, fromState) && detail::strEqCom(EVT, eventName)) { \
    if ((!(REQ_UNLK) || !registryLocked) && (!(REQ_STOP) || workerStopped))                 \
      return detail::parseComObjState(NEXT);                                                \
    return detail::parseComObjState(FROM);                                                  \
  }
#define DXCA_COM_WORKER_TRANSITION(FROM, EVT, NEXT)
#include "generated/com_lifecycle_transition_table.generated.inc"
#undef DXCA_COM_WORKER_TRANSITION
#undef DXCA_COM_OBJ_TRANSITION
  return detail::parseComObjState(fromState);
}

static_assert(canAcquireLockLevel(1u << static_cast<uint8_t>(LockLevel::Callback),
                                  LockLevel::Lifecycle));
static_assert(!canAcquireLockLevel(1u << static_cast<uint8_t>(LockLevel::Lifecycle),
                                   LockLevel::Callback));
static_assert(canAcquireLockLevel(1u << static_cast<uint8_t>(LockLevel::Lifecycle),
                                  LockLevel::Voice));
static_assert(!canAcquireLockLevel(1u << static_cast<uint8_t>(LockLevel::Voice),
                                   LockLevel::Lifecycle));
static_assert(!canAcquireLockLevel(1u << static_cast<uint8_t>(LockLevel::Voice), LockLevel::Voice));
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

inline std::atomic<bool>& lockHierarchyFailFast() noexcept {
  static std::atomic<bool> failFast{false};
  return failFast;
}

inline uint32_t& threadHeldLockMask() noexcept {
  thread_local uint32_t mask = 0u;
  return mask;
}

inline uint32_t* threadHeldRankCounts() noexcept {
  thread_local uint32_t counts[8] = {};
  return counts;
}

class ScopedLockRankTracker {
public:
  ScopedLockRankTracker() noexcept = default;

  explicit ScopedLockRankTracker(LockLevel level, bool active = true,
                                 bool allowSameRank = true) noexcept {
    if (active) {
      acquire(level, allowSameRank);
    }
  }

  ~ScopedLockRankTracker() noexcept { release(); }

  void acquire(LockLevel level, bool allowSameRank = true) noexcept {
    if (!released_) {
      return;
    }
    rank_ = static_cast<uint8_t>(level);
    bit_ = 1u << rank_;
    uint32_t& mask = threadHeldLockMask();
    // Recursive locks (CRITICAL_SECTION / std::recursive_mutex) allow same-rank re-entry;
    // non-recursive locks (std::mutex / std::shared_mutex) enforce strict descending
    // LockAcquireOrdered (`reqRank < r`) against all held ranks including same-rank self-reentry.
    const uint32_t checkMask = allowSameRank ? (mask & ~bit_) : mask;
    if (checkMask != 0u && !canAcquireLockLevel(checkMask, level)) {
      lockHierarchyViolationCounter().fetch_add(1u, std::memory_order_relaxed);
      if (lockHierarchyFailFast().load(std::memory_order_acquire)) {
        std::abort();
      }
    }
    if (rank_ < 8u) {
      ++threadHeldRankCounts()[rank_];
    }
    mask |= bit_;
    released_ = false;
  }

  void release() noexcept {
    if (!released_) {
      if (rank_ < 8u) {
        uint32_t& cnt = threadHeldRankCounts()[rank_];
        if (cnt > 0u) {
          --cnt;
        }
        if (cnt == 0u) {
          threadHeldLockMask() &= ~bit_;
        }
      } else {
        threadHeldLockMask() &= ~bit_;
      }
      released_ = true;
    }
  }

  ScopedLockRankTracker(const ScopedLockRankTracker&) = delete;
  ScopedLockRankTracker& operator=(const ScopedLockRankTracker&) = delete;

private:
  uint8_t rank_ = 0u;
  uint32_t bit_ = 0u;
  bool released_ = true;
};

// Clang Thread-Safety-Analysis (-Wthread-safety) capability wrappers for C++ and Win32 mutexes.
// Zero runtime overhead; pairs compile-time GUARDED_BY / REQUIRES / EXCLUDES / ACQUIRED_BEFORE
// checking with LockHierarchy.tla runtime rank verification via ScopedHierarchicalLock.
class DXCA_CAPABILITY("mutex") Mutex {
public:
  Mutex() = default;
  Mutex(const Mutex&) = delete;
  Mutex& operator=(const Mutex&) = delete;

  void lock() DXCA_ACQUIRE() { mu_.lock(); }
  void unlock() DXCA_RELEASE() { mu_.unlock(); }
  bool try_lock() DXCA_TRY_ACQUIRE(true) { return mu_.try_lock(); }

  std::mutex& native() noexcept { return mu_; }

private:
  std::mutex mu_;
};

class DXCA_CAPABILITY("mutex") RecursiveMutex {
public:
  RecursiveMutex() = default;
  RecursiveMutex(const RecursiveMutex&) = delete;
  RecursiveMutex& operator=(const RecursiveMutex&) = delete;

  void lock() DXCA_ACQUIRE() { mu_.lock(); }
  void unlock() DXCA_RELEASE() { mu_.unlock(); }
  bool try_lock() DXCA_TRY_ACQUIRE(true) { return mu_.try_lock(); }

  std::recursive_mutex& native() noexcept { return mu_; }

private:
  std::recursive_mutex mu_;
};

class DXCA_CAPABILITY("mutex") SharedMutex {
public:
  SharedMutex() = default;
  SharedMutex(const SharedMutex&) = delete;
  SharedMutex& operator=(const SharedMutex&) = delete;

  void lock() DXCA_ACQUIRE() { mu_.lock(); }
  void unlock() DXCA_RELEASE() { mu_.unlock(); }
  void lock_shared() DXCA_ACQUIRE_SHARED() { mu_.lock_shared(); }
  void unlock_shared() DXCA_RELEASE_SHARED() { mu_.unlock_shared(); }

  std::shared_mutex& native() noexcept { return mu_; }

private:
  std::shared_mutex mu_;
};

#if defined(_WIN32)
class DXCA_CAPABILITY("mutex") CriticalSection {
public:
  CriticalSection() noexcept { InitializeCriticalSection(&cs_); }
  ~CriticalSection() noexcept { DeleteCriticalSection(&cs_); }

  CriticalSection(const CriticalSection&) = delete;
  CriticalSection& operator=(const CriticalSection&) = delete;

  void enter() noexcept DXCA_ACQUIRE() { EnterCriticalSection(&cs_); }
  void leave() noexcept DXCA_RELEASE() { LeaveCriticalSection(&cs_); }
  CRITICAL_SECTION* raw() noexcept { return &cs_; }

private:
  CRITICAL_SECTION cs_{};
};
#endif

// Formally modeled by LockHierarchy.tla (`LockAcquireOrdered`):
// RAII template guard for std::mutex / std::recursive_mutex / std::shared_mutex (exclusive)
// unified under the same LockLevel hierarchy as ScopedHierarchicalCs.
template <typename MutexT>
class ScopedHierarchicalLock {
public:
  static constexpr bool kAllowSameRank = std::is_same_v<MutexT, std::recursive_mutex>;

  ScopedHierarchicalLock(MutexT& mu, LockLevel level)
      : level_(level), tracker_(level, true, kAllowSameRank), lock_(mu) {}

  ScopedHierarchicalLock(MutexT& mu, LockLevel level, std::defer_lock_t) noexcept
      : level_(level), tracker_(), lock_(mu, std::defer_lock) {}

  ~ScopedHierarchicalLock() { unlock(); }

  void lock() {
    if (!lock_.owns_lock()) {
      tracker_.acquire(level_, kAllowSameRank);
      lock_.lock();
    }
  }

  void unlock() {
    if (lock_.owns_lock()) {
      lock_.unlock();
      tracker_.release();
    }
  }

  bool owns_lock() const noexcept { return lock_.owns_lock(); }

  // Expose underlying std::unique_lock for std::condition_variable::wait / wait_for.
  std::unique_lock<MutexT>& underlying() noexcept { return lock_; }

  ScopedHierarchicalLock(const ScopedHierarchicalLock&) = delete;
  ScopedHierarchicalLock& operator=(const ScopedHierarchicalLock&) = delete;

private:
  LockLevel level_ = LockLevel::None;
  ScopedLockRankTracker tracker_;
  std::unique_lock<MutexT> lock_;
};

// Clang TSA-checked specializations for dxca::protocol::{Mutex, RecursiveMutex, SharedMutex,
// CriticalSection}.
template <>
class DXCA_SCOPED_CAPABILITY ScopedHierarchicalLock<Mutex> {
public:
  ScopedHierarchicalLock(Mutex& mu, LockLevel level) DXCA_ACQUIRE(mu)
      : tracker_(level, true, false), lock_(mu.native()) {}

  ~ScopedHierarchicalLock() DXCA_RELEASE() {
    if (lock_.owns_lock()) {
      lock_.unlock();
      tracker_.release();
    }
  }

  void unlock() DXCA_RELEASE() {
    if (lock_.owns_lock()) {
      lock_.unlock();
      tracker_.release();
    }
  }

  bool owns_lock() const noexcept { return lock_.owns_lock(); }

  std::unique_lock<std::mutex>& underlying() noexcept { return lock_; }

  ScopedHierarchicalLock(const ScopedHierarchicalLock&) = delete;
  ScopedHierarchicalLock& operator=(const ScopedHierarchicalLock&) = delete;

private:
  ScopedLockRankTracker tracker_;
  std::unique_lock<std::mutex> lock_;
};

template <>
class DXCA_SCOPED_CAPABILITY ScopedHierarchicalLock<RecursiveMutex> {
public:
  ScopedHierarchicalLock(RecursiveMutex& mu, LockLevel level) DXCA_ACQUIRE(mu)
      : tracker_(level, true, true), lock_(mu.native()) {}

  ~ScopedHierarchicalLock() DXCA_RELEASE() {
    if (lock_.owns_lock()) {
      lock_.unlock();
      tracker_.release();
    }
  }

  void unlock() DXCA_RELEASE() {
    if (lock_.owns_lock()) {
      lock_.unlock();
      tracker_.release();
    }
  }

  bool owns_lock() const noexcept { return lock_.owns_lock(); }

  ScopedHierarchicalLock(const ScopedHierarchicalLock&) = delete;
  ScopedHierarchicalLock& operator=(const ScopedHierarchicalLock&) = delete;

private:
  ScopedLockRankTracker tracker_;
  std::unique_lock<std::recursive_mutex> lock_;
};

template <>
class DXCA_SCOPED_CAPABILITY ScopedHierarchicalLock<SharedMutex> {
public:
  ScopedHierarchicalLock(SharedMutex& mu, LockLevel level) DXCA_ACQUIRE(mu)
      : tracker_(level, true, false), lock_(mu.native()) {}

  ~ScopedHierarchicalLock() DXCA_RELEASE() {
    if (lock_.owns_lock()) {
      lock_.unlock();
      tracker_.release();
    }
  }

  void unlock() DXCA_RELEASE() {
    if (lock_.owns_lock()) {
      lock_.unlock();
      tracker_.release();
    }
  }

  bool owns_lock() const noexcept { return lock_.owns_lock(); }

  ScopedHierarchicalLock(const ScopedHierarchicalLock&) = delete;
  ScopedHierarchicalLock& operator=(const ScopedHierarchicalLock&) = delete;

private:
  ScopedLockRankTracker tracker_;
  std::unique_lock<std::shared_mutex> lock_;
};

#if defined(_WIN32)
template <>
class DXCA_SCOPED_CAPABILITY ScopedHierarchicalLock<CriticalSection> {
public:
  ScopedHierarchicalLock(CriticalSection& cs, LockLevel level) noexcept DXCA_ACQUIRE(cs)
      : cs_(&cs), tracker_(level, true, true) {
    EnterCriticalSection(cs_->raw());
  }

  ~ScopedHierarchicalLock() noexcept DXCA_RELEASE() {
    if (cs_) {
      LeaveCriticalSection(cs_->raw());
      cs_ = nullptr;
    }
    tracker_.release();
  }

  void unlock() noexcept DXCA_RELEASE() {
    if (cs_) {
      LeaveCriticalSection(cs_->raw());
      cs_ = nullptr;
    }
    tracker_.release();
  }

  ScopedHierarchicalLock(const ScopedHierarchicalLock&) = delete;
  ScopedHierarchicalLock& operator=(const ScopedHierarchicalLock&) = delete;

private:
  CriticalSection* cs_ = nullptr;
  ScopedLockRankTracker tracker_;
};
#endif

template <typename MutexT>
ScopedHierarchicalLock(MutexT&, LockLevel) -> ScopedHierarchicalLock<MutexT>;

template <typename MutexT>
ScopedHierarchicalLock(MutexT&, LockLevel, std::defer_lock_t) -> ScopedHierarchicalLock<MutexT>;

// Formally modeled by LockHierarchy.tla (`LockAcquireOrdered`):
// RAII shared-reader guard for std::shared_mutex / SharedMutex under the unified LockLevel
// hierarchy.
template <typename SharedMutexT>
class ScopedHierarchicalSharedLock {
public:
  ScopedHierarchicalSharedLock(SharedMutexT& mu, LockLevel level)
      : level_(level), tracker_(level, true, false), lock_(mu) {}

  ~ScopedHierarchicalSharedLock() { unlock(); }

  void unlock() {
    if (lock_.owns_lock()) {
      lock_.unlock();
      tracker_.release();
    }
  }

  bool owns_lock() const noexcept { return lock_.owns_lock(); }

  ScopedHierarchicalSharedLock(const ScopedHierarchicalSharedLock&) = delete;
  ScopedHierarchicalSharedLock& operator=(const ScopedHierarchicalSharedLock&) = delete;

private:
  LockLevel level_ = LockLevel::None;
  ScopedLockRankTracker tracker_;
  std::shared_lock<SharedMutexT> lock_;
};

template <>
class DXCA_SCOPED_CAPABILITY ScopedHierarchicalSharedLock<SharedMutex> {
public:
  ScopedHierarchicalSharedLock(SharedMutex& mu, LockLevel level) DXCA_ACQUIRE_SHARED(mu)
      : tracker_(level, true, false), lock_(mu.native()) {}

  ~ScopedHierarchicalSharedLock() DXCA_RELEASE() {
    if (lock_.owns_lock()) {
      lock_.unlock();
      tracker_.release();
    }
  }

  void unlock() DXCA_RELEASE() {
    if (lock_.owns_lock()) {
      lock_.unlock();
      tracker_.release();
    }
  }

  bool owns_lock() const noexcept { return lock_.owns_lock(); }

  ScopedHierarchicalSharedLock(const ScopedHierarchicalSharedLock&) = delete;
  ScopedHierarchicalSharedLock& operator=(const ScopedHierarchicalSharedLock&) = delete;

private:
  ScopedLockRankTracker tracker_;
  std::shared_lock<std::shared_mutex> lock_;
};

template <typename SharedMutexT>
ScopedHierarchicalSharedLock(SharedMutexT&, LockLevel)
    -> ScopedHierarchicalSharedLock<SharedMutexT>;

// Formally modeled by ComLifecycleAndCallback.tla (NoResurrection invariant):
// CAS-based COM reference counter where tryAddRef() fails whenever count == 0,
// making 0 -> 1 resurrection of a destructing COM object structurally impossible.
class TryAddRefCounter {
public:
  explicit TryAddRefCounter(int32_t initial = 1) noexcept : count_(initial) {}

  int32_t addRef() noexcept { return count_.fetch_add(1, std::memory_order_relaxed) + 1; }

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
      objState_.store(comLifecycleNextState("Alive", "ReleaseToZero", false, false),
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

  ComObjState state() const noexcept { return objState_.load(std::memory_order_acquire); }

  int32_t load() const noexcept { return count_.load(std::memory_order_acquire); }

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
