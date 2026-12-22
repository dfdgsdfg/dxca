// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-WINMM-1.1 | lean: DxcaCore.FrontendProtocols, DxcaCore.RtPeripherals | tla: MidiInFifo.tla
#include "coreaudio/coremidi_input.hpp"
#include "generated/frontend_math.generated.hpp"
#include "protocol/com_lifecycle.hpp"
#include "protocol/wire_validate.hpp"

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

struct MidiInTableRow {
  const char* fromState;
  const char* event;
  const char* nextState;
  bool allowed;
  bool clearsQueue;
};

constexpr bool kMidiInDropOnFull =
#define DXCA_MIDI_IN_TRANSITION(FromSt, Evt, NextSt, Allow, Clr)
#define DXCA_MIDI_IN_OVERFLOW_POLICY(DropOnFull) (DropOnFull)
#include "generated/midi_in_fifo_table.generated.inc"
#undef DXCA_MIDI_IN_OVERFLOW_POLICY
#undef DXCA_MIDI_IN_TRANSITION
    ;

bool stepMidiInFifoTable(bool started, const char* event, bool& outNextStarted,
                         bool& outClears) noexcept {
  static constexpr MidiInTableRow kRows[] = {
#define DXCA_MIDI_IN_TRANSITION(FromSt, Evt, NextSt, Allow, Clr) {FromSt, Evt, NextSt, Allow, Clr},
#define DXCA_MIDI_IN_OVERFLOW_POLICY(DropOnFull)
#include "generated/midi_in_fifo_table.generated.inc"
#undef DXCA_MIDI_IN_OVERFLOW_POLICY
#undef DXCA_MIDI_IN_TRANSITION
  };
  const char* cur = started ? "Started" : "Stopped";
  for (const auto& r : kRows) {
    if (std::strcmp(r.fromState, cur) == 0 && std::strcmp(r.event, event) == 0) {
      outNextStarted = (std::strcmp(r.nextState, "Started") == 0);
      outClears = r.clearsQueue;
      return r.allowed;
    }
  }
  outNextStarted = started;
  outClears = false;
  return false;
}

uint64_t monotonicNowNs() noexcept {
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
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
  const Boolean ok =
      CFStringGetCString(str, outUtf8, static_cast<CFIndex>(cap), kCFStringEncodingUTF8);
  CFRelease(str);
  return ok != false && outUtf8[0] != '\0';
}

bool isSelfVirtualOutSource(MIDIEndpointRef endpoint) {
  char name[128]{};
  return queryEndpointNameUtf8(endpoint, name, sizeof(name)) &&
         std::strcmp(name, kVirtualOutName) == 0;
}

}  // namespace

CoreMidiInput::~CoreMidiInput() {
  DetachedMidiHandles detached{};
  {
    protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
    detached = detachTeardownLocked(true);
  }
  disposeDetachedHandles(detached);
}

void CoreMidiInput::disposeDetachedHandles(const DetachedMidiHandles& h) noexcept {
  if (h.inputPort != 0u && h.connectedSource != 0u) {
    (void)MIDIPortDisconnectSource(h.inputPort, h.connectedSource);
  }
  if (h.inputPort != 0u) {
    (void)MIDIPortDispose(h.inputPort);
  }
  if (h.virtualDest != 0u) {
    (void)MIDIEndpointDispose(h.virtualDest);
  }
  if (h.client != 0u) {
    (void)MIDIClientDispose(h.client);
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
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfunction-effects"
#endif
  // CoreMIDI dispatches MIDIReadProc on its own non-AUHAL input thread; ingestPacketList
  // synchronizes with pollEvent via mu_ and is intentionally outside the AUHAL IOProc.
  if (MIDIDestinationCreate(client_, CFSTR("dxca Virtual In"), &CoreMidiInput::midiReadCallback,
                            this, &virtualDest_) != noErr) {
    virtualDest_ = 0u;
  }
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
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
  MIDIEndpointRef disposeDest = 0u;
  {
    protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
    virtualPortEnabled_ = enabled;
    if (enabled) {
      ensureVirtualDestLocked();
    } else if (virtualDest_ != 0u) {
      disposeDest = virtualDest_;
      virtualDest_ = 0u;
    }
  }
  if (disposeDest != 0u) {
    (void)MIDIEndpointDispose(disposeDest);
  }
}

MIDIEndpointRef CoreMidiInput::virtualDestEndpointForTest() const {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  return virtualDest_;
}

uint32_t CoreMidiInput::getNumDevices() const {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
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
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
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
  DetachedMidiHandles detached{};
  {
    protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
    detached = detachTeardownLocked(false);
  }
  disposeDetachedHandles(detached);

  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);

  if (!virtualFallbackOnly) {
    ensureVirtualDestLocked();
  }
  const auto realSources = collectRealSourcesLocked();
  const uint32_t numDevs =
      (virtualDest_ != 0u) ? static_cast<uint32_t>(realSources.size() + 1u)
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
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfunction-effects"
#endif
    if (client_ != 0u &&
        MIDIInputPortCreate(client_, CFSTR("dxca CoreMIDI Input"), &CoreMidiInput::midiReadCallback,
                            this, &inputPort_) == noErr &&
        inputPort_ != 0u && deviceIndex < realSources.size()) {
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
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
  DetachedMidiHandles detached{};
  {
    protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
    detached = detachTeardownLocked(false);
  }
  disposeDetachedHandles(detached);
}

bool CoreMidiInput::isOpen() const {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  return open_;
}

bool CoreMidiInput::start() {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (!open_) {
    return false;
  }
  bool nextStarted = started_;
  bool clears = false;
  if (stepMidiInFifoTable(started_, "StartMidi", nextStarted, clears)) {
    started_ = nextStarted;
    startNs_ = monotonicNowNs();
  }
  return true;
}

bool CoreMidiInput::stop() {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (!open_) {
    return false;
  }
  bool nextStarted = started_;
  bool clears = false;
  if (stepMidiInFifoTable(started_, "StopMidi", nextStarted, clears)) {
    started_ = nextStarted;
  }
  return true;
}

bool CoreMidiInput::reset() {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (!open_) {
    return false;
  }
  bool nextStarted = started_;
  bool clears = false;
  (void)stepMidiInFifoTable(started_, "ResetMidi", nextStarted, clears);
  started_ = false;
  if (clears) {
    queue_.clear();
    sysExAccum_.clear();
    inSysEx_ = false;
  }
  return true;
}

bool CoreMidiInput::pollEvent(DxcaMidiInEvent* outEvent) {
  if (!outEvent) {
    return false;
  }
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  if (!dxca::generated::frontend_math::midiInCanPoll(open_, started_,
                                                     static_cast<uint32_t>(queue_.size()))) {
    return false;
  }
  *outEvent = queue_.front();
  queue_.pop_front();
  return true;
}

bool CoreMidiInput::injectTestEvent(uint32_t shortMsg, const uint8_t* sysExData,
                                    uint32_t sysExBytes) {
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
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
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
  return droppedEvents_;
}

void CoreMidiInput::ingestPacketList(const MIDIPacketList* pktList) {
  if (!pktList) {
    return;
  }
  protocol::ScopedHierarchicalLock lock(mu_, protocol::LockLevel::Xapo);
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
        const auto step =
            dxca::protocol::stepMidiInSysEx(static_cast<uint32_t>(sysExAccum_.size()), b);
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
        runningStatus_ = 0u;
        sysExAccum_.clear();
        sysExAccum_.push_back(b);
        ++i;
        continue;
      }

      // MIDI 1.0 Running Status: channel status (0x80..0xEF) persists across data-only messages,
      // System Common (0xF0..0xF7) clears it, and System Realtime (0xF8..0xFF) preserves it.
      uint8_t statusByte = b;
      bool usedRunningStatus = false;
      if ((b & 0x80u) == 0u) {
        if (runningStatus_ >= 0x80u && runningStatus_ <= 0xEFu) {
          statusByte = runningStatus_;
          usedRunningStatus = true;
        } else {
          ++i;
          continue;
        }
      } else if (b <= 0xEFu) {
        runningStatus_ = b;
      } else if (b < 0xF8u) {
        runningStatus_ = 0u;
      }

      const uint32_t msgLen = dxca::protocol::encodeMidiShortMsgLen(statusByte);
      if (msgLen == 1u) {
        DxcaMidiInEvent ev{};
        ev.isSysEx = 0u;
        ev.timestampMs = elapsedMsLocked();
        ev.shortMsg = static_cast<uint32_t>(statusByte);
        pushEventLocked(ev);
        ++i;
      } else if (msgLen == 2u || msgLen == 3u) {
        const uint32_t needData = msgLen - 1u;
        uint8_t dataBytes[2] = {0u, 0u};
        uint32_t gotData = 0u;
        uint16_t j = usedRunningStatus ? i : static_cast<uint16_t>(i + 1u);
        bool aborted = false;
        while (j < len && gotData < needData) {
          const uint8_t d = pkt->data[j];
          if (d >= 0xF8u) {
            // Interleaved System Realtime byte inside a multi-byte short message.
            DxcaMidiInEvent rtEv{};
            rtEv.isSysEx = 0u;
            rtEv.timestampMs = elapsedMsLocked();
            rtEv.shortMsg = static_cast<uint32_t>(d);
            pushEventLocked(rtEv);
            ++j;
            continue;
          }
          if ((d & 0x80u) != 0u) {
            // New status byte truncates the incomplete short message; re-dispatch at j.
            aborted = true;
            break;
          }
          dataBytes[gotData++] = static_cast<uint8_t>(d & 0x7Fu);
          ++j;
        }
        if (gotData == needData) {
          DxcaMidiInEvent ev{};
          ev.isSysEx = 0u;
          ev.timestampMs = elapsedMsLocked();
          ev.shortMsg = static_cast<uint32_t>(statusByte) |
                        (static_cast<uint32_t>(dataBytes[0]) << 8u) |
                        (static_cast<uint32_t>(dataBytes[1]) << 16u);
          pushEventLocked(ev);
          i = j;
        } else if (aborted) {
          i = j;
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

CoreMidiInput::DetachedMidiHandles CoreMidiInput::detachTeardownLocked(bool forceAll) {
  DetachedMidiHandles h{};
  h.inputPort = inputPort_;
  h.connectedSource = connectedSource_;
  inputPort_ = 0u;
  connectedSource_ = 0u;
  if ((forceAll || !virtualPortEnabled_) && virtualDest_ != 0u) {
    h.virtualDest = virtualDest_;
    virtualDest_ = 0u;
  }
  if ((forceAll || !virtualPortEnabled_) && client_ != 0u) {
    h.client = client_;
    client_ = 0u;
  }
  open_ = false;
  started_ = false;
  openedIndex_ = 0u;
  queue_.clear();
  sysExAccum_.clear();
  inSysEx_ = false;
  runningStatus_ = 0u;
  return h;
}

void CoreMidiInput::pushEventLocked(const DxcaMidiInEvent& ev) {
  const auto plan = dxca::generated::frontend_math::midiInPushPlan(
      started_, static_cast<uint32_t>(queue_.size()), static_cast<uint32_t>(kMaxMidiInQueueEvents));
  if (!plan.accept) {
    return;
  }
  if (kMidiInDropOnFull && plan.dropOldest && !queue_.empty()) {
    queue_.pop_front();
    ++droppedEvents_;
  }
  queue_.push_back(ev);
}

uint32_t CoreMidiInput::elapsedMsLocked() const noexcept {
  const uint64_t now = monotonicNowNs();
  return (now > startNs_) ? static_cast<uint32_t>((now - startNs_) / 1000000ull) : 0u;
}

void CoreMidiInput::midiReadCallback(const MIDIPacketList* pktlist, void* readProcRefCon, void*) {
  auto* self = static_cast<CoreMidiInput*>(readProcRefCon);
  if (self) {
    self->ingestPacketList(pktlist);
  }
}

}  // namespace dxca::coreaudio
