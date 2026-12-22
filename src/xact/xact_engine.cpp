// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 2: XACT global object counter (engine methods live in xact_objects.hpp per vtable version).
#include "xact_objects.hpp"

namespace dxca::xact::com {

std::atomic<LONG> gActiveObjects{0};

}  // namespace dxca::xact::com
