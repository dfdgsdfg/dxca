// SPDX-License-Identifier: LGPL-2.1-or-later
#include "coreaudio/coremidi_input.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <thread>

namespace {

void requireCheck(bool cond, const char* expr, int line) {
  if (!cond) {
    std::fprintf(stderr, "[coremidi-in-spec] FAIL line %d: %s\n", line, expr);
    std::exit(1);
  }
}

#define DXCA_REQUIRE(expr) requireCheck(static_cast<bool>(expr), #expr, __LINE__)

void testCoreMidiVirtualFallbackAndFifo() {
  dxca::coreaudio::CoreMidiInput in;
  const uint32_t count = in.getNumDevices();
  DXCA_REQUIRE(count >= 1u);

  char name[128]{};
  DXCA_REQUIRE(in.getDeviceName(0u, name, sizeof(name)));
  DXCA_REQUIRE(name[0] != '\0');
  DXCA_REQUIRE(!in.getDeviceName(count + 4u, name, sizeof(name)));

  // Use virtual fallback in native unit tests to avoid external CoreMIDI device side effects.
  DXCA_REQUIRE(in.open(0u, true));
  DXCA_REQUIRE(in.isOpen());
  DXCA_REQUIRE(in.start());

  for (uint32_t i = 0u; i < 8u; ++i) {
    const uint32_t msg = 0x00403C90u + (i << 8u);
    DXCA_REQUIRE(in.injectTestEvent(msg, nullptr, 0u));
  }
  const uint8_t sysEx[5] = {0xF0u, 0x7Du, 0x11u, 0x22u, 0xF7u};
  DXCA_REQUIRE(in.injectTestEvent(0u, sysEx, sizeof(sysEx)));

  DxcaMidiInEvent ev{};
  for (uint32_t i = 0u; i < 8u; ++i) {
    DXCA_REQUIRE(in.pollEvent(&ev));
    DXCA_REQUIRE(ev.isSysEx == 0u);
    DXCA_REQUIRE(ev.shortMsg == (0x00403C90u + (i << 8u)));
  }
  DXCA_REQUIRE(in.pollEvent(&ev));
  DXCA_REQUIRE(ev.isSysEx == 1u);
  DXCA_REQUIRE(ev.dataBytes == sizeof(sysEx));
  DXCA_REQUIRE(std::memcmp(ev.data, sysEx, sizeof(sysEx)) == 0);
  DXCA_REQUIRE(!in.pollEvent(&ev));

  DXCA_REQUIRE(in.stop());
  DXCA_REQUIRE(!in.injectTestEvent(0x00403C90u, nullptr, 0u));
  DXCA_REQUIRE(in.start());
  DXCA_REQUIRE(in.injectTestEvent(0x00003C80u, nullptr, 0u));
  DXCA_REQUIRE(in.reset());
  DXCA_REQUIRE(!in.pollEvent(&ev));
  in.close();
  DXCA_REQUIRE(!in.isOpen());
}

void testCoreMidiPacketListParsing() {
  dxca::coreaudio::CoreMidiInput in;
  DXCA_REQUIRE(in.open(0u, true));
  DXCA_REQUIRE(in.start());

  alignas(4) uint8_t raw[sizeof(MIDIPacketList) + 64]{};
  auto* list = reinterpret_cast<MIDIPacketList*>(raw);
  list->numPackets = 1u;
  list->packet[0].timeStamp = 0ull;
  list->packet[0].length = 11u;
  const uint8_t bytes[11] = {
      0x90u, 0x3Cu, 0x7Fu,                       // Note On C4
      0xC0u, 0x05u,                              // Program Change (2 bytes)
      0xF0u, 0x7Eu, 0x7Fu, 0x09u, 0x01u, 0xF7u,  // GM SysEx
  };
  std::memcpy(list->packet[0].data, bytes, sizeof(bytes));
  in.ingestPacketList(list);

  DxcaMidiInEvent ev{};
  DXCA_REQUIRE(in.pollEvent(&ev));
  DXCA_REQUIRE(ev.isSysEx == 0u && ev.shortMsg == 0x007F3C90u);
  DXCA_REQUIRE(in.pollEvent(&ev));
  DXCA_REQUIRE(ev.isSysEx == 0u && ev.shortMsg == 0x000005C0u);
  DXCA_REQUIRE(in.pollEvent(&ev));
  DXCA_REQUIRE(ev.isSysEx == 1u && ev.dataBytes == 6u);
  DXCA_REQUIRE(ev.data[0] == 0xF0u && ev.data[5] == 0xF7u);
  DXCA_REQUIRE(!in.pollEvent(&ev));

  // SysEx interrupted by Realtime (0xF8) + aborted by Note On (0x90) + Tune Request (0xF6) + reserved 0xF4/0xF5.
  const uint8_t edgeBytes[10] = {
      0xF0u, 0x7Du, 0xF8u, 0x11u,  // SysEx with interleaved Realtime 0xF8
      0x90u, 0x40u, 0x60u,         // Aborts SysEx without being swallowed -> Note On E4
      0xF4u, 0xF5u, 0xF6u,         // Reserved 0xF4/0xF5 skipped, Tune Request 0xF6 emitted
  };
  list->packet[0].length = sizeof(edgeBytes);
  std::memcpy(list->packet[0].data, edgeBytes, sizeof(edgeBytes));
  in.ingestPacketList(list);

  DXCA_REQUIRE(in.pollEvent(&ev) && ev.isSysEx == 0u && ev.shortMsg == 0x000000F8u);
  DXCA_REQUIRE(in.pollEvent(&ev) && ev.isSysEx == 1u && ev.dataBytes == 3u && ev.data[0] == 0xF0u &&
               ev.data[1] == 0x7Du && ev.data[2] == 0x11u);
  DXCA_REQUIRE(in.pollEvent(&ev) && ev.isSysEx == 0u && ev.shortMsg == 0x00604090u);
  DXCA_REQUIRE(in.pollEvent(&ev) && ev.isSysEx == 0u && ev.shortMsg == 0x000000F6u);
  DXCA_REQUIRE(!in.pollEvent(&ev));

  in.close();
}

void testVirtualDestLoopback() {
  dxca::coreaudio::CoreMidiInput in;
  in.setVirtualPortEnabled(true);
  const MIDIEndpointRef vDest = in.virtualDestEndpointForTest();
  if (vDest == 0u) {
    in.setVirtualPortEnabled(false);
    return;
  }
  const uint32_t count = in.getNumDevices();
  DXCA_REQUIRE(count >= 1u);
  char name[128]{};
  DXCA_REQUIRE(in.getDeviceName(count - 1u, name, sizeof(name)));
  DXCA_REQUIRE(std::string_view(name) == "dxca Virtual In");
  DXCA_REQUIRE(in.open(count - 1u, false));
  DXCA_REQUIRE(in.start());

  // Send a real CoreMIDI packet from an independent client to "dxca Virtual In".
  MIDIClientRef txClient = 0u;
  MIDIPortRef txPort = 0u;
  if (MIDIClientCreate(CFSTR("dxca Spec Tx Client"), nullptr, nullptr, &txClient) == noErr &&
      txClient != 0u &&
      MIDIOutputPortCreate(txClient, CFSTR("dxca Spec Tx Port"), &txPort) == noErr &&
      txPort != 0u) {
    uint8_t storage[sizeof(MIDIPacketList) + 64]{};
    auto* list = reinterpret_cast<MIDIPacketList*>(storage);
    MIDIPacket* pkt = MIDIPacketListInit(list);
    const uint8_t msg[3] = {0x90u, 0x3Eu, 0x70u};
    pkt = MIDIPacketListAdd(list, sizeof(storage), pkt, 0u, sizeof(msg), msg);
    if (pkt != nullptr && MIDISend(txPort, vDest, list) == noErr) {
      DxcaMidiInEvent ev{};
      bool received = false;
      for (int attempt = 0; attempt < 40; ++attempt) {
        if (in.pollEvent(&ev)) {
          received = true;
          break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
      DXCA_REQUIRE(received && ev.isSysEx == 0u && ev.shortMsg == 0x00703E90u);
    }
    MIDIPortDispose(txPort);
  }
  if (txClient != 0u) {
    MIDIClientDispose(txClient);
  }

  in.close();
  in.setVirtualPortEnabled(false);
}

}  // namespace

int main() {
  testCoreMidiVirtualFallbackAndFifo();
  testCoreMidiPacketListParsing();
  testVirtualDestLoopback();
  std::printf("[coremidi-in-spec] PASS\n");
  return 0;
}
