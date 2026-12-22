#include "dxca/rt_guard.hpp"

#include <atomic>
#include <cstdlib>
#include <new>

namespace dxca::rt {

namespace {

thread_local uint32_t rtScopeDepth = 0u;
thread_local bool inViolationHandler = false;
std::atomic<ViolationHandler> violationHandler{nullptr};
std::atomic<uint64_t> totalViolations{0u};

void notifyAllocationInRt(std::size_t bytes) noexcept {
  totalViolations.fetch_add(1u, std::memory_order_relaxed);
  if (inViolationHandler) {
    return;
  }
  inViolationHandler = true;
  if (ViolationHandler handler = violationHandler.load(std::memory_order_acquire);
      handler != nullptr) {
    handler(bytes);
  } else {
    std::abort();
  }
  inViolationHandler = false;
}

}  // namespace

bool isInRtScope() noexcept {
  return rtScopeDepth > 0u;
}

void setViolationHandler(ViolationHandler handler) noexcept {
  violationHandler.store(handler, std::memory_order_release);
}

uint64_t violationCount() noexcept {
  return totalViolations.load(std::memory_order_acquire);
}

ScopedRtScope::ScopedRtScope() noexcept {
  ++rtScopeDepth;
}

ScopedRtScope::~ScopedRtScope() noexcept {
  if (rtScopeDepth > 0u) {
    --rtScopeDepth;
  }
}

}  // namespace dxca::rt

#if defined(DXCA_RT_ALLOC_GUARD) && DXCA_RT_ALLOC_GUARD

namespace {

void* guardedMalloc(std::size_t size) {
  if (dxca::rt::isInRtScope()) {
    dxca::rt::notifyAllocationInRt(size);
  }
  const std::size_t allocBytes = (size == 0u) ? 1u : size;
  void* ptr = std::malloc(allocBytes);
  if (ptr == nullptr) {
    std::abort();
  }
  return ptr;
}

}  // namespace

void* operator new(std::size_t size) {
  return guardedMalloc(size);
}

void* operator new[](std::size_t size) {
  return guardedMalloc(size);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
  if (dxca::rt::isInRtScope()) {
    dxca::rt::notifyAllocationInRt(size);
  }
  return std::malloc((size == 0u) ? 1u : size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
  if (dxca::rt::isInRtScope()) {
    dxca::rt::notifyAllocationInRt(size);
  }
  return std::malloc((size == 0u) ? 1u : size);
}

void operator delete(void* ptr) noexcept {
  std::free(ptr);
}

void operator delete[](void* ptr) noexcept {
  std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept {
  std::free(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept {
  std::free(ptr);
}

#endif
