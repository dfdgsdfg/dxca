// SPDX-License-Identifier: LGPL-2.1-or-later
// @formal-binding: F-BRG-1.1, F-BRG-1.2, F-BRG-1.3 | lean: DxcaCore.ControlRing, DxcaCore.BridgeRoundTrip, DxcaCore.SystemGuards | tla: SharedControlRing.tla
#if defined(WINE_UNIX_LIB)

#include "dxca/audio_c.h"
#include "config/env.hpp"
#include "coreaudio/auhal_capture.hpp"
#include "coreaudio/auhal_output.hpp"
#include "coreaudio/coremidi_input.hpp"
#include "coreaudio/coremidi_output.hpp"
#include "coreaudio/dlssynth_midi.hpp"
#include "coreaudio/mach_thread_qos.hpp"
#include "coreaudio/macos_tts.hpp"
#include "generated/system_guards.generated.hpp"
#include "protocol/com_lifecycle.hpp"
#include "runtime/audio_session.hpp"
#include "dxca/wineunixlib.h"
#include "dxca_bridge_ops.generated.h"
#include "winedxca_bridge_args.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

namespace {

struct RegisteredSession {
  std::shared_ptr<dxca::runtime::AudioSession> session;
  std::shared_mutex rpcMu;
  bool closed = false;
};

std::mutex& sessionRegistryMutex() {
  static std::mutex mu;
  return mu;
}

std::unordered_map<uint64_t, std::shared_ptr<RegisteredSession>>& sessionRegistry() {
  static std::unordered_map<uint64_t, std::shared_ptr<RegisteredSession>> map;
  return map;
}

uint64_t& nextSessionId() {
  static uint64_t counter = 1u;
  return counter;
}

std::shared_ptr<RegisteredSession> lookupSession(uint64_t handle) {
  dxca::protocol::ScopedHierarchicalLock lock(sessionRegistryMutex(),
                                              dxca::protocol::LockLevel::Lifecycle);
  auto it = sessionRegistry().find(handle);
  if (it == sessionRegistry().end()) {
    return {};
  }
  return it->second;
}

uint32_t detectHostArch() noexcept {
#if defined(__aarch64__)
  return 2u;
#elif defined(__x86_64__)
  return 1u;
#else
  return 0u;
#endif
}

NTSTATUS unixHandshake(void* rawArgs) {
  if (!rawArgs) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto* args = static_cast<DxcaArgsHandshake*>(rawArgs);
  args->serverInfo.abiHash = DXCA_WINEDXCA_CALL_ABI_HASH;
  args->serverInfo.abiVersion = DXCA_ABI_VERSION;
  args->serverInfo.hostArch = detectHostArch();
  args->serverInfo.capabilities = 1u;
  args->serverInfo.reserved = 0u;

  if (!dxca::generated::system_guards::validateBridgeHandshake(
          args->clientInfo.abiHash, DXCA_WINEDXCA_CALL_ABI_HASH, args->clientInfo.abiVersion,
          DXCA_ABI_VERSION)) {
    args->result = -1;
    return DXCA_STATUS_SUCCESS;
  }
  args->result = 0;
  return DXCA_STATUS_SUCCESS;
}

NTSTATUS unixSessionCreate(void* rawArgs) {
  if (!rawArgs) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto* args = static_cast<DxcaArgsSessionCreate*>(rawArgs);
  if (!dxca::generated::system_guards::validateBridgeSessionCreate(
          args->desc.config.abiVersion, DXCA_ABI_VERSION, args->desc.controlRingAddr,
          args->desc.cursorTableAddr)) {
    args->outSession = 0u;
    args->result = -1;
    return DXCA_STATUS_SUCCESS;
  }

  DxcaSessionCreateDesc safeDesc = args->desc;
  safeDesc.tapWavPathUtf8[sizeof(safeDesc.tapWavPathUtf8) - 1u] = '\0';
  safeDesc.hrtfSofaPathUtf8[sizeof(safeDesc.hrtfSofaPathUtf8) - 1u] = '\0';
  safeDesc.headTrackingSocketUtf8[sizeof(safeDesc.headTrackingSocketUtf8) - 1u] = '\0';

  void* ringPtr = reinterpret_cast<void*>(static_cast<uintptr_t>(safeDesc.controlRingAddr));
  void* poolPtr = reinterpret_cast<void*>(static_cast<uintptr_t>(safeDesc.pcmPoolAddr));
  void* cursorPtr = reinterpret_cast<void*>(static_cast<uintptr_t>(safeDesc.cursorTableAddr));
  void* capturePtr = reinterpret_cast<void*>(static_cast<uintptr_t>(safeDesc.captureRingAddr));

  std::shared_ptr<dxca::runtime::AudioSession> session =
      dxca::runtime::AudioSession::create(safeDesc, ringPtr, poolPtr, cursorPtr, false, capturePtr);
  if (!session) {
    args->outSession = 0u;
    args->result = -2;
    return DXCA_STATUS_SUCCESS;
  }

  auto entry = std::make_shared<RegisteredSession>();
  entry->session = std::move(session);
  dxca::protocol::ScopedHierarchicalLock lock(sessionRegistryMutex(),
                                              dxca::protocol::LockLevel::Lifecycle);
  const uint64_t handle = nextSessionId()++;
  sessionRegistry().emplace(handle, std::move(entry));
  args->outSession = handle;
  args->result = 0;
  return DXCA_STATUS_SUCCESS;
}

NTSTATUS unixSessionDestroy(void* rawArgs) {
  if (!rawArgs) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto* args = static_cast<DxcaArgsSessionDestroy*>(rawArgs);
  std::shared_ptr<RegisteredSession> removed;
  {
    dxca::protocol::ScopedHierarchicalLock lock(sessionRegistryMutex(),
                                                dxca::protocol::LockLevel::Lifecycle);
    auto it = sessionRegistry().find(args->session);
    if (it == sessionRegistry().end()) {
      args->result = -1;
      return DXCA_STATUS_SUCCESS;
    }
    removed = std::move(it->second);
    sessionRegistry().erase(it);
  }
  // Synchronously shut down control thread + CoreAudio AUHAL AND drain all in-flight RPCs
  // before returning so PE VirtualFree(sharedRegion) can never race with Unix memory accesses.
  if (removed && removed->session) {
    removed->session->shutdown();
    dxca::protocol::ScopedHierarchicalLock drainLock(removed->rpcMu,
                                                     dxca::protocol::LockLevel::Lifecycle);
    removed->closed = true;
  }
  removed.reset();
  args->result = 0;
  return DXCA_STATUS_SUCCESS;
}

NTSTATUS unixRingDoorbell(void* rawArgs) {
  if (!rawArgs) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto* args = static_cast<DxcaArgsRingDoorbell*>(rawArgs);
  auto entry = lookupSession(args->session);
  if (!entry || !entry->session) {
    args->result = -1;
    return DXCA_STATUS_SUCCESS;
  }
  dxca::protocol::ScopedHierarchicalSharedLock rpcLock(entry->rpcMu,
                                                       dxca::protocol::LockLevel::Lifecycle);
  if (entry->closed) {
    args->result = -1;
    return DXCA_STATUS_SUCCESS;
  }
  entry->session->ringDoorbell(args->wakeReason);
  args->result = 0;
  return DXCA_STATUS_SUCCESS;
}

NTSTATUS unixSlabAlloc(void* rawArgs) {
  if (!rawArgs) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto* args = static_cast<DxcaArgsSlabAlloc*>(rawArgs);
  args->result = 0;
  return DXCA_STATUS_SUCCESS;
}

NTSTATUS unixSlabRetire(void* rawArgs) {
  if (!rawArgs) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto* args = static_cast<DxcaArgsSlabRetire*>(rawArgs);
  args->result = 0;
  return DXCA_STATUS_SUCCESS;
}

NTSTATUS unixDeviceEnumerate(void* rawArgs) {
  if (!rawArgs) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto* args = static_cast<DxcaArgsDeviceEnumerate*>(rawArgs);
  if (args->isCapture != 0u) {
    args->result =
        dxca::coreaudio::AuhalCapture::enumerateCaptureDevice(args->index, &args->outInfo) ? 0 : -1;
    return DXCA_STATUS_SUCCESS;
  }
  args->result =
      dxca::coreaudio::AuhalOutput::enumerateOutputDevice(args->index, &args->outInfo) ? 0 : -1;
  return DXCA_STATUS_SUCCESS;
}

NTSTATUS unixBufferUploadSync(void* rawArgs) {
  if (!rawArgs) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto* args = static_cast<DxcaArgsBufferUploadSync*>(rawArgs);
  constexpr uint32_t kMaxSyncUploadBytes = 64u * 1024u * 1024u;
  auto entry = lookupSession(args->desc.sessionHandle);
  if (!dxca::generated::system_guards::validateBridgeSyncUpload(
          entry != nullptr && entry->session != nullptr, args->desc.peDataAddr, args->desc.byteSize,
          kMaxSyncUploadBytes)) {
    args->result = -1;
    return DXCA_STATUS_SUCCESS;
  }
  dxca::protocol::ScopedHierarchicalSharedLock rpcLock(entry->rpcMu,
                                                       dxca::protocol::LockLevel::Lifecycle);
  if (entry->closed) {
    args->result = -1;
    return DXCA_STATUS_SUCCESS;
  }
  const void* srcPtr = reinterpret_cast<const void*>(static_cast<uintptr_t>(args->desc.peDataAddr));
  const bool ok = entry->session->uploadBufferSync(
      args->desc.bufferId, args->desc.format, args->desc.sampleRate, srcPtr, args->desc.byteSize);
  args->result = ok ? 0 : -1;
  return DXCA_STATUS_SUCCESS;
}

NTSTATUS unixSessionGetMetrics(void* rawArgs) {
  if (!rawArgs) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto* args = static_cast<DxcaArgsSessionGetMetrics*>(rawArgs);
  auto entry = lookupSession(args->inOutMetrics.sessionHandle);
  if (!entry || !entry->session) {
    args->result = -1;
    return DXCA_STATUS_SUCCESS;
  }
  dxca::protocol::ScopedHierarchicalSharedLock rpcLock(entry->rpcMu,
                                                       dxca::protocol::LockLevel::Lifecycle);
  if (entry->closed) {
    args->result = -1;
    return DXCA_STATUS_SUCCESS;
  }
  entry->session->getMetrics(&args->inOutMetrics.counters);
  args->result = 0;
  return DXCA_STATUS_SUCCESS;
}

dxca::coreaudio::DlsSynthMidi& globalMidiSynth() {
  static dxca::coreaudio::DlsSynthMidi midi;
  return midi;
}

dxca::coreaudio::CoreMidiInput& globalMidiInput() {
  static dxca::coreaudio::CoreMidiInput midiIn;
  return midiIn;
}

dxca::coreaudio::CoreMidiOutput& globalMidiOutput() {
  static dxca::coreaudio::CoreMidiOutput midiOut;
  return midiOut;
}

NTSTATUS unixMidiCommand(void* rawArgs) {
  if (!rawArgs) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto* args = static_cast<DxcaArgsMidiCommand*>(rawArgs);
  auto& midi = globalMidiSynth();
  auto& midiIn = globalMidiInput();
  auto& midiOut = globalMidiOutput();
  static std::mutex gMidiOpenMu;
  static uint32_t gMidiOpenRefs = 0u;
  bool ok = false;
  switch (args->cmd.action) {
    case DXCA_MIDI_ACT_OPEN: {
      if (args->cmd.shortMsg == 0u) {
        const char* envMidi = dxca::config::getenvNonEmpty("DXCA_MIDI_SYNTH");
        if (envMidi && std::strcmp(envMidi, "0") == 0) {
          args->result = -1;
          return DXCA_STATUS_SUCCESS;
        }
      }
      // Check explicit midiSynthEnabled flag encoded from config (0 disables, non-zero enables;
      // callers like direct tests pass shortMsg==0 when unconfigured, so also check PE buffer).
      char sfBuf[512] = {};
      const char* sfPtr = nullptr;
      if (dxca::generated::system_guards::validateBridgeMidiPayload(
              args->cmd.peDataAddr != 0u, args->cmd.dataBytes, 1u,
              static_cast<uint32_t>(sizeof(sfBuf) - 1u))) {
        const auto* src =
            reinterpret_cast<const char*>(static_cast<uintptr_t>(args->cmd.peDataAddr));
        std::memcpy(sfBuf, src, args->cmd.dataBytes);
        sfBuf[args->cmd.dataBytes] = '\0';
        sfPtr = sfBuf;
      }
      if (args->cmd.shortMsg == 2u) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      const float gainDb = static_cast<float>(args->cmd.gainCentiDb) * 0.01f;
      const bool autoDiscover = (args->cmd.shortMsg == 0u) ? true : ((args->cmd.flags & 1u) != 0u);
      {
        dxca::protocol::ScopedHierarchicalLock lk(gMidiOpenMu, dxca::protocol::LockLevel::Voice);
        if (midi.isOpen()) {
          midi.setGainDb(gainDb);
          ++gMidiOpenRefs;
          ok = true;
        } else {
          ok = midi.open(false, sfPtr, gainDb, autoDiscover);
          if (ok) {
            gMidiOpenRefs = 1u;
          }
        }
      }
      break;
    }
    case DXCA_MIDI_ACT_CLOSE: {
      dxca::protocol::ScopedHierarchicalLock lk(gMidiOpenMu, dxca::protocol::LockLevel::Voice);
      if (gMidiOpenRefs > 1u) {
        --gMidiOpenRefs;
      } else {
        gMidiOpenRefs = 0u;
        midi.close();
      }
      ok = true;
      break;
    }
    case DXCA_MIDI_ACT_SHORT_MSG:
      ok = midi.sendShortMsg(args->cmd.shortMsg);
      break;
    case DXCA_MIDI_ACT_SYSEX: {
      if (!dxca::generated::system_guards::validateBridgeMidiPayload(
              args->cmd.peDataAddr != 0u, args->cmd.dataBytes, 1u, 65536u)) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      const auto* ptr =
          reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(args->cmd.peDataAddr));
      ok = midi.sendSysEx(ptr, args->cmd.dataBytes);
      break;
    }
    case DXCA_MIDI_ACT_RESET:
      ok = midi.reset();
      break;
    case DXCA_MIDI_ACT_SET_VOLUME:
      ok = midi.setVolume(args->cmd.shortMsg);
      break;
    case DXCA_MIDI_ACT_GET_VOLUME:
      args->cmd.outValue = midi.getVolume();
      ok = true;
      break;
    case DXCA_MIDI_ACT_IN_GET_NUM_DEVS:
      midiIn.setVirtualPortEnabled((args->cmd.flags & 0x2u) != 0u);
      args->cmd.outValue = midiIn.getNumDevices();
      ok = true;
      break;
    case DXCA_MIDI_ACT_IN_GET_NAME: {
      midiIn.setVirtualPortEnabled((args->cmd.flags & 0x2u) != 0u);
      if (!dxca::generated::system_guards::validateBridgeMidiPayload(
              args->cmd.peDataAddr != 0u, args->cmd.dataBytes, 1u, 512u)) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      auto* dst = reinterpret_cast<char*>(static_cast<uintptr_t>(args->cmd.peDataAddr));
      ok = midiIn.getDeviceName(args->cmd.shortMsg, dst, args->cmd.dataBytes);
      break;
    }
    case DXCA_MIDI_ACT_IN_OPEN:
      midiIn.setVirtualPortEnabled((args->cmd.flags & 0x2u) != 0u);
      ok = midiIn.open(args->cmd.shortMsg, false);
      break;
    case DXCA_MIDI_ACT_IN_CLOSE:
      midiIn.close();
      ok = true;
      break;
    case DXCA_MIDI_ACT_IN_START:
      ok = midiIn.start();
      break;
    case DXCA_MIDI_ACT_IN_STOP:
      ok = midiIn.stop();
      break;
    case DXCA_MIDI_ACT_IN_RESET:
      ok = midiIn.reset();
      break;
    case DXCA_MIDI_ACT_IN_POLL: {
      if (!dxca::generated::system_guards::validateBridgeMidiPayload(
              args->cmd.peDataAddr != 0u, args->cmd.dataBytes,
              static_cast<uint32_t>(sizeof(DxcaMidiInEvent)), 0xFFFFFFFFu)) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      auto* ev = reinterpret_cast<DxcaMidiInEvent*>(static_cast<uintptr_t>(args->cmd.peDataAddr));
      args->cmd.outValue = midiIn.pollEvent(ev) ? 1u : 0u;
      ok = true;
      break;
    }
    case DXCA_MIDI_ACT_IN_INJECT: {
      const uint8_t* ptr = nullptr;
      if (args->cmd.peDataAddr != 0u && args->cmd.dataBytes > 0u) {
        if (args->cmd.dataBytes > sizeof(DxcaMidiInEvent::data)) {
          args->result = -1;
          return DXCA_STATUS_SUCCESS;
        }
        ptr = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(args->cmd.peDataAddr));
      }
      ok = midiIn.injectTestEvent(args->cmd.shortMsg, ptr, args->cmd.dataBytes);
      break;
    }
    case DXCA_MIDI_ACT_OUT_GET_NUM_DEVS:
      midiOut.setVirtualPortEnabled((args->cmd.flags & 0x2u) != 0u);
      args->cmd.outValue = midiOut.getNumDevices();
      ok = true;
      break;
    case DXCA_MIDI_ACT_OUT_GET_NAME: {
      midiOut.setVirtualPortEnabled((args->cmd.flags & 0x2u) != 0u);
      if (!dxca::generated::system_guards::validateBridgeMidiPayload(
              args->cmd.peDataAddr != 0u, args->cmd.dataBytes, 1u, 512u)) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      auto* dst = reinterpret_cast<char*>(static_cast<uintptr_t>(args->cmd.peDataAddr));
      ok = midiOut.getDeviceName(args->cmd.shortMsg, dst, args->cmd.dataBytes);
      break;
    }
    case DXCA_MIDI_ACT_OUT_OPEN: {
      midiOut.setVirtualPortEnabled((args->cmd.flags & 0x2u) != 0u);
      uint32_t slot = 0u;
      ok = midiOut.open(args->cmd.shortMsg, &slot);
      if (ok) {
        args->cmd.outValue = slot;
      }
      break;
    }
    case DXCA_MIDI_ACT_OUT_CLOSE:
      midiOut.close(args->cmd.shortMsg);
      ok = true;
      break;
    case DXCA_MIDI_ACT_OUT_SHORT_MSG: {
      const uint32_t slot = (args->cmd.shortMsg >> 24u) & 0xFFu;
      const uint32_t msg = args->cmd.shortMsg & 0x00FFFFFFu;
      ok = midiOut.sendShortMsg(slot, msg);
      break;
    }
    case DXCA_MIDI_ACT_OUT_SYSEX: {
      if (!dxca::generated::system_guards::validateBridgeMidiPayload(
              args->cmd.peDataAddr != 0u, args->cmd.dataBytes, 1u, 65536u)) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      const auto* ptr =
          reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(args->cmd.peDataAddr));
      ok = midiOut.sendSysEx(args->cmd.shortMsg, ptr, args->cmd.dataBytes);
      break;
    }
    case DXCA_MIDI_ACT_OUT_RESET:
      ok = midiOut.reset(args->cmd.shortMsg);
      break;
    case DXCA_MIDI_ACT_LOAD_BANK: {
      constexpr uint32_t kMaxBankBytes = 64u * 1024u * 1024u;
      if (!dxca::generated::system_guards::validateBridgeMidiPayload(
              args->cmd.peDataAddr != 0u, args->cmd.dataBytes, 12u, kMaxBankBytes)) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      const auto* ptr =
          reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(args->cmd.peDataAddr));
      ok = midi.loadSoundBankMemory(ptr, args->cmd.dataBytes);
      break;
    }
    default:
      ok = false;
      break;
  }
  args->result = ok ? 0 : -1;
  return DXCA_STATUS_SUCCESS;
}

NTSTATUS unixSetThreadQos(void* rawArgs) {
  auto* args = static_cast<DxcaArgsSetThreadQos*>(rawArgs);
  if (!args) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  dxca::coreaudio::applyMachThreadQos(args->desc.qosClass, args->desc.relativePriority,
                                      args->desc.periodUs);
  args->result = 0;
  return DXCA_STATUS_SUCCESS;
}

dxca::coreaudio::MacosTtsEngine& ttsEngineRegistry() {
  static dxca::coreaudio::MacosTtsEngine eng;
  return eng;
}

NTSTATUS unixTtsCommand(void* rawArgs) {
  auto* args = static_cast<DxcaArgsTtsCommand*>(rawArgs);
  if (!args) {
    return DXCA_STATUS_INVALID_PARAMETER;
  }
  auto& eng = ttsEngineRegistry();
  switch (args->cmd.action) {
    case DXCA_TTS_ACT_ENUM_VOICES: {
      const auto voices = eng.enumerateVoices(args->cmd.backend);
      args->cmd.outValue = static_cast<uint32_t>(voices.size());
      args->result = 0;
      return DXCA_STATUS_SUCCESS;
    }
    case DXCA_TTS_ACT_GET_VOICE_INFO: {
      const auto voices = eng.enumerateVoices(args->cmd.backend);
      if (args->cmd.index >= voices.size() ||
          !dxca::generated::system_guards::validateBridgeMidiPayload(
              args->cmd.peOutAddr != 0u, args->cmd.outCapacityBytes,
              static_cast<uint32_t>(sizeof(DxcaTtsVoiceInfo)), 0xFFFFFFFFu)) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      const auto& v = voices[args->cmd.index];
      DxcaTtsVoiceInfo info{};
      std::snprintf(info.idUtf8, sizeof(info.idUtf8), "%s", v.id.c_str());
      std::snprintf(info.nameUtf8, sizeof(info.nameUtf8), "%s", v.name.c_str());
      std::snprintf(info.langUtf8, sizeof(info.langUtf8), "%s", v.lang.c_str());
      info.gender = v.gender;
      auto* dst = reinterpret_cast<DxcaTtsVoiceInfo*>(static_cast<uintptr_t>(args->cmd.peOutAddr));
      std::memcpy(dst, &info, sizeof(info));
      args->cmd.outBytes = sizeof(info);
      args->cmd.outValue = static_cast<uint32_t>(voices.size());
      args->result = 0;
      return DXCA_STATUS_SUCCESS;
    }
    case DXCA_TTS_ACT_SYNTHESIZE: {
      constexpr uint32_t kMaxTextBytes = 256u * 1024u;
      if (!dxca::generated::system_guards::validateBridgeTtsSynthIn(
              args->cmd.textBytes, kMaxTextBytes, args->cmd.peTextAddr != 0u, args->cmd.voiceBytes,
              256u, args->cmd.peVoiceAddr != 0u)) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      dxca::coreaudio::TtsSynthRequest req{};
      if (args->cmd.peTextAddr != 0u && args->cmd.textBytes > 0u) {
        const auto* txt =
            reinterpret_cast<const char*>(static_cast<uintptr_t>(args->cmd.peTextAddr));
        req.textUtf8.assign(txt, args->cmd.textBytes);
      }
      if (args->cmd.peVoiceAddr != 0u && args->cmd.voiceBytes > 0u) {
        const auto* vc =
            reinterpret_cast<const char*>(static_cast<uintptr_t>(args->cmd.peVoiceAddr));
        req.voiceNameOrId.assign(vc, args->cmd.voiceBytes);
      }
      req.rate = args->cmd.rate;
      req.pitch = args->cmd.pitch;
      req.volume = args->cmd.volume;
      req.backend = args->cmd.backend;
      req.allowFallback = ((args->cmd.flags & 0x1u) == 0u);

      const auto res = eng.synthesize(req);
      if (!res.ok) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      const uint64_t needBytes64 = static_cast<uint64_t>(res.pcmMono.size()) * sizeof(int16_t);
      const uint32_t outClass = dxca::generated::system_guards::classifyBridgeTtsSynthOut(
          needBytes64, 64ull * 1024ull * 1024ull, args->cmd.peOutAddr != 0u,
          args->cmd.outCapacityBytes);
      if (outClass == 1u) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      const uint32_t needBytes = static_cast<uint32_t>(needBytes64);
      args->cmd.outBytes = needBytes;
      args->cmd.outSampleRate = res.sampleRate;
      args->cmd.outChannels = 1u;
      args->cmd.outValue = res.activeBackend;
      if (outClass == 2u) {
        args->result = -2;
        return DXCA_STATUS_SUCCESS;
      }
      if (needBytes > 0u) {
        auto* dst = reinterpret_cast<void*>(static_cast<uintptr_t>(args->cmd.peOutAddr));
        std::memcpy(dst, res.pcmMono.data(), needBytes);
      }
      args->result = 0;
      return DXCA_STATUS_SUCCESS;
    }
    case DXCA_TTS_ACT_SET_IPC_SOCKET: {
      if (!dxca::generated::system_guards::validateBridgeMidiPayload(
              args->cmd.peTextAddr != 0u, args->cmd.textBytes, 1u, 255u)) {
        args->result = -1;
        return DXCA_STATUS_SUCCESS;
      }
      const auto* sock =
          reinterpret_cast<const char*>(static_cast<uintptr_t>(args->cmd.peTextAddr));
      eng.setIpcSocketPath(std::string_view(sock, args->cmd.textBytes));
      args->result = 0;
      return DXCA_STATUS_SUCCESS;
    }
    default:
      args->result = -1;
      return DXCA_STATUS_SUCCESS;
  }
}

}  // namespace

#include "dxca_wine_unix_entries.generated.h"

#endif
