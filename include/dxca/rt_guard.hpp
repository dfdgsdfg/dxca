#pragma once

#include <cstddef>
#include <cstdint>

namespace dxca::rt {

using ViolationHandler = void (*)(std::size_t bytes);

bool isInRtScope() noexcept;
void setViolationHandler(ViolationHandler handler) noexcept;
uint64_t violationCount() noexcept;

class ScopedRtScope {
 public:
  ScopedRtScope() noexcept;
  ~ScopedRtScope() noexcept;

  ScopedRtScope(const ScopedRtScope&) = delete;
  ScopedRtScope& operator=(const ScopedRtScope&) = delete;
};

}  // namespace dxca::rt
