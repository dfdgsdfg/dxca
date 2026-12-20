// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dxca/coreaudio/coremidi_input.hpp"
#include "dxca/protocol/wire_validate.hpp"

#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace dxca::coreaudio {

namespace {

constexpr size_t kMaxMidiInQueueEvents = 1024u;
constexpr const char* kVirtualInName = "dxca Virtual In";
constexpr const char* kVirtualOutName = "dxca Virtual Out";

uint64_t monotonicNowNs() noexcept {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

bool queryEndpointNameUtf8(MIDIEndpointRef endpoint, char* outUtf8, uint32_t cap) {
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
  const Boolean ok = CFStringGetCString(str, outUtf8, static_cast<CFIndex>(cap),
                                        kCFStringEncodingUTF8);
  CFRelease(str);
  return ok != false && outUtf8[0] != '\0';
}

bool isSelfVirtualOutSource(MIDIEndpointRef endpoint) {
  char name[128]{};
  return queryEndpointNameUtf8(endpoint, name, sizeof(name)) && std::strcmp(name, kVirtualOutName) == 0;
}

}  // namespace

CoreMidiInput::~CoreMidiInput() {
  close();
  std::lock_guard<std::mutex> lock(mu_);
  if (virtualDest_ != 0u) {
    MIDIEndpointDispose(virtualDest_);
    virtualDest_ = 0u;
  }
  if (client_ != 0u) {
    MIDIClientDispose(client_);
    client_ = 0u;
  }
}

void CoreMidiInput::ensureVirtualDestLocked() {
  if (!virtualPortEnabled_ || virtualDest_ != 0u) {
    return;
  }
  if (client_ == 0u) {
    if (MIDIClientCreate(CFSTR("dxca CoreMIDI Client"), nullptr, nullptr, &client_) != noErr ||
        client_ == 0u) {
      return;
    }
  }
  if (MIDIDestinationCreate(client_, CFSTR("dxca Virtual In"), &CoreMidiInput::midiReadCallback,
                            this, &virtualDest_) != noErr) {
    virtualDest_ = 0u;
  }
}

std::vector<MIDIEndpointRef> CoreMidiInput::collectRealSourcesLocked() const {
  std::vector<MIDIEndpointRef> out;
  const ItemCount count = MIDIGetNumberOfSources();
  out.reserve(static_cast<size_t>(count));
  for (ItemCount i = 0u; i < count; ++i) {
    const MIDIEndpointRef ep = MIDIGetSource(i);
    if (ep != 0u && !isSelfVirtualOutSource(ep)) {
      out.push_back(ep);
    }
  }
  return out;
}

void CoreMidiInput::setVirtualPortEnabled(bool enabled) {
  std::lock_guard<std::mutex> lock(mu_);
  virtualPortEnabled_ = enabled;
  if (enabled) {
    ensureVirtualDestLocked();
  } else if (virtualDest_ != 0u) {
    MIDIEndpointDispose(virtualDest_);
    virtualDest_ = 0u;
  }
}

MIDIEndpointRef CoreMidiInput::virtualDestEndpointForTest() const {
  std::lock_guard<std::mutex> lock(mu_);
  return virtualDest_;
}

uint32_t CoreMidiInput::getNumDevices() const {
  std::lock_guard<std::mutex> lock(mu_);
  const uint32_t realCount = static_cast<uint32_t>(collectRealSourcesLocked().size());
  if (virtualDest_ != 0u) {
    return realCount + 1u;
  }
  return realCount > 0u ? realCount : 1u;
}

bool CoreMidiInput::getDeviceName(uint32_t index, char* outUtf8, uint32_t cap) const {
  if (!outUtf8 || cap == 0u) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mu_);
  const auto realSources = collectRealSourcesLocked();
  if (index < realSources.size()) {
    if (!queryEndpointNameUtf8(realSources[index], outUtf8, cap)) {
      std::snprintf(outUtf8, cap, "CoreMIDI Source %u", static_cast<unsigned>(index));
    }
    return true;
  }
  if (virtualDest_ != 0u && index == realSources.size()) {
    std::snprintf(outUtf8, cap, "%s", kVirtualInName);
    return true;
  }
  if (realSources.empty() && index == 0u) {
    std::snprintf(outUtf8, cap, "dxca CoreMIDI In");
    return true;
  }
  return false;
}

bool CoreMidiInput::open(uint32_t deviceIndex, bool virtualFallbackOnly) {
  std::lock_guard<std::mutex> lock(mu_);
  teardownLocked();

  if (!virtualFallbackOnly) {
    ensureVirtualDestLocked();
  }
  const auto realSources = collectRealSourcesLocked();
  const uint32_t numDevs = (virtualDest_ != 0u)
                               ? static_cast<uint32_t>(realSources.size() + 1u)
                               : (realSources.empty() ? 1u : static_cast<uint32_t>(realSources.size()));
  if (deviceIndex >= numDevs) {
    return false;
  }

  const bool openVirtual =
      !virtualFallbackOnly && virtualDest_ != 0u && deviceIndex == realSources.size();
  if (!virtualFallbackOnly && !openVirtual) {
    if (client_ == 0u) {
      (void)MIDIClientCreate(CFSTR("dxca CoreMIDI Client"), nullptr, nullptr, &client_);
    }
    if (client_ != 0u &&
        MIDIInputPortCreate(client_, CFSTR("dxca CoreMIDI Input"), &CoreMidiInput::midiReadCallback,
                            this, &inputPort_) == noErr &&
        inputPort_ != 0u && deviceIndex < realSources.size()) {
      connectedSource_ = realSources[deviceIndex];
      if (connectedSource_ != 0u) {
        if (MIDIPortConnectSource(inputPort_, connectedSource_, nullptr) != noErr) {
          connectedSource_ = 0u;
        }
      }
    }
  }

  open_ = true;
  started_ = false;
  openedIndex_ = deviceIndex;
  startNs_ = monotonicNowNs();
  queue_.clear();
  sysExAccum_.clear();
  inSysEx_ = false;
  return true;
}

void CoreMidiInput::close() {
  std::lock_guard<std::mutex> lock(mu_);
  teardownLocked();
}

bool CoreMidiInput::isOpen() const {
  std::lock_guard<std::mutex> lock(mu_);
  return open_;
}

bool CoreMidiInput::start() {
  std::lock_guard<std::mutex> lock(mu_);
  if (!open_) {
    return false;
  }
  if (!started_) {
    started_ = true;
    startNs_ = monotonicNowNs();
  }
  return true;
}

bool CoreMidiInput::stop() {
  std::lock_guard<std::mutex> lock(mu_);
  if (!open_) {
    return false;
  }
  started_ = false;
  return true;
}

bool CoreMidiInput::reset() {
  std::lock_guard<std::mutex> lock(mu_);
  if (!open_) {
    return false;
  }
  started_ = false;
  queue_.clear();
  sysExAccum_.clear();
  inSysEx_ = false;
  return true;
}

bool CoreMidiInput::pollEvent(DxcaMidiInEvent* outEvent) {
  if (!outEvent) {
    return false;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (!open_ || !started_ || queue_.empty()) {
    return false;
  }
  *outEvent = queue_.front();
  queue_.pop_front();
  return true;
}

bool CoreMidiInput::injectTestEvent(uint32_t shortMsg,
                                    const uint8_t* sysExData,
                                    uint32_t sysExBytes) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!open_ || !started_) {
    return false;
  }
  DxcaMidiInEvent ev{};
  ev.timestampMs = elapsedMsLocked();
  if (sysExData && sysExBytes > 0u) {
    ev.isSysEx = 1u;
    ev.dataBytes = std::min<uint32_t>(sysExBytes, sizeof(ev.data));
    std::memcpy(ev.data, sysExData, ev.dataBytes);
  } else {
    ev.isSysEx = 0u;
    ev.shortMsg = shortMsg;
  }
  pushEventLocked(ev);
  return true;
}

uint64_t CoreMidiInput::droppedEvents() const {
  std::lock_guard<std::mutex> lock(mu_);
  return droppedEvents_;
}

void CoreMidiInput::ingestPacketList(const MIDIPacketList* pktList) {
  if (!pktList) {
    return;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (!open_ || !started_) {
    return;
  }
  const MIDIPacket* pkt = &pktList->packet[0];
  for (UInt32 p = 0u; p < pktList->numPackets; ++p) {
    const UInt16 len = pkt->length;
    uint16_t i = 0u;
    while (i < len) {
      const uint8_t b = pkt->data[i];
      if (inSysEx_) {
        static_assert(sizeof(DxcaMidiInEvent::data) == dxca::protocol::kMidiInMaxSysExBytes);
        const auto step = dxca::protocol::stepMidiInSysEx(
            static_cast<uint32_t>(sysExAccum_.size()), b);
        if (b >= 0xF8u) {
          // System Realtime messages may be interleaved inside SysEx without aborting it.
          DxcaMidiInEvent rtEv{};
          rtEv.isSysEx = 0u;
          rtEv.timestampMs = elapsedMsLocked();
          rtEv.shortMsg = static_cast<uint32_t>(b);
          pushEventLocked(rtEv);
          ++i;
          inSysEx_ = step.nextInSysEx;
          continue;
        }
        if (step.appendByte) {
          sysExAccum_.push_back(b);
        }
        const bool consumeByte = !(step.emitEvent && b != 0xF7u);
        if (consumeByte) {
          ++i;
        }
        if (step.emitEvent) {
          DxcaMidiInEvent ev{};
          ev.isSysEx = 1u;
          ev.timestampMs = elapsedMsLocked();
          ev.dataBytes = static_cast<uint32_t>(sysExAccum_.size());
          std::memcpy(ev.data, sysExAccum_.data(), ev.dataBytes);
          pushEventLocked(ev);
          sysExAccum_.clear();
        }
        inSysEx_ = step.nextInSysEx;
        continue;
      }

      if (b == 0xF0u) {
        inSysEx_ = true;
        sysExAccum_.clear();
        sysExAccum_.push_back(b);
        ++i;
        continue;
      }

      const uint32_t msgLen = dxca::protocol::encodeMidiShortMsgLen(b);
      if (msgLen == 1u) {
        DxcaMidiInEvent ev{};
        ev.isSysEx = 0u;
        ev.timestampMs = elapsedMsLocked();
        ev.shortMsg = static_cast<uint32_t>(b);
        pushEventLocked(ev);
        ++i;
      } else if (msgLen == 2u) {
        if (i + 1u < len) {
          DxcaMidiInEvent ev{};
          ev.isSysEx = 0u;
          ev.timestampMs = elapsedMsLocked();
          ev.shortMsg = static_cast<uint32_t>(b) | (static_cast<uint32_t>(pkt->data[i + 1u]) << 8u);
          pushEventLocked(ev);
          i = static_cast<uint16_t>(i + 2u);
        } else {
          break;
        }
      } else if (msgLen == 3u) {
        if (i + 2u < len) {
          DxcaMidiInEvent ev{};
          ev.isSysEx = 0u;
          ev.timestampMs = elapsedMsLocked();
          ev.shortMsg = static_cast<uint32_t>(b) | (static_cast<uint32_t>(pkt->data[i + 1u]) << 8u) |
                        (static_cast<uint32_t>(pkt->data[i + 2u]) << 16u);
          pushEventLocked(ev);
          i = static_cast<uint16_t>(i + 3u);
        } else {
          break;
        }
      } else {
        ++i;
      }
    }
    pkt = MIDIPacketNext(pkt);
  }
}

void CoreMidiInput::teardownLocked() {
  if (inputPort_ != 0u && connectedSource_ != 0u) {
    (void)MIDIPortDisconnectSource(inputPort_, connectedSource_);
  }
  connectedSource_ = 0u;
  if (inputPort_ != 0u) {
    (void)MIDIPortDispose(inputPort_);
    inputPort_ = 0u;
  }
  if (!virtualPortEnabled_ && virtualDest_ != 0u) {
    (void)MIDIEndpointDispose(virtualDest_);
    virtualDest_ = 0u;
  }
  if (!virtualPortEnabled_ && client_ != 0u) {
    (void)MIDIClientDispose(client_);
    client_ = 0u;
  }
  open_ = false;
  started_ = false;
  openedIndex_ = 0u;
  queue_.clear();
  sysExAccum_.clear();
  inSysEx_ = false;
}

void CoreMidiInput::pushEventLocked(const DxcaMidiInEvent& ev) {
  if (queue_.size() >= kMaxMidiInQueueEvents) {
    queue_.pop_front();
    ++droppedEvents_;
  }
  queue_.push_back(ev);
}

uint32_t CoreMidiInput::elapsedMsLocked() const noexcept {
  const uint64_t now = monotonicNowNs();
  return (now > startNs_) ? static_cast<uint32_t>((now - startNs_) / 1000000ull) : 0u;
}

void CoreMidiInput::midiReadCallback(const MIDIPacketList* pktlist,
                                     void* readProcRefCon,
                                     void*) {
  auto* self = static_cast<CoreMidiInput*>(readProcRefCon);
  if (self) {
    self->ingestPacketList(pktlist);
  }
}

}  // namespace dxca::coreaudio
