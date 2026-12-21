// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "dxca/audio_c.h"

#include <CoreMIDI/CoreMIDI.h>

#include <cstdint>
#include <deque>
#include <mutex>
#include <vector>

namespace dxca::coreaudio {

// Clean-room CoreMIDI input endpoint manager bridging MIDI 1.0 sources to a bounded FIFO queue.
class CoreMidiInput {
 public:
  CoreMidiInput() = default;
  ~CoreMidiInput();

  CoreMidiInput(const CoreMidiInput&) = delete;
  CoreMidiInput& operator=(const CoreMidiInput&) = delete;

  uint32_t getNumDevices() const;
  bool getDeviceName(uint32_t index, char* outUtf8, uint32_t cap) const;

  void setVirtualPortEnabled(bool enabled);
  MIDIEndpointRef virtualDestEndpointForTest() const;

  bool open(uint32_t deviceIndex, bool virtualFallbackOnly = false);
  void close();
  bool isOpen() const;

  bool start();
  bool stop();
  bool reset();

  bool pollEvent(DxcaMidiInEvent* outEvent);
  bool injectTestEvent(uint32_t shortMsg, const uint8_t* sysExData, uint32_t sysExBytes);
  uint64_t droppedEvents() const;

  void ingestPacketList(const MIDIPacketList* pktList);

 private:
  struct DetachedMidiHandles {
    MIDIPortRef inputPort = 0u;
    MIDIEndpointRef connectedSource = 0u;
    MIDIEndpointRef virtualDest = 0u;
    MIDIClientRef client = 0u;
  };
  static void disposeDetachedHandles(const DetachedMidiHandles& h) noexcept;

  void ensureVirtualDestLocked();
  std::vector<MIDIEndpointRef> collectRealSourcesLocked() const;
  DetachedMidiHandles detachTeardownLocked(bool forceAll = false);
  void pushEventLocked(const DxcaMidiInEvent& ev);
  uint32_t elapsedMsLocked() const noexcept;

  static void midiReadCallback(const MIDIPacketList* pktlist,
                               void* readProcRefCon,
                               void* srcConnRefCon);

  mutable std::mutex mu_;
  bool virtualPortEnabled_ = false;
  bool open_ = false;
  bool started_ = false;
  uint32_t openedIndex_ = 0u;
  uint64_t startNs_ = 0u;
  MIDIClientRef client_ = 0u;
  MIDIPortRef inputPort_ = 0u;
  MIDIEndpointRef connectedSource_ = 0u;
  MIDIEndpointRef virtualDest_ = 0u;
  std::deque<DxcaMidiInEvent> queue_{};
  std::vector<uint8_t> sysExAccum_{};
  bool inSysEx_ = false;
  uint8_t runningStatus_ = 0u;
  uint64_t droppedEvents_ = 0u;
};

}  // namespace dxca::coreaudio
