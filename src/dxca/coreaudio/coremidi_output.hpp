// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <CoreMIDI/CoreMIDI.h>

#include <array>
#include <cstdint>
#include <mutex>
#include <vector>

namespace dxca::coreaudio {

// Clean-room CoreMIDI output endpoint manager for external/virtual MIDI destinations
// (e.g. Munt MT-32, FluidSynth, USB Roland MT-32/SC-55 hardware).
class CoreMidiOutput {
 public:
  static constexpr uint32_t kMaxOutSlots = 16u;
  static constexpr uint32_t kMaxSysExBytes = 65536u;

  using PacketObserverFn = void (*)(void* ctx, const uint8_t* bytes, uint32_t len);

  CoreMidiOutput() = default;
  ~CoreMidiOutput();

  CoreMidiOutput(const CoreMidiOutput&) = delete;
  CoreMidiOutput& operator=(const CoreMidiOutput&) = delete;

  static uint32_t encodeShortMsgBytes(uint32_t shortMsg, uint8_t outBytes[3]) noexcept;

  uint32_t getNumDevices() const;
  bool getDeviceName(uint32_t index, char* outUtf8, uint32_t cap) const;

  void setVirtualPortEnabled(bool enabled);
  MIDIEndpointRef virtualSourceEndpointForTest() const;

  bool open(uint32_t destIndex, uint32_t* outSlot = nullptr);
  bool openEndpointForTest(MIDIEndpointRef endpoint, uint32_t* outSlot = nullptr);
  void setPacketObserverForTest(PacketObserverFn fn, void* ctx);

  void close(uint32_t slot);
  void closeAll();

  bool sendShortMsg(uint32_t slot, uint32_t shortMsg);
  bool sendSysEx(uint32_t slot, const uint8_t* data, uint32_t byteCount);
  bool reset(uint32_t slot);

 private:
  struct OutSlot {
    bool open = false;
    bool isVirtualSource = false;
    MIDIEndpointRef endpoint = 0u;
  };

  bool ensureClientLocked();
  bool ensurePortLocked();
  void ensureVirtualSourceLocked();
  std::vector<MIDIEndpointRef> collectRealDestsLocked() const;
  bool sendBytesLocked(const OutSlot& slot, const uint8_t* data, uint32_t byteCount);

  mutable std::mutex mu_;
  bool virtualPortEnabled_ = false;
  MIDIClientRef client_ = 0u;
  MIDIPortRef outputPort_ = 0u;
  MIDIEndpointRef virtualSource_ = 0u;
  std::array<OutSlot, kMaxOutSlots> slots_{};
  PacketObserverFn observerFn_ = nullptr;
  void* observerCtx_ = nullptr;
};

}  // namespace dxca::coreaudio
