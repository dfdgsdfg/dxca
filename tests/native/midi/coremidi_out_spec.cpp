// SPDX-License-Identifier: LGPL-2.1-or-later
#include "coreaudio/coremidi_output.hpp"

#include <CoreFoundation/CoreFoundation.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace {

void requireCheck(bool cond, const char* expr, int line) {
  if (!cond) {
    std::fprintf(stderr, "[coremidi-out-spec] FAIL line %d: %s\n", line, expr);
    std::exit(1);
  }
}

#define DXCA_REQUIRE(expr) requireCheck(static_cast<bool>(expr), #expr, __LINE__)

using dxca::coreaudio::CoreMidiOutput;

struct CapturedPackets {
  std::vector<std::vector<uint8_t>> packets;
};

void recordPacket(void* ctx, const uint8_t* bytes, uint32_t len) {
  auto* cap = static_cast<CapturedPackets*>(ctx);
  cap->packets.emplace_back(bytes, bytes + len);
}

void testShortMsgEncoding() {
  uint8_t b[3]{};
  DXCA_REQUIRE(CoreMidiOutput::encodeShortMsgBytes(0x00403C90u, b) == 3u && b[0] == 0x90u &&
               b[1] == 0x3Cu && b[2] == 0x40u);
  DXCA_REQUIRE(CoreMidiOutput::encodeShortMsgBytes(0x000018C2u, b) == 2u && b[0] == 0xC2u &&
               b[1] == 0x18u);
  DXCA_REQUIRE(CoreMidiOutput::encodeShortMsgBytes(0x000000F8u, b) == 1u && b[0] == 0xF8u);
  DXCA_REQUIRE(CoreMidiOutput::encodeShortMsgBytes(0x00407FB0u, b) == 3u && b[0] == 0xB0u &&
               b[1] == 0x7Fu && b[2] == 0x40u);
  DXCA_REQUIRE(CoreMidiOutput::encodeShortMsgBytes(0x0000003Cu, b) == 0u);
  DXCA_REQUIRE(CoreMidiOutput::encodeShortMsgBytes(0x000000F0u, b) == 0u);
  DXCA_REQUIRE(CoreMidiOutput::encodeShortMsgBytes(0x000000F7u, b) == 0u);
}

void testShortSysExAndResetObserver() {
  CoreMidiOutput out;
  CapturedPackets cap;
  out.setPacketObserverForTest(&recordPacket, &cap);

  uint32_t slot = 0u;
  DXCA_REQUIRE(out.openEndpointForTest(0u, &slot));
  DXCA_REQUIRE(slot >= 1u);

  // Note On ch0 note 60 vel 100 + Program Change ch1 prog 24.
  DXCA_REQUIRE(out.sendShortMsg(slot, 0x00643C90u));
  DXCA_REQUIRE(out.sendShortMsg(slot, 0x000018C1u));

  // Roland MT-32 SysEx display text ("F0 41 10 16 12 20 00 00 ... F7").
  const std::vector<uint8_t> mt32SysEx = {
      0xF0u, 0x41u, 0x10u, 0x16u, 0x12u, 0x20u, 0x00u, 0x00u, 0x48u, 0x65u,
      0x6Cu, 0x6Cu, 0x6Fu, 0x20u, 0x4Du, 0x54u, 0x33u, 0x32u, 0x39u, 0xF7u,
  };
  DXCA_REQUIRE(out.sendSysEx(slot, mt32SysEx.data(), static_cast<uint32_t>(mt32SysEx.size())));

  // Reset emits All Sound Off (120), Reset Controllers (121), All Notes Off (123) x 16 channels.
  DXCA_REQUIRE(out.reset(slot));
  DXCA_REQUIRE(cap.packets.size() == 3u + 16u * 3u);
  DXCA_REQUIRE(cap.packets[0] == (std::vector<uint8_t>{0x90u, 0x3Cu, 0x64u}));
  DXCA_REQUIRE(cap.packets[1] == (std::vector<uint8_t>{0xC1u, 0x18u}));
  DXCA_REQUIRE(cap.packets[2] == mt32SysEx);
  DXCA_REQUIRE(cap.packets[3] == (std::vector<uint8_t>{0xB0u, 120u, 0u}));
  DXCA_REQUIRE(cap.packets.back() == (std::vector<uint8_t>{0xBFu, 123u, 0u}));

  out.close(slot);
  DXCA_REQUIRE(!out.sendShortMsg(slot, 0x00643C90u));
}

void testDeviceEnumerationAndVirtualEndpoint() {
  CoreMidiOutput out;
  const uint32_t count = out.getNumDevices();
  char name[128]{};
  DXCA_REQUIRE(!out.getDeviceName(count + 10u, name, sizeof(name)));
  for (uint32_t i = 0u; i < count; ++i) {
    DXCA_REQUIRE(out.getDeviceName(i, name, sizeof(name)));
    DXCA_REQUIRE(name[0] != '\0');
  }

  // Exercise real CoreMIDI MIDISend against a temporary virtual destination when available.
  MIDIClientRef testClient = 0u;
  MIDIEndpointRef vDest = 0u;
  if (MIDIClientCreate(CFSTR("dxca CoreMIDI Spec DestClient"), nullptr, nullptr, &testClient) ==
          noErr &&
      testClient != 0u) {
    auto readFn = [](const MIDIPacketList*, void*, void*) {};
    if (MIDIDestinationCreate(testClient, CFSTR("dxca Test MT32 Dest"), readFn, nullptr, &vDest) ==
            noErr &&
        vDest != 0u) {
      uint32_t slot = 0u;
      if (out.openEndpointForTest(vDest, &slot)) {
        DXCA_REQUIRE(out.sendShortMsg(slot, 0x00643C90u));
        const uint8_t gmReset[] = {0xF0u, 0x7Eu, 0x7Fu, 0x09u, 0x01u, 0xF7u};
        DXCA_REQUIRE(out.sendSysEx(slot, gmReset, sizeof(gmReset)));
        out.close(slot);
      }
      MIDIEndpointDispose(vDest);
    }
    MIDIClientDispose(testClient);
  }

  // Verify auto-created CoreMIDI virtual output source ("dxca Virtual Out") works end-to-end.
  out.setVirtualPortEnabled(true);
  if (out.virtualSourceEndpointForTest() != 0u) {
    const uint32_t vCount = out.getNumDevices();
    DXCA_REQUIRE(vCount >= 1u);
    char vName[128]{};
    DXCA_REQUIRE(out.getDeviceName(vCount - 1u, vName, sizeof(vName)));
    DXCA_REQUIRE(std::string_view(vName) == "dxca Virtual Out");
    uint32_t vSlot = 0u;
    DXCA_REQUIRE(out.open(vCount - 1u, &vSlot));
    DXCA_REQUIRE(vSlot >= 1u);
    DXCA_REQUIRE(out.sendShortMsg(vSlot, 0x00643C90u));
    out.close(vSlot);
  }
  out.setVirtualPortEnabled(false);
}

}  // namespace

int main() {
  testShortMsgEncoding();
  testShortSysExAndResetObserver();
  testDeviceEnumerationAndVirtualEndpoint();
  std::printf("[coremidi-out-spec] PASS\n");
  return 0;
}
