// SPDX-License-Identifier: LGPL-2.1-or-later
// Layer 2: XAudio2 EngineCore lifecycle, OperationSet commit, and callback watcher.
#include "xaudio2_engine_types.hpp"

namespace dxca::xaudio2 {

bool EngineCore::init() {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
  if (initialized_) {
    return true;
  }
  if (!winedxca_session_open()) {
    return false;
  }
  initialized_ = true;
  running_.store(true, std::memory_order_release);
  stopEvent_.store(CreateEventW(nullptr, TRUE, FALSE, nullptr), std::memory_order_release);
  DWORD watcherTid = 0u;
  watcherThread_ = CreateThread(nullptr, 0, watcherThreadProc, this, 0, &watcherTid);
  watcherThreadId_.store(watcherTid, std::memory_order_release);
  return true;
}

void EngineCore::shutdown() {
  HANDLE th = nullptr;
  HANDLE ev = nullptr;
  std::vector<SourceVoiceCore*> voicesToStop;
  {
    dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_,
                                                 dxca::protocol::LockLevel::Lifecycle);
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    if (!initialized_) {
      return;
    }
    initialized_ = false;
    running_.store(false, std::memory_order_release);
    th = watcherThread_;
    ev = stopEvent_.exchange(nullptr, std::memory_order_acq_rel);
    watcherThread_ = nullptr;
    voicesToStop = sourceVoices_;
  }
  if (ev) {
    SetEvent(ev);
  }
  if (th) {
    const DWORD selfTid = GetCurrentThreadId();
    const DWORD wTid = watcherThreadId_.load(std::memory_order_acquire);
    if (wTid == 0u || selfTid != wTid) {
      WaitForSingleObject(th, INFINITE);
    }
    CloseHandle(th);
  }
  watcherThreadId_.store(0u, std::memory_order_release);
  if (ev) {
    CloseHandle(ev);
  }
  for (SourceVoiceCore* sv : voicesToStop) {
    if (sv) {
      sv->stopForEngineRelease();
    }
  }
  winedxca_session_close();
}

uint32_t EngineCore::allocVoiceId() {
  return Xa2GlobalIdPool::instance().allocVoiceId();
}

void EngineCore::freeVoiceId(uint32_t voiceId) {
  Xa2GlobalIdPool::instance().freeVoiceId(voiceId);
}

uint32_t EngineCore::allocFilterId() {
  return Xa2GlobalIdPool::instance().allocFilterId();
}

void EngineCore::freeFilterId(uint32_t filterId) {
  Xa2GlobalIdPool::instance().freeFilterId(filterId);
}

uint64_t EngineCore::nextPlaySerial() noexcept {
  return Xa2GlobalIdPool::instance().nextPlaySerial();
}

uint32_t EngineCore::acquireVoiceForPlay(SourceVoiceCore* requester) {
  if (uint32_t vid = allocVoiceId(); vid != 0u) {
    return vid;
  }
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  if (uint32_t vid = allocVoiceId(); vid != 0u) {
    return vid;
  }
  std::vector<SourceVoiceCore*> snapshot;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    snapshot = sourceVoices_;
  }
  // Pass 1: reclaim idle or drained leased voices.
  for (SourceVoiceCore* v : snapshot) {
    if (!v || v == requester) {
      continue;
    }
    if (v->tryReclaimIdleVoice()) {
      if (uint32_t vid = allocVoiceId(); vid != 0u) {
        return vid;
      }
    }
  }
  // Pass 2: evict best active victim using the Lean-proved selection order.
  SourceVoiceCore* best = nullptr;
  uint32_t bestPriority = 0u;
  bool bestLooping = false;
  uint64_t bestSerial = 0u;
  for (SourceVoiceCore* v : snapshot) {
    if (!v || v == requester) {
      continue;
    }
    uint32_t candPriority = 0u;
    bool candLooping = false;
    uint64_t candSerial = 0u;
    if (!v->inspectVictimCandidate(candPriority, candLooping, candSerial)) {
      continue;
    }
    if (dxca::generated::frontend_math::dsShouldPreferVoiceVictim(
            true, false, candPriority, candLooping, candSerial, best != nullptr, bestPriority,
            bestLooping, bestSerial)) {
      best = v;
      bestPriority = candPriority;
      bestLooping = candLooping;
      bestSerial = candSerial;
    }
  }
  if (best && best->evictVoiceLease()) {
    return allocVoiceId();
  }
  return 0u;
}

bool EngineCore::isRegisteredVoice(const VoiceCore* v) const {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
  return std::find(allVoices_.begin(), allVoices_.end(), v) != allVoices_.end();
}

uint32_t EngineCore::allocBufferId() {
  return Xa2GlobalIdPool::instance().allocBufferId();
}

void EngineCore::freeBufferId(uint32_t bufferId) {
  Xa2GlobalIdPool::instance().freeBufferId(bufferId);
}

void EngineCore::stageDeferredOp(Xa2DeferredOp op) {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
  const auto st = stepXa2OpSet(!deferredOps_.empty(), "StageOp");
  if (!st.publishesLive) {
    deferredOps_.push_back(std::move(op));
  }
}

void EngineCore::pruneDeferredOpsForVoice(const VoiceCore* v) {
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
  const auto st = stepXa2OpSet(!deferredOps_.empty(), "VoiceDestroy");
  if (st.clearsStaged) {
    deferredOps_.erase(std::remove_if(deferredOps_.begin(), deferredOps_.end(),
                                      [v](const Xa2DeferredOp& op) {
                                        return op.voice == v || op.destinationVoice() == v;
                                      }),
                       deferredOps_.end());
  }
}

HRESULT EngineCore::commitChanges(uint32_t opSet) {
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  std::vector<Xa2DeferredOp> toRun;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    bool hasMatch = false;
    for (const auto& op : deferredOps_) {
      if (op.opSet == opSet) {
        hasMatch = true;
        break;
      }
    }
    const uint32_t evtKind = dxca::generated::xa2_guards::selectXa2OpSetCommitEvent(
        !deferredOps_.empty(), opSet == kXaCommitAll, hasMatch);
    const char* evt =
        (evtKind == 1u) ? "CommitAll" : ((evtKind == 2u) ? "CommitMatch" : "CommitMismatch");
    const auto st = stepXa2OpSet(!deferredOps_.empty(), evt);
    if (!st.publishesLive) {
      return S_OK;
    }
    std::vector<Xa2DeferredOp> keep;
    keep.reserve(deferredOps_.size());
    for (auto& op : deferredOps_) {
      if (opSet == kXaCommitAll || op.opSet == opSet) {
        toRun.push_back(std::move(op));
      } else {
        keep.push_back(std::move(op));
      }
    }
    deferredOps_.swap(keep);
  }
  if (toRun.empty()) {
    return S_OK;
  }
  // Wrap the entire OperationSet commit in a single atomic DXCA_CMD_BATCH_BEGIN..END
  // transaction so AUHAL IOProc renders all committed changes on the same audio quantum.
  Xa2BatchGuard batch;
  for (const auto& op : toRun) {
    if (!op.voice || !isRegisteredVoice(op.voice)) {
      continue;
    }
    const VoiceCore* dstVoice = op.destinationVoice();
    if (dstVoice && !isRegisteredVoice(dstVoice)) {
      continue;
    }
    std::visit(
        dxca::Overloaded{
            [&](const Xa2DeferredOp::Start&) {
              if (op.voice->kind() == VoiceCore::Kind::Source) {
                static_cast<SourceVoiceCore*>(op.voice)->start(kXaCommitNow);
              }
            },
            [&](const Xa2DeferredOp::Stop& p) {
              if (op.voice->kind() == VoiceCore::Kind::Source) {
                static_cast<SourceVoiceCore*>(op.voice)->stop(p.flags, kXaCommitNow);
              }
            },
            [&](const Xa2DeferredOp::ExitLoop&) {
              if (op.voice->kind() == VoiceCore::Kind::Source) {
                static_cast<SourceVoiceCore*>(op.voice)->exitLoop(kXaCommitNow);
              }
            },
            [&](const Xa2DeferredOp::SetVolume& p) { op.voice->setVolume(p.volume, kXaCommitNow); },
            [&](const Xa2DeferredOp::SetChannelVolumes& p) {
              op.voice->setChannelVolumes(
                  p.channels, p.volumes.empty() ? nullptr : p.volumes.data(), kXaCommitNow);
            },
            [&](const Xa2DeferredOp::SetOutputMatrix& p) {
              op.voice->setOutputMatrix(p.dstVoice, p.srcCh, p.dstCh,
                                        p.matrix.empty() ? nullptr : p.matrix.data(), kXaCommitNow);
            },
            [&](const Xa2DeferredOp::SetFilter& p) {
              op.voice->setFilter(p.type, p.frequency, p.oneOverQ, kXaCommitNow);
            },
            [&](const Xa2DeferredOp::SetOutputFilter& p) {
              op.voice->setOutputFilter(p.dstVoice, p.type, p.frequency, p.oneOverQ, kXaCommitNow);
            },
            [&](const Xa2DeferredOp::SetFrequencyRatio& p) {
              if (op.voice->kind() == VoiceCore::Kind::Source) {
                static_cast<SourceVoiceCore*>(op.voice)->setFrequencyRatio(p.ratio, kXaCommitNow);
              }
            },
            [&](const Xa2DeferredOp::SetEffectEnabled& p) {
              op.voice->enableEffect(p.effectIndex, p.enabled, kXaCommitNow);
            },
            [&](const Xa2DeferredOp::SetEffectParameters& p) {
              op.voice->setEffectParameters(p.effectIndex,
                                            p.bytes.empty() ? nullptr : p.bytes.data(),
                                            static_cast<uint32_t>(p.bytes.size()), kXaCommitNow);
            },
        },
        op.payload);
  }
  return S_OK;
}

void EngineCore::registerSourceVoice(SourceVoiceCore* v) {
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
  sourceVoices_.push_back(v);
}

void EngineCore::unregisterSourceVoice(SourceVoiceCore* v) {
  if (v) {
    v->markDead();
  }
  dxca::protocol::ScopedHierarchicalLock cbLock(callbackDispatchMu_,
                                                dxca::protocol::LockLevel::Callback);
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
  sourceVoices_.erase(std::remove(sourceVoices_.begin(), sourceVoices_.end(), v),
                      sourceVoices_.end());
}

void EngineCore::registerVoice(VoiceCore* v) {
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
  allVoices_.push_back(v);
}

void EngineCore::unregisterVoice(VoiceCore* v) {
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  pruneDeferredOpsForVoice(v);
  std::vector<VoiceCore*> remaining;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    allVoices_.erase(std::remove(allVoices_.begin(), allVoices_.end(), v), allVoices_.end());
    if (masteringVoice_ == v) {
      masteringVoice_ = nullptr;
    }
    remaining = allVoices_;
  }
  // Enforce DxcaCore.VoiceAndSwitch.canDestroyXa2Submix and Xa2VoiceGraphTable:
  // detach active inbound sends, then verify via real graph inspection that none remain.
  for (VoiceCore* other : remaining) {
    if (other) {
      other->detachSendTarget(v);
    }
  }
  bool hasInboundAfterDetach = false;
  for (VoiceCore* other : remaining) {
    if (other && other->hasSendTarget(v)) {
      hasInboundAfterDetach = true;
      break;
    }
  }
  struct Xa2VoiceGraphRow {
    const char* fromState;
    const char* event;
    const char* nextState;
    bool reqUnrouted;
  };
  static constexpr Xa2VoiceGraphRow kGraphRows[] = {
#define DXCA_XA2_VOICE_GRAPH_TRANSITION(FromSt, Evt, NextSt, ReqUnr) {FromSt, Evt, NextSt, ReqUnr},
#include "generated/xa2_voice_graph_table.generated.inc"
#undef DXCA_XA2_VOICE_GRAPH_TRANSITION
  };
  const char* teardownEvt =
      (v && v->kind() == VoiceCore::Kind::Submix) ? "DestroySubmix" : "DestroySource";
  bool tableAllowsTeardown = false;
  for (const auto& r : kGraphRows) {
    if (std::strcmp(r.fromState, "Active") == 0 && std::strcmp(r.event, teardownEvt) == 0 &&
        std::strcmp(r.nextState, "Destroyed") == 0) {
      tableAllowsTeardown = !r.reqUnrouted || !hasInboundAfterDetach;
      break;
    }
  }
  if (!tableAllowsTeardown ||
      (v && v->kind() == VoiceCore::Kind::Submix &&
       !dxca::generated::wire::canDestroyXa2Submix(true, hasInboundAfterDetach))) {
    return;
  }
  if (!remaining.empty()) {
    refreshAllVoiceRouting();
  }
}

void EngineCore::registerMasteringVoice(VoiceCore* v, uint32_t ch, uint32_t rate) {
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
  masteringVoice_ = v;
  masterChannels_.store(std::max(1u, ch), std::memory_order_relaxed);
  masterSampleRate_.store(std::max(1000u, rate), std::memory_order_relaxed);
}

void EngineCore::unregisterMasteringVoice(VoiceCore* v) {
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
  if (masteringVoice_ == v) {
    masteringVoice_ = nullptr;
    masterReverbActive_.store(false, std::memory_order_release);
    masterFxActive_.store(false, std::memory_order_release);
    masterBusGain_.store(1.0f, std::memory_order_release);
  }
}

void EngineCore::refreshAllVoiceRouting() {
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  std::vector<VoiceCore*> snapshot;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    snapshot = allVoices_;
  }
  // Propagate transitive reverb/FX flags and multi-hop Submix effectiveBusGain across
  // arbitrary DAG depth (bounded by |V| passes since XAudio2VoiceGraph enforces strict stage DAG)
  // in strict LockHierarchy order (lifecycleMu_ -> VoiceCore::mu_).
  const size_t maxPasses = std::max<size_t>(1u, std::min<size_t>(snapshot.size(), 64u));
  std::vector<float> prevGains(snapshot.size(), -1.0f);
  std::vector<uint8_t> prevFlags(snapshot.size(), 0xFFu);
  for (size_t pass = 0u; pass < maxPasses; ++pass) {
    bool changed = false;
    for (size_t i = 0u; i < snapshot.size(); ++i) {
      VoiceCore* v = snapshot[i];
      if (!v) continue;
      v->notifyMasterChanged();
      const float g = v->effectiveBusGain();
      const uint8_t fl = (v->hasReverb() ? 1u : 0u) | (v->hasFx() ? 2u : 0u);
      if (std::fabs(g - prevGains[i]) > 1e-6f || fl != prevFlags[i]) {
        prevGains[i] = g;
        prevFlags[i] = fl;
        changed = true;
      }
    }
    if (!changed && pass > 0u) {
      break;
    }
  }
}

void EngineCore::startEngine() {
  running_.store(true, std::memory_order_release);
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  std::vector<SourceVoiceCore*> snapshot;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    snapshot = sourceVoices_;
  }
  for (SourceVoiceCore* v : snapshot) {
    if (v) v->resumeForEngineStart();
  }
}

void EngineCore::stopEngine() {
  running_.store(false, std::memory_order_release);
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  std::vector<SourceVoiceCore*> snapshot;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    snapshot = sourceVoices_;
  }
  for (SourceVoiceCore* v : snapshot) {
    if (v) v->pauseForEngineStop();
  }
}

void EngineCore::getPerformanceCounts(uint32_t& activeSrc, uint32_t& totalSrc,
                                      uint32_t& activeSubmix, uint32_t& latencySamples) const {
  dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_, dxca::protocol::LockLevel::Lifecycle);
  std::vector<SourceVoiceCore*> srcs;
  std::vector<VoiceCore*> all;
  {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    srcs = sourceVoices_;
    all = allVoices_;
  }
  totalSrc = static_cast<uint32_t>(srcs.size());
  activeSrc = 0u;
  for (SourceVoiceCore* v : srcs) {
    if (v && v->isPlaying()) ++activeSrc;
  }
  activeSubmix = 0u;
  for (VoiceCore* v : all) {
    if (v && v->kind() == VoiceCore::Kind::Submix) ++activeSubmix;
  }
  const uint32_t sr = masterSampleRate_.load(std::memory_order_relaxed);
  latencySamples = std::max<uint32_t>(sr / 100u, 64u);
}

DWORD WINAPI EngineCore::watcherThreadProc(LPVOID param) {
  auto* self = static_cast<EngineCore*>(param);
  for (;;) {
    HANDLE ev = self->stopEvent_.load(std::memory_order_acquire);
    if (!ev || WaitForSingleObject(ev, 5) != WAIT_TIMEOUT) {
      break;
    }
    if (self->running_.load(std::memory_order_acquire)) {
      self->runWatcherTick();
    }
  }
  return 0;
}

void EngineCore::runWatcherTick() {
  struct PendingBatch {
    SourceVoiceCore::CallbackSink* sink = nullptr;
    std::shared_ptr<std::atomic<bool>> alive;
    uint32_t bytesRequired = 0u;
    std::vector<XaCallbackEvent> events;
  };
  // Hold callbackDispatchMu_ (rank 4, recursive for re-entrant DestroyVoice/Unregister)
  // so cross-thread teardown waits until callbacks finish without holding lifecycleMu_/mu_.
  dxca::protocol::ScopedHierarchicalLock cbLock(callbackDispatchMu_,
                                                dxca::protocol::LockLevel::Callback);
  std::vector<EngineCallbackSink*> engCbs;
  std::vector<PendingBatch> batches;
  {
    dxca::protocol::ScopedHierarchicalLock gLock(lifecycleMu_,
                                                 dxca::protocol::LockLevel::Lifecycle);
    std::vector<SourceVoiceCore*> voices;
    {
      dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
      voices = sourceVoices_;
      engCbs = engineCallbacks_;
    }
    for (SourceVoiceCore* v : voices) {
      if (!v) {
        continue;
      }
      PendingBatch batch{};
      v->pollCallbacks(batch.events, batch.sink, batch.bytesRequired, batch.alive);
      if (batch.sink && batch.alive && batch.alive->load(std::memory_order_acquire)) {
        batches.push_back(std::move(batch));
      }
    }
  }
  auto isEngCbAlive = [this](EngineCallbackSink* cb) -> bool {
    dxca::protocol::ScopedHierarchicalLock lock(mu_, dxca::protocol::LockLevel::Xapo);
    return std::find(engineCallbacks_.begin(), engineCallbacks_.end(), cb) !=
           engineCallbacks_.end();
  };
  for (EngineCallbackSink* ecb : engCbs) {
    if (ecb && isEngCbAlive(ecb)) {
      ecb->onProcessingPassStart();
    }
  }
  for (const auto& batch : batches) {
    if (!batch.sink || !batch.alive || !batch.alive->load(std::memory_order_acquire)) {
      continue;
    }
    batch.sink->onVoiceProcessingPassStart(batch.bytesRequired);
    for (const auto& ev : batch.events) {
      if (!batch.alive->load(std::memory_order_acquire)) {
        break;
      }
      if (ev.kind == XaCallbackEvent::Kind::BufferStart) {
        batch.sink->onBufferStart(reinterpret_cast<void*>(ev.context));
      } else if (ev.kind == XaCallbackEvent::Kind::LoopEnd) {
        batch.sink->onLoopEnd(reinterpret_cast<void*>(ev.context));
      } else if (ev.kind == XaCallbackEvent::Kind::BufferEnd) {
        batch.sink->onBufferEnd(reinterpret_cast<void*>(ev.context));
      } else if (ev.kind == XaCallbackEvent::Kind::StreamEnd) {
        batch.sink->onStreamEnd();
      }
    }
    if (batch.alive->load(std::memory_order_acquire)) {
      batch.sink->onVoiceProcessingPassEnd();
    }
  }
  for (EngineCallbackSink* ecb : engCbs) {
    if (ecb && isEngCbAlive(ecb)) {
      ecb->onProcessingPassEnd();
    }
  }
}

}  // namespace dxca::xaudio2
