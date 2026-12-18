// SPDX-License-Identifier: LGPL-2.1-or-later
#include "dxca/coreaudio/coremidi_input.hpp"

#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace dxca::coreaudio {

namespace {

constexpr size_t kMaxMidiInQueueEvents = 1024u;

uint64_t monotonicNowNs() noexcept {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

uint32_t channelVoiceDataLen(uint8_t status) noexcept {
  const uint8_t hi = status & 0xF0u;
  if (hi == 0xC0u || hi == 0xD0u) {
    return 1u;
  }
  return 2u;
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

}  // namespace

CoreMidiInput::~CoreMidiInput() {
  close();
}

uint32_t CoreMidiInput::getNumDevices() const {
  const ItemCount count = MIDIGetNumberOfSources();
  return count > 0u ? static_cast<uint32_t>(count) : 1u;
}

bool CoreMidiInput::getDeviceName(uint32_t index, char* outUtf8, uint32_t cap) const {
  if (!outUtf8 || cap == 0u) {
    return false;
  }
  const ItemCount realCount = MIDIGetNumberOfSources();
  if (realCount == 0u) {
    if (index != 0u) {
      return false;
    }
    std::snprintf(outUtf8, cap, "dxca CoreMIDI In");
    return true;
  }
  if (index >= static_cast<uint32_t>(realCount)) {
    return false;
  }
  const MIDIEndpointRef ep = MIDIGetSource(static_cast<ItemCount>(index));
  if (!queryEndpointNameUtf8(ep, outUtf8, cap)) {
    std::snprintf(outUtf8, cap, "CoreMIDI Source %u", static_cast<unsigned>(index));
  }
  return true;
}

bool CoreMidiInput::open(uint32_t deviceIndex, bool virtualFallbackOnly) {
  std::lock_guard<std::mutex> lock(mu_);
  teardownLocked();

  const uint32_t numDevs = getNumDevices();
  if (deviceIndex >= numDevs) {
    return false;
  }

  if (!virtualFallbackOnly) {
    const ItemCount realCount = MIDIGetNumberOfSources();
    CFStringRef clientName = CFSTR("dxca CoreMIDI Client");
    if (MIDIClientCreate(clientName, nullptr, nullptr, &client_) == noErr && client_ != 0u) {
      CFStringRef portName = CFSTR("dxca CoreMIDI Input");
      if (MIDIInputPortCreate(client_, portName, &CoreMidiInput::midiReadCallback, this,
                              &inputPort_) == noErr &&
          inputPort_ != 0u) {
        if (deviceIndex < static_cast<uint32_t>(realCount)) {
          connectedSource_ = MIDIGetSource(static_cast<ItemCount>(deviceIndex));
          if (connectedSource_ != 0u) {
            if (MIDIPortConnectSource(inputPort_, connectedSource_, nullptr) != noErr) {
              connectedSource_ = 0u;
            }
          }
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
        if (b >= 0xF8u) {
          // Real-time byte interleaved inside SysEx; skip in SysEx accumulator.
          ++i;
          continue;
        }
        if (sysExAccum_.size() < sizeof(DxcaMidiInEvent::data)) {
          sysExAccum_.push_back(b);
        }
        ++i;
        if (b == 0xF7u || (b >= 0x80u && b != 0xF7u)) {
          DxcaMidiInEvent ev{};
          ev.isSysEx = 1u;
          ev.timestampMs = elapsedMsLocked();
          ev.dataBytes = static_cast<uint32_t>(sysExAccum_.size());
          std::memcpy(ev.data, sysExAccum_.data(), ev.dataBytes);
          pushEventLocked(ev);
          sysExAccum_.clear();
          inSysEx_ = false;
        }
        continue;
      }

      if (b == 0xF0u) {
        inSysEx_ = true;
        sysExAccum_.clear();
        sysExAccum_.push_back(b);
        ++i;
        continue;
      }

      if (b >= 0x80u && b <= 0xEFu) {
        const uint32_t need = channelVoiceDataLen(b);
        if (static_cast<uint32_t>(i) + need < static_cast<uint32_t>(len)) {
          const uint8_t d1 = pkt->data[i + 1u];
          const uint8_t d2 = (need >= 2u) ? pkt->data[i + 2u] : 0u;
          DxcaMidiInEvent ev{};
          ev.isSysEx = 0u;
          ev.timestampMs = elapsedMsLocked();
          ev.shortMsg = static_cast<uint32_t>(b) | (static_cast<uint32_t>(d1) << 8u) |
                        (static_cast<uint32_t>(d2) << 16u);
          pushEventLocked(ev);
          i = static_cast<uint16_t>(i + 1u + need);
        } else {
          break;
        }
      } else if (b == 0xF1u || b == 0xF3u) {
        if (i + 1u < len) {
          DxcaMidiInEvent ev{};
          ev.timestampMs = elapsedMsLocked();
          ev.shortMsg = static_cast<uint32_t>(b) | (static_cast<uint32_t>(pkt->data[i + 1u]) << 8u);
          pushEventLocked(ev);
          i = static_cast<uint16_t>(i + 2u);
        } else {
          break;
        }
      } else if (b == 0xF2u) {
        if (i + 2u < len) {
          DxcaMidiInEvent ev{};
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
  if (client_ != 0u) {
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
