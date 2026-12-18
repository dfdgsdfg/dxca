// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dxca/coreaudio/coremidi_output.hpp"

#include <CoreFoundation/CoreFoundation.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace dxca::coreaudio {

namespace {

bool queryDestNameUtf8(MIDIEndpointRef endpoint, char* outUtf8, uint32_t cap) {
  if (!endpoint || !outUtf8 || cap == 0u) {
    return false;
  }
  CFStringRef str = nullptr;
  OSStatus st = MIDIObjectGetStringProperty(endpoint, kMIDIPropertyDisplayName, &str);
  if (st != noErr || !str) {
    st = MIDIObjectGetStringProperty(endpoint, kMIDIPropertyName, &str);
  }
  if (st != noErr || !str) {
    return false;
  }
  const Boolean ok =
      CFStringGetCString(str, outUtf8, static_cast<CFIndex>(cap), kCFStringEncodingUTF8);
  CFRelease(str);
  return ok != false && outUtf8[0] != '\0';
}

}  // namespace

CoreMidiOutput::~CoreMidiOutput() {
  closeAll();
}

uint32_t CoreMidiOutput::encodeShortMsgBytes(uint32_t shortMsg, uint8_t outBytes[3]) noexcept {
  if (!outBytes) {
    return 0u;
  }
  const uint8_t status = static_cast<uint8_t>(shortMsg & 0xFFu);
  const uint8_t data1 = static_cast<uint8_t>((shortMsg >> 8u) & 0x7Fu);
  const uint8_t data2 = static_cast<uint8_t>((shortMsg >> 16u) & 0x7Fu);
  if (status < 0x80u || status == 0xF0u || status == 0xF7u) {
    return 0u;
  }
  outBytes[0] = status;
  if (status == 0xF6u || status >= 0xF8u) {
    return 1u;
  }
  const uint8_t hi = status & 0xF0u;
  if (hi == 0xC0u || hi == 0xD0u || status == 0xF1u || status == 0xF3u) {
    outBytes[1] = data1;
    return 2u;
  }
  outBytes[1] = data1;
  outBytes[2] = data2;
  return 3u;
}

uint32_t CoreMidiOutput::getNumDevices() const {
  return static_cast<uint32_t>(MIDIGetNumberOfDestinations());
}

bool CoreMidiOutput::getDeviceName(uint32_t index, char* outUtf8, uint32_t cap) const {
  if (!outUtf8 || cap == 0u) {
    return false;
  }
  const ItemCount count = MIDIGetNumberOfDestinations();
  if (index >= static_cast<uint32_t>(count)) {
    return false;
  }
  const MIDIEndpointRef ep = MIDIGetDestination(static_cast<ItemCount>(index));
  if (!queryDestNameUtf8(ep, outUtf8, cap)) {
    std::snprintf(outUtf8, cap, "CoreMIDI Output %u", static_cast<unsigned>(index));
  }
  return true;
}

bool CoreMidiOutput::ensurePortLocked() {
  if (client_ == 0u) {
    if (MIDIClientCreate(CFSTR("dxca CoreMIDI Out Client"), nullptr, nullptr, &client_) != noErr ||
        client_ == 0u) {
      return false;
    }
  }
  if (outputPort_ == 0u) {
    if (MIDIOutputPortCreate(client_, CFSTR("dxca CoreMIDI Output Port"), &outputPort_) != noErr ||
        outputPort_ == 0u) {
      MIDIClientDispose(client_);
      client_ = 0u;
      return false;
    }
  }
  return true;
}

bool CoreMidiOutput::open(uint32_t destIndex, uint32_t* outSlot) {
  std::lock_guard<std::mutex> lock(mu_);
  const ItemCount count = MIDIGetNumberOfDestinations();
  if (destIndex >= static_cast<uint32_t>(count)) {
    return false;
  }
  const MIDIEndpointRef ep = MIDIGetDestination(static_cast<ItemCount>(destIndex));
  if (ep == 0u || !ensurePortLocked()) {
    return false;
  }
  for (uint32_t s = 1u; s < kMaxOutSlots; ++s) {
    if (!slots_[s].open) {
      slots_[s].open = true;
      slots_[s].endpoint = ep;
      if (outSlot) {
        *outSlot = s;
      }
      return true;
    }
  }
  return false;
}

bool CoreMidiOutput::openEndpointForTest(MIDIEndpointRef endpoint, uint32_t* outSlot) {
  std::lock_guard<std::mutex> lock(mu_);
  if (endpoint != 0u && !ensurePortLocked()) {
    return false;
  }
  for (uint32_t s = 1u; s < kMaxOutSlots; ++s) {
    if (!slots_[s].open) {
      slots_[s].open = true;
      slots_[s].endpoint = endpoint;
      if (outSlot) {
        *outSlot = s;
      }
      return true;
    }
  }
  return false;
}

void CoreMidiOutput::setPacketObserverForTest(PacketObserverFn fn, void* ctx) {
  std::lock_guard<std::mutex> lock(mu_);
  observerFn_ = fn;
  observerCtx_ = ctx;
}

void CoreMidiOutput::close(uint32_t slot) {
  std::lock_guard<std::mutex> lock(mu_);
  if (slot > 0u && slot < kMaxOutSlots) {
    slots_[slot] = OutSlot{};
  }
}

void CoreMidiOutput::closeAll() {
  std::lock_guard<std::mutex> lock(mu_);
  for (auto& s : slots_) {
    s = OutSlot{};
  }
  if (outputPort_ != 0u) {
    MIDIPortDispose(outputPort_);
    outputPort_ = 0u;
  }
  if (client_ != 0u) {
    MIDIClientDispose(client_);
    client_ = 0u;
  }
}

bool CoreMidiOutput::sendBytesLocked(MIDIEndpointRef ep, const uint8_t* data, uint32_t byteCount) {
  if (!data || byteCount == 0u || byteCount > kMaxSysExBytes) {
    return false;
  }
  if (observerFn_) {
    observerFn_(observerCtx_, data, byteCount);
  }
  if (ep == 0u) {
    return true;
  }
  if (!ensurePortLocked()) {
    return false;
  }

  std::vector<uint8_t> packetStorage(sizeof(MIDIPacketList) + byteCount + 64u, 0u);
  auto* pktList = reinterpret_cast<MIDIPacketList*>(packetStorage.data());
  MIDIPacket* pkt = MIDIPacketListInit(pktList);
  pkt = MIDIPacketListAdd(pktList, packetStorage.size(), pkt, 0u, byteCount, data);
  if (!pkt) {
    return false;
  }
  return MIDISend(outputPort_, ep, pktList) == noErr;
}

bool CoreMidiOutput::sendShortMsg(uint32_t slot, uint32_t shortMsg) {
  uint8_t bytes[3]{};
  const uint32_t len = encodeShortMsgBytes(shortMsg, bytes);
  if (len == 0u) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (slot == 0u || slot >= kMaxOutSlots || !slots_[slot].open) {
    return false;
  }
  return sendBytesLocked(slots_[slot].endpoint, bytes, len);
}

bool CoreMidiOutput::sendSysEx(uint32_t slot, const uint8_t* data, uint32_t byteCount) {
  std::lock_guard<std::mutex> lock(mu_);
  if (slot == 0u || slot >= kMaxOutSlots || !slots_[slot].open) {
    return false;
  }
  return sendBytesLocked(slots_[slot].endpoint, data, byteCount);
}

bool CoreMidiOutput::reset(uint32_t slot) {
  std::lock_guard<std::mutex> lock(mu_);
  if (slot == 0u || slot >= kMaxOutSlots || !slots_[slot].open) {
    return false;
  }
  const MIDIEndpointRef ep = slots_[slot].endpoint;
  for (uint8_t ch = 0u; ch < 16u; ++ch) {
    const uint8_t status = static_cast<uint8_t>(0xB0u | ch);
    const uint8_t allSoundOff[3] = {status, 120u, 0u};
    const uint8_t resetCtrl[3] = {status, 121u, 0u};
    const uint8_t allNotesOff[3] = {status, 123u, 0u};
    (void)sendBytesLocked(ep, allSoundOff, 3u);
    (void)sendBytesLocked(ep, resetCtrl, 3u);
    (void)sendBytesLocked(ep, allNotesOff, 3u);
  }
  return true;
}

}  // namespace dxca::coreaudio
