// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-WINMM-1.1 | lean: DxcaCore.RtPeripherals
#include "coreaudio/coremidi_output.hpp"
#include "protocol/com_lifecycle.hpp"
#include "protocol/wire_validate.hpp"

#include <CoreFoundation/CoreFoundation.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace dxca::coreaudio {

namespace {

constexpr const char* kVirtualOutName = "dxca Virtual Out";
constexpr const char* kVirtualInName = "dxca Virtual In";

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

bool isSelfVirtualInputDest(MIDIEndpointRef endpoint) {
  char name[128]{};
  return queryDestNameUtf8(endpoint, name, sizeof(name)) && std::strcmp(name, kVirtualInName) == 0;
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
  const uint32_t len = dxca::protocol::encodeMidiShortMsgLen(status);
  if (len == 0u) {
    return 0u;
  }
  outBytes[0] = status;
  if (len >= 2u) {
    outBytes[1] = static_cast<uint8_t>((shortMsg >> 8u) & 0x7Fu);
  }
  if (len >= 3u) {
    outBytes[2] = static_cast<uint8_t>((shortMsg >> 16u) & 0x7Fu);
  }
  return len;
}

bool CoreMidiOutput::ensureClientLocked() {
  if (client_ == 0u) {
    if (MIDIClientCreate(CFSTR("dxca CoreMIDI Out Client"), nullptr, nullptr, &client_) != noErr ||
        client_ == 0u) {
      return false;
    }
  }
  return true;
}

bool CoreMidiOutput::ensurePortLocked() {
  if (!ensureClientLocked()) {
    return false;
  }
  if (outputPort_ == 0u) {
    if (MIDIOutputPortCreate(client_, CFSTR("dxca CoreMIDI Output Port"), &outputPort_) != noErr ||
        outputPort_ == 0u) {
      return false;
    }
  }
  return true;
}

void CoreMidiOutput::ensureVirtualSourceLocked() {
  if (!virtualPortEnabled_ || virtualSource_ != 0u) {
    return;
  }
  if (!ensureClientLocked()) {
    return;
  }
  if (MIDISourceCreate(client_, CFSTR("dxca Virtual Out"), &virtualSource_) != noErr) {
    virtualSource_ = 0u;
  }
}

std::vector<MIDIEndpointRef> CoreMidiOutput::collectRealDestsLocked() const {
  std::vector<MIDIEndpointRef> out;
  const ItemCount count = MIDIGetNumberOfDestinations();
  out.reserve(static_cast<size_t>(count));
  for (ItemCount i = 0u; i < count; ++i) {
    const MIDIEndpointRef ep = MIDIGetDestination(i);
    if (ep != 0u && !isSelfVirtualInputDest(ep)) {
      out.push_back(ep);
    }
  }
  return out;
}

void CoreMidiOutput::setVirtualPortEnabled(bool enabled) {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  virtualPortEnabled_ = enabled;
  if (enabled) {
    ensureVirtualSourceLocked();
  } else if (virtualSource_ != 0u) {
    for (auto& s : slots_) {
      if (s.open && s.isVirtualSource) {
        s = OutSlot{};
      }
    }
    MIDIEndpointDispose(virtualSource_);
    virtualSource_ = 0u;
  }
}

MIDIEndpointRef CoreMidiOutput::virtualSourceEndpointForTest() const {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  return virtualSource_;
}

uint32_t CoreMidiOutput::getNumDevices() const {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  const uint32_t realCount = static_cast<uint32_t>(collectRealDestsLocked().size());
  return realCount + (virtualSource_ != 0u ? 1u : 0u);
}

bool CoreMidiOutput::getDeviceName(uint32_t index, char* outUtf8, uint32_t cap) const {
  if (!outUtf8 || cap == 0u) {
    return false;
  }
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  const auto realDests = collectRealDestsLocked();
  if (index < realDests.size()) {
    if (!queryDestNameUtf8(realDests[index], outUtf8, cap)) {
      std::snprintf(outUtf8, cap, "CoreMIDI Output %u", static_cast<unsigned>(index));
    }
    return true;
  }
  if (virtualSource_ != 0u && index == realDests.size()) {
    std::snprintf(outUtf8, cap, "%s", kVirtualOutName);
    return true;
  }
  return false;
}

bool CoreMidiOutput::open(uint32_t destIndex, uint32_t* outSlot) {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  ensureVirtualSourceLocked();
  const auto realDests = collectRealDestsLocked();
  const bool openVirtual = (virtualSource_ != 0u && destIndex == realDests.size());
  if (destIndex >= realDests.size() && !openVirtual) {
    return false;
  }

  MIDIEndpointRef ep = 0u;
  if (openVirtual) {
    ep = virtualSource_;
  } else {
    ep = realDests[destIndex];
    if (ep == 0u || !ensurePortLocked()) {
      return false;
    }
  }

  for (uint32_t s = 1u; s < kMaxOutSlots; ++s) {
    if (!slots_[s].open) {
      slots_[s].open = true;
      slots_[s].isVirtualSource = openVirtual;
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
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (endpoint != 0u && !ensurePortLocked()) {
    return false;
  }
  for (uint32_t s = 1u; s < kMaxOutSlots; ++s) {
    if (!slots_[s].open) {
      slots_[s].open = true;
      slots_[s].isVirtualSource = false;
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
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  observerFn_ = fn;
  observerCtx_ = ctx;
}

void CoreMidiOutput::close(uint32_t slot) {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (slot > 0u && slot < kMaxOutSlots) {
    slots_[slot] = OutSlot{};
  }
}

void CoreMidiOutput::closeAll() {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  for (auto& s : slots_) {
    s = OutSlot{};
  }
  if (virtualSource_ != 0u) {
    MIDIEndpointDispose(virtualSource_);
    virtualSource_ = 0u;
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

bool CoreMidiOutput::sendBytesLocked(const OutSlot& slot, const uint8_t* data, uint32_t byteCount) {
  if (!data || byteCount == 0u || byteCount > kMaxSysExBytes) {
    return false;
  }
  if (observerFn_) {
    observerFn_(observerCtx_, data, byteCount);
  }
  if (slot.endpoint == 0u) {
    return !slot.isVirtualSource;
  }

  if (!slot.isVirtualSource && !ensurePortLocked()) {
    return false;
  }

  // Chunk payloads into <= 4096-byte MIDIPacketList calls so SysEx payloads up to
  // kMaxSysExBytes (65536) never exceed CoreMIDI's UInt16 MIDIPacket::length limit.
  constexpr uint32_t kMaxChunkBytes = 4096u;
  std::vector<uint8_t> packetStorage(sizeof(MIDIPacketList) + kMaxChunkBytes + 64u, 0u);
  uint32_t offset = 0u;
  while (offset < byteCount) {
    const uint32_t chunk = std::min<uint32_t>(byteCount - offset, kMaxChunkBytes);
    auto* pktList = reinterpret_cast<MIDIPacketList*>(packetStorage.data());
    MIDIPacket* pkt = MIDIPacketListInit(pktList);
    pkt = MIDIPacketListAdd(pktList, packetStorage.size(), pkt, 0u, chunk, data + offset);
    if (!pkt) {
      return false;
    }
    const OSStatus status = slot.isVirtualSource ? MIDIReceived(slot.endpoint, pktList)
                                                 : MIDISend(outputPort_, slot.endpoint, pktList);
    if (status != noErr) {
      return false;
    }
    offset += chunk;
  }
  return true;
}

bool CoreMidiOutput::sendShortMsg(uint32_t slot, uint32_t shortMsg) {
  uint8_t bytes[3]{};
  const uint32_t len = encodeShortMsgBytes(shortMsg, bytes);
  if (len == 0u) {
    return false;
  }
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (slot == 0u || slot >= kMaxOutSlots || !slots_[slot].open) {
    return false;
  }
  return sendBytesLocked(slots_[slot], bytes, len);
}

bool CoreMidiOutput::sendSysEx(uint32_t slot, const uint8_t* data, uint32_t byteCount) {
  if (!data || byteCount < 2u || byteCount > kMaxSysExBytes || data[0] != 0xF0u ||
      data[byteCount - 1u] != 0xF7u) {
    return false;
  }
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (slot == 0u || slot >= kMaxOutSlots || !slots_[slot].open) {
    return false;
  }
  return sendBytesLocked(slots_[slot], data, byteCount);
}

bool CoreMidiOutput::reset(uint32_t slot) {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (slot == 0u || slot >= kMaxOutSlots || !slots_[slot].open) {
    return false;
  }
  const OutSlot target = slots_[slot];
  bool ok = true;
  for (uint8_t ch = 0u; ch < 16u; ++ch) {
    const uint8_t status = static_cast<uint8_t>(0xB0u | ch);
    const uint8_t allSoundOff[3] = {status, 120u, 0u};
    const uint8_t resetCtrl[3] = {status, 121u, 0u};
    const uint8_t allNotesOff[3] = {status, 123u, 0u};
    ok = sendBytesLocked(target, allSoundOff, 3u) && ok;
    ok = sendBytesLocked(target, resetCtrl, 3u) && ok;
    ok = sendBytesLocked(target, allNotesOff, 3u) && ok;
  }
  return ok;
}

}  // namespace dxca::coreaudio
