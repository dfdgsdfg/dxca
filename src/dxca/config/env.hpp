// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <cstdlib>

namespace dxca::config {

// Centralized environment variable lookup helper. Keep all direct std::getenv
// calls confined to this header so hard-RT and PE frontend layers remain clean.
inline const char* getenvNonEmpty(const char* name) noexcept {
  if (!name || *name == '\0') {
    return nullptr;
  }
  const char* val = std::getenv(name);
  return (val && *val != '\0') ? val : nullptr;
}

}  // namespace dxca::config
