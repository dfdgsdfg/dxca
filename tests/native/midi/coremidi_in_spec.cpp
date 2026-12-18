// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dxca/coreaudio/coremidi_input.hpp"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

void testCoreMidiVirtualFallbackAndFifo() {
  dxca::coreaudio::CoreMidiInput in;
  const uint32_t count = in.getNumDevices();
  assert(count >= 1u);

  char name[128]{};
  assert(in.getDeviceName(0u, name, sizeof(name)));
  assert(name[0] != '\0');
  assert(!in.getDeviceName(count + 4u, name, sizeof(name)));

  // Use virtual fallback in native unit tests to avoid external CoreMIDI device side effects.
  assert(in.open(0u, true));
  assert(in.isOpen());
  assert(in.start());

  for (uint32_t i = 0u; i < 8u; ++i) {
    const uint32_t msg = 0x00403C90u + (i << 8u);
    assert(in.injectTestEvent(msg, nullptr, 0u));
  }
  const uint8_t sysEx[5] = {0xF0u, 0x7Du, 0x11u, 0x22u, 0xF7u};
  assert(in.injectTestEvent(0u, sysEx, sizeof(sysEx)));

  DxcaMidiInEvent ev{};
  for (uint32_t i = 0u; i < 8u; ++i) {
    assert(in.pollEvent(&ev));
    assert(ev.isSysEx == 0u);
    assert(ev.shortMsg == (0x00403C90u + (i << 8u)));
  }
  assert(in.pollEvent(&ev));
  assert(ev.isSysEx == 1u);
  assert(ev.dataBytes == sizeof(sysEx));
  assert(std::memcmp(ev.data, sysEx, sizeof(sysEx)) == 0);
  assert(!in.pollEvent(&ev));

  assert(in.stop());
  assert(!in.injectTestEvent(0x00403C90u, nullptr, 0u));
  assert(in.start());
  assert(in.injectTestEvent(0x00003C80u, nullptr, 0u));
  assert(in.reset());
  assert(!in.pollEvent(&ev));
  in.close();
  assert(!in.isOpen());
}

void testCoreMidiPacketListParsing() {
  dxca::coreaudio::CoreMidiInput in;
  assert(in.open(0u, true));
  assert(in.start());

  alignas(4) uint8_t raw[sizeof(MIDIPacketList) + 64]{};
  auto* list = reinterpret_cast<MIDIPacketList*>(raw);
  list->numPackets = 1u;
  list->packet[0].timeStamp = 0ull;
  list->packet[0].length = 11u;
  const uint8_t bytes[11] = {
      0x90u, 0x3Cu, 0x7Fu,          // Note On C4
      0xC0u, 0x05u,                 // Program Change (2 bytes)
      0xF0u, 0x7Eu, 0x7Fu, 0x09u, 0x01u, 0xF7u,  // GM SysEx
  };
  std::memcpy(list->packet[0].data, bytes, sizeof(bytes));
  in.ingestPacketList(list);

  DxcaMidiInEvent ev{};
  assert(in.pollEvent(&ev));
  assert(ev.isSysEx == 0u && ev.shortMsg == 0x007F3C90u);
  assert(in.pollEvent(&ev));
  assert(ev.isSysEx == 0u && ev.shortMsg == 0x000005C0u);
  assert(in.pollEvent(&ev));
  assert(ev.isSysEx == 1u && ev.dataBytes == 6u);
  assert(ev.data[0] == 0xF0u && ev.data[5] == 0xF7u);
  assert(!in.pollEvent(&ev));

  in.close();
}

}  // namespace

int main() {
  testCoreMidiVirtualFallbackAndFifo();
  testCoreMidiPacketListParsing();
  std::printf("[coremidi-in-spec] PASS\n");
  return 0;
}
