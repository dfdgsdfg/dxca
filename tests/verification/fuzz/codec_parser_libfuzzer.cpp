// SPDX-License-Identifier: LGPL-2.1-or-later
#include "codec_parser_fuzz_target.hpp"

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  (void)dxca::fuzz::runCodecParserFuzzInput(data, size, nullptr);
  return 0;
}
