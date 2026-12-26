#include "dsound_math.hpp"
#include "protocol/com_lifecycle.hpp"
#include "pbt_harness.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

bool check(bool cond, const char* msg) {
  if (!cond) {
    std::fprintf(stderr, "dsound_core_spec failure: %s\n", msg);
    return false;
  }
  return true;
}

bool oracleCircularLock(uint32_t bufBytes, uint32_t offset, uint32_t reqBytes, bool entireBuffer,
                        const std::vector<uint8_t>& src, std::vector<uint8_t>& dst) {
  uint32_t off1 = 0u;
  uint32_t len1 = 0u;
  uint32_t off2 = 0u;
  uint32_t len2 = 0u;
  if (!dxca::dsound::computeCircularLockSlices(bufBytes, offset, reqBytes, entireBuffer, &off1,
                                               &len1, &off2, &len2)) {
    return false;
  }
  const uint32_t expectBytes = entireBuffer ? bufBytes : reqBytes;
  if (len1 + len2 != expectBytes || len1 == 0u || off1 + len1 > bufBytes ||
      off2 + len2 > bufBytes) {
    return false;
  }
  for (uint32_t i = 0u; i < len1; ++i) {
    dst[(off1 + i) % bufBytes] = src[i];
  }
  for (uint32_t i = 0u; i < len2; ++i) {
    dst[(off2 + i) % bufBytes] = src[len1 + i];
  }
  return true;
}

}  // namespace

int main() {
  // 1. Volume / Pan mB curve parity.
  if (!check(std::fabs(dxca::dsound::dsoundVolumeMbToGain(0) - 1.0f) < 1e-6f &&
                 dxca::dsound::dsoundVolumeMbToGain(-10000) == 0.0f &&
                 std::fabs(dxca::dsound::dsoundVolumeMbToGain(-600) - 0.501187f) < 1e-3f &&
                 dxca::dsound::dsoundPanMbToNormalized(0) == 0.0f &&
                 dxca::dsound::dsoundPanMbToNormalized(-10000) == -1.0f &&
                 dxca::dsound::dsoundPanMbToNormalized(10000) == 1.0f &&
                 dxca::dsound::dsoundPanMbToNormalized(-600) < -0.45f &&
                 dxca::dsound::dsoundPanMbToNormalized(600) > 0.45f,
             "volume/pan mB conversion mismatch")) {
    return 1;
  }

  // 2. Wave format mapping.
  if (!check(
          dxca::dsound::waveFormatToDxcaFormat(1u, 1u, 8u, false) == DXCA_FMT_MONO8 &&
              dxca::dsound::waveFormatToDxcaFormat(1u, 2u, 16u, false) == DXCA_FMT_STEREO16 &&
              dxca::dsound::waveFormatToDxcaFormat(1u, 2u, 24u, false) == DXCA_FMT_STEREO24 &&
              dxca::dsound::waveFormatToDxcaFormat(1u, 2u, 32u, false) == DXCA_FMT_STEREO32 &&
              dxca::dsound::waveFormatToDxcaFormat(3u, 1u, 32u, false) == DXCA_FMT_MONO_F32 &&
              dxca::dsound::waveFormatToDxcaFormat(0xFFFEu, 6u, 16u, false) == DXCA_FMT_51CHN16 &&
              dxca::dsound::waveFormatToDxcaFormat(0xFFFEu, 8u, 32u, true) == DXCA_FMT_71CHN_F32 &&
              dxca::dsound::waveFormatToDxcaFormat(2u, 2u, 4u, false) == 0u,
          "WAVEFORMATEX mapping mismatch")) {
    return 1;
  }

  // 2b. Lean-extracted DirectSound struct dwSize & DS7/DS8 flag validators.
  if (!check(dxca::dsound::validateDsStructSize(96u, 96u) &&
                 !dxca::dsound::validateDsStructSize(95u, 96u) &&
                 !dxca::dsound::validateDsStructSize(128u, 96u) &&
                 dxca::dsound::boundedDsStructWriteBytes(96u, 96u) == 96u &&
                 dxca::dsound::boundedDsStructWriteBytes(0u, 96u) == 0u &&
                 dxca::dsound::boundedDsStructWriteBytes(0x0019f000u, 96u) == 0u &&
                 dxca::dsound::validateDsVersionedStructSize(20u, 20u, 36u) &&
                 dxca::dsound::validateDsVersionedStructSize(36u, 20u, 36u) &&
                 !dxca::dsound::validateDsVersionedStructSize(40u, 20u, 36u) &&
                 dxca::dsound::validateDsSecondaryFlags(false, 0x000300F0u) &&
                 !dxca::dsound::validateDsSecondaryFlags(true, 0x000300F0u) &&
                 dxca::dsound::validateDsSecondaryFlags(true, 0x000300B0u),
             "DirectSound Lean-extracted struct/flag validation mismatch")) {
    return 1;
  }

  // 2c. Lean-extracted DirectSound per-interface refcount & primary cursor progression.
  {
    // Oblivion ~BSWin32AudioBuffer sequence: pDSB8 (ref=2) drained to 0 while pDS3DB (ref=1) alive.
    uint32_t refBuf = 2u;
    uint32_t ref3d = 1u;
    uint32_t refTotal = 3u;
    const auto s1 = dxca::dsound::stepDsoundIfaceRelease(refBuf, refTotal);
    refBuf = static_cast<uint32_t>(s1.nextIfaceRef);
    refTotal = static_cast<uint32_t>(s1.nextTotalRef);
    const auto s2 = dxca::dsound::stepDsoundIfaceRelease(refBuf, refTotal);
    refBuf = static_cast<uint32_t>(s2.nextIfaceRef);
    refTotal = static_cast<uint32_t>(s2.nextTotalRef);
    const auto sOver = dxca::dsound::stepDsoundIfaceRelease(refBuf, refTotal);
    const auto s3 = dxca::dsound::stepDsoundIfaceRelease(ref3d, refTotal);
    if (!check(s1.nextIfaceRef == 1u && s1.nextTotalRef == 2u && !s1.shouldDestroy &&
                   s2.nextIfaceRef == 0u && s2.nextTotalRef == 1u && !s2.shouldDestroy &&
                   sOver.nextIfaceRef == 0u && sOver.nextTotalRef == 1u && !sOver.shouldDestroy &&
                   s3.nextIfaceRef == 0u && s3.nextTotalRef == 0u && s3.shouldDestroy,
               "DirectSound per-interface refcount transition mismatch")) {
      return 1;
    }

    const auto pZero = dxca::dsound::computePrimaryCursor(100u, 176400u, 0u, 32768u, 1024u);
    const auto p0 = dxca::dsound::computePrimaryCursor(0u, 176400u, 4u, 32768u, 1024u);
    const auto p50 = dxca::dsound::computePrimaryCursor(50u, 176400u, 4u, 32768u, 1024u);
    const auto pWrap = dxca::dsound::computePrimaryCursor(5000u, 288000u, 12u, 32768u, 3072u);
    if (!check(pZero.playCursor == 0u && pZero.writeCursor == 0u && p0.playCursor == 0u &&
                   p0.writeCursor == 1024u && p50.playCursor > 0u && p50.playCursor < 32768u &&
                   (p50.playCursor % 4u) == 0u && p50.writeCursor < 32768u &&
                   (p50.writeCursor % 4u) == 0u && pWrap.playCursor < 32768u &&
                   (pWrap.playCursor % 12u) == 0u && pWrap.writeCursor < 32768u &&
                   (pWrap.writeCursor % 12u) == 0u,
               "DirectSound primary virtual cursor mismatch")) {
      return 1;
    }
  }

  // 3. Seeded PBT over circular lock slices and wrap-around offset notifications.
  constexpr uint64_t kSeed = 0xD500112233445566ull;
  dxca::test::SplitMix64 rng(kSeed);
  dxca::test::ScenarioHits hits;
  dxca::test::TraceRecorder rec;

  for (uint32_t c = 0u; c < 512u; ++c) {
    rec.clear();
    const uint32_t bufBytes = 64u + rng.range(0u, 2048u);
    const bool entire = rng.coin(1u, 8u);
    const uint32_t offset =
        rng.coin(1u, 10u) ? (bufBytes + rng.range(0u, 32u)) : rng.range(0u, bufBytes);
    const uint32_t req =
        rng.coin(1u, 10u) ? (rng.coin(1u, 2u) ? 0u : bufBytes + 16u) : rng.range(1u, bufBytes + 1u);

    std::vector<uint8_t> payload(bufBytes, 0u);
    for (uint32_t i = 0u; i < bufBytes; ++i) {
      payload[i] = static_cast<uint8_t>((c + i * 17u) & 0xffu);
    }
    std::vector<uint8_t> got(bufBytes, 0u);
    std::vector<uint8_t> ref(bufBytes, 0u);

    uint32_t off1 = 0u;
    uint32_t len1 = 0u;
    uint32_t off2 = 0u;
    uint32_t len2 = 0u;
    const bool ok = dxca::dsound::computeCircularLockSlices(bufBytes, offset, req, entire, &off1,
                                                            &len1, &off2, &len2);
    const bool refOk = oracleCircularLock(bufBytes, offset, req, entire, payload, ref);
    if (ok != refOk) {
      rec.dumpFailure(kSeed, c, 0u, "lock_validity_mismatch");
      return 1;
    }
    if (!ok) {
      hits.hit("invalid_bounds");
    } else {
      if (entire) {
        hits.hit("entire_buffer");
      } else if (len2 > 0u) {
        hits.hit("wrap_split");
      } else {
        hits.hit("non_wrap");
      }
      const uint32_t total = entire ? bufBytes : req;
      for (uint32_t i = 0u; i < len1; ++i) {
        got[off1 + i] = payload[i];
      }
      for (uint32_t i = 0u; i < len2; ++i) {
        got[off2 + i] = payload[len1 + i];
      }
      for (uint32_t i = 0u; i < total; ++i) {
        const uint32_t start = offset;
        const uint32_t idx = (start + i) % bufBytes;
        if (got[idx] != payload[i] || got[idx] != ref[idx]) {
          rec.dumpFailure(kSeed, c, i, "circular_copy_mismatch");
          return 1;
        }
      }
    }

    // Notify offset crossing PBT: compare O(1) modular logic against 1-byte step simulation.
    const uint32_t prev = rng.range(0u, bufBytes);
    const uint32_t stepBytes = rng.range(1u, bufBytes);
    const uint32_t cur = (prev + stepBytes) % bufBytes;
    const uint32_t target = rng.range(0u, bufBytes);

    bool simCrossed = false;
    for (uint32_t s = 1u; s <= stepBytes; ++s) {
      if (((prev + s) % bufBytes) == target) {
        simCrossed = true;
        break;
      }
    }
    const bool gotCrossed = dxca::dsound::circularOffsetCrossed(prev, cur, target, bufBytes);
    if (gotCrossed != simCrossed) {
      rec.dumpFailure(kSeed, c, stepBytes, "notify_crossing_mismatch");
      return 1;
    }
    if (prev < cur) {
      hits.hit(gotCrossed ? "linear_hit" : "linear_miss");
    } else if (prev > cur) {
      if (!gotCrossed) {
        hits.hit("wrap_miss");
      } else if (target > prev) {
        hits.hit("wrap_hit_high");
      } else {
        hits.hit("wrap_hit_low");
      }
    }
  }

  if (!check(hits.requireAll({"non_wrap", "wrap_split", "entire_buffer", "invalid_bounds",
                              "linear_hit", "linear_miss", "wrap_hit_high", "wrap_hit_low",
                              "wrap_miss"}),
             "PBT coverage missing")) {
    return 1;
  }

  // 2d. Phase D1 DirectSound P0 invariants: DSBLOCK_ENTIREBUFFER wrap-from-offset,
  //     circular lock overlap detection, one-shot EOB offset-0 suppression, independent L/R pan,
  //     and block-aligned capture cursors.
  {
    uint32_t o1 = 0u, l1 = 0u, o2 = 0u, l2 = 0u;
    if (!check(dxca::dsound::computeCircularLockSlices(1024u, 256u, 0u, true, &o1, &l1, &o2, &l2) &&
                   o1 == 256u && l1 == 768u && o2 == 0u && l2 == 256u &&
                   !dxca::dsound::computeCircularLockSlices(1024u, 1024u, 0u, true, &o1, &l1, &o2,
                                                            &l2),
               "DSBLOCK_ENTIREBUFFER non-zero offset wrap & OOB rejection mismatch")) {
      return 1;
    }
    if (!check(dxca::dsound::locksOverlapCircular(1024u, 100u, 200u, 250u, 100u) &&
                   !dxca::dsound::locksOverlapCircular(1024u, 100u, 200u, 300u, 100u) &&
                   dxca::dsound::locksOverlapCircular(1024u, 900u, 300u, 50u, 100u) &&
                   !dxca::dsound::locksOverlapCircular(1024u, 900u, 300u, 176u, 724u),
               "locksOverlapCircular boundary mismatch")) {
      return 1;
    }
    if (!check(!dxca::dsound::notifyOffsetCrossedSafe(3000u, 0u, 0u, 4096u, false, false) &&
                   dxca::dsound::notifyOffsetCrossedSafe(3000u, 0u, 0u, 4096u, true, true) &&
                   dxca::dsound::notifyOffsetCrossedSafe(1000u, 3000u, 2000u, 4096u, false, false),
               "notifyOffsetCrossedSafe one-shot EOB suppression mismatch")) {
      return 1;
    }
    const auto panMute = dxca::dsound::combineDsPanGainMilli(-10000, 10000);
    const auto panUnity = dxca::dsound::combineDsPanGainMilli(0, 0);
    const auto panHalf = dxca::dsound::combineDsPanGainMilli(-600, 600);
    if (!check(panMute.gainMilli == 0u && panMute.panMilli == 0 && panUnity.gainMilli == 1000u &&
                   panUnity.panMilli == 0 && panHalf.gainMilli > 490u && panHalf.gainMilli < 520u &&
                   panHalf.panMilli == 0,
               "combineDsPanGainMilli independent L/R bus attenuation mismatch")) {
      return 1;
    }
    const auto capCur = dxca::dsound::computeCaptureCursors(120u, 6u, 6000u, true);
    const auto capStop = dxca::dsound::computeCaptureCursors(120u, 6u, 6000u, false);
    if (!check((capCur.capturePos % 6u) == 0u && (capCur.readPos % 6u) == 0u &&
                   capCur.capturePos != capCur.readPos && capCur.capturePos < 6000u &&
                   capStop.capturePos == capStop.readPos && capStop.readPos == 120u,
               "computeCaptureCursors block alignment mismatch")) {
      return 1;
    }

    // 2e. Phase D2 DirectSound P1 validators + DsNotifyProtocol bidirectional TLA+ table.
    const auto gfExtTrunc = dxca::dsound::planDsGetFormat(true, true, 18u, true);
    const auto gfExtOk = dxca::dsound::planDsGetFormat(true, true, 40u, true);
    const auto gfPcm16 = dxca::dsound::planDsGetFormat(false, true, 16u, true);
    const auto gfQuery = dxca::dsound::planDsGetFormat(true, false, 0u, true);
    if (!check(dxca::dsound::validateDsBufferDescFlags(true, true, 0x201u, 0u, 0u, 0u) == 1u &&
                   dxca::dsound::validateDsBufferDescFlags(true, true, 0x81u, 0u, 0u, 0u) == 0u &&
                   dxca::dsound::validateDsBufferDescFlags(false, false, 0x200u, 65536u, 4u,
                                                           192000u) == 1u &&
                   dxca::dsound::validateDsBufferDescFlags(false, false, 0x80u, 4096u, 4u,
                                                           192000u) == 0u &&
                   dxca::dsound::validateDsBufferDescFlags(true, false, 0x200u, 4096u, 4u,
                                                           192000u) == 2u &&
                   dxca::dsound::validateDsBufferDescFlags(true, false, 0x200u, 32768u, 4u,
                                                           192000u) == 0u &&
                   dxca::dsound::validateDsDuplicateBuffer(true, true, false, true, 0x200u) == 3u &&
                   dxca::dsound::validateDsDuplicateBuffer(true, true, false, true, 0x80u) == 0u &&
                   !dxca::dsound::resolveDsBufferQi(false, false, 0x10u, 1u) &&
                   dxca::dsound::resolveDsBufferQi(true, false, 0x10u, 1u) &&
                   !dxca::dsound::resolveDsBufferQi(true, true, 0x1u, 2u) &&
                   dxca::dsound::resolveDsBufferQi(true, true, 0x11u, 2u) &&
                   !dxca::dsound::validateDsPlayFlags(true, 0x1u, 0u, 0u, 0u) &&
                   dxca::dsound::validateDsPlayFlags(true, 0x1u, 0u, 0u, 1u) &&
                   !dxca::dsound::validateDsPlayFlags(false, 0x0u, 0u, 0u, 0x6u) &&
                   !gfExtTrunc.ok && gfExtOk.ok && gfExtOk.copyBytes == 40u && gfPcm16.ok &&
                   gfPcm16.writtenBytes == 16u && gfQuery.ok && gfQuery.writtenBytes == 40u &&
                   !dxca::dsound::validateDs3dApply(2u) &&
                   !dxca::dsound::validateDs3dBufferScalars(120u, 60u, 0u, 1000000, 10000000, 0) &&
                   !dxca::dsound::validateDs3dBufferScalars(30u, 90u, 0u, 20000000, 10000000, 0) &&
                   dxca::dsound::validateDs3dBufferScalars(30u, 90u, 0u, 1000000, 10000000, -600) &&
                   !dxca::dsound::validateDs3dListenerScalars(0, 1000, 1000) &&
                   dxca::dsound::validateDs3dListenerScalars(1000000, 1000, 1000) &&
                   dxca::dsound::validateSetFxPreconditions(false, true, false, false, 0u, true,
                                                            false) == 3u &&
                   dxca::dsound::validateSetFxPreconditions(false, true, false, false, 0u, false,
                                                            false) == 0u &&
                   dxca::dsound::classifyDsEffectDesc(36u, 36u, 1u, 0u, 0u, true) == 1u &&
                   dxca::dsound::classifyDsEffectDesc(36u, 36u, 2u, 0u, 0u, false) == 2u &&
                   dxca::dsound::classifyDsEffectDesc(36u, 36u, 2u, 0u, 0u, true) == 0u &&
                   dxca::dsound::validateAcquireResources(false, true, false, 0x4u, 2u, 4u, true) ==
                       3u &&
                   dxca::dsound::validateAcquireResources(false, true, false, 0x4u, 4u, 4u, true) ==
                       0u &&
                   dxca::dsound::validateDsCaptureCreate(0u, 4096u, 4u, 1u, true) == 1u &&
                   dxca::dsound::validateDsCaptureCreate(0x200u, 4096u, 4u, 1u, true) == 0u,
               "DirectSound Phase D2 Lean validators mismatch")) {
      return 1;
    }

    const auto nEob = dxca::dsound::stepDsNotifyProtocol("PlayingOneShot", "OneShotEob");
    const auto nStop2 = dxca::dsound::stepDsNotifyProtocol("Stopped", "StopCall");
    const auto nSetPlay = dxca::dsound::stepDsNotifyProtocol("PlayingLoop", "SetNotifies");
    const auto nSetStop = dxca::dsound::stepDsNotifyProtocol("Stopped", "SetNotifies");
    if (!check(nEob.nextState == "Stopped" && nEob.firesOffsetStop && nEob.suppressZeroCross &&
                   !nStop2.firesOffsetStop && !nSetPlay.allowsSetNotifies &&
                   nSetStop.allowsSetNotifies,
               "DsNotifyProtocol bidirectional table invariants mismatch")) {
      return 1;
    }
  }

  // 3. DirectSound SetFX (all 9 DMO effects) & EAX 1.0/3.0-5.0 lowering invariants.
  {
    const auto eWaves = dxca::dsound::lowerDsfxWavesReverb(50u, 0.0f, -6.0f, 1200.0f, 0.5f);
    const auto eI3dl2 = dxca::dsound::lowerDsfxI3dl2Reverb(
        51u, -1000, -100, 0.0f, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f, 100.0f, 100.0f);
    const auto eEcho = dxca::dsound::lowerDsfxEcho(52u, 50.0f, 40.0f, 120.0f, 240.0f, 1);
    const auto eChorus = dxca::dsound::lowerDsfxChorus(53u, 50.0f, 25.0f, 10.0f, 1.2f, 1, 8.0f, 3);
    const auto eFlanger =
        dxca::dsound::lowerDsfxFlanger(50u, 50.0f, 80.0f, -40.0f, 0.5f, 0, 2.0f, 2);
    const auto eDist =
        dxca::dsound::lowerDsfxDistortion(51u, -6.0f, 50.0f, 2400.0f, 1200.0f, 5000.0f);
    const auto ePeq = dxca::dsound::lowerDsfxParamEq(52u, 1000.0f, 12.0f, 6.0f);
    const auto eComp = dxca::dsound::lowerDsfxCompressor(53u, 3.0f, 10.0f, 200.0f, -18.0f, 4.0f);
    const auto eGargle = dxca::dsound::lowerDsfxGargle(50u, 35u, 1u);
    const auto eEax10 = dxca::dsound::lowerEax10ToEfx(63u, 8u, 0.7f, 0.0f, 0.4f);

    if (!check(eWaves.effectType == DXCA_EFX_EFFECT_REVERB &&
                   eI3dl2.effectType == DXCA_EFX_EFFECT_EAXREVERB &&
                   eEcho.effectType == DXCA_EFX_EFFECT_ECHO &&
                   std::fabs(eEcho.reflectionsDelay - 0.12f) < 1e-5f &&
                   std::fabs(eEcho.lateReverbDelay - 0.12f) < 1e-5f &&
                   eChorus.effectType == DXCA_EFX_EFFECT_CHORUS &&
                   eFlanger.effectType == DXCA_EFX_EFFECT_FLANGER &&
                   eDist.effectType == DXCA_EFX_EFFECT_DISTORTION &&
                   ePeq.effectType == DXCA_EFX_EFFECT_EQUALIZER &&
                   eComp.effectType == DXCA_EFX_EFFECT_COMPRESSOR && eComp.decayHfLimit == 1u &&
                   eGargle.effectType == DXCA_EFX_EFFECT_RING_MODULATOR &&
                   eGargle.decayHfLimit == 2u && std::fabs(eGargle.decayTime - 35.0f) < 1e-5f &&
                   eEax10.effectType == DXCA_EFX_EFFECT_EAXREVERB &&
                   std::fabs(eEax10.decayTime - dxca::dsound::eax10PresetDecaySeconds(8u)) < 1e-5f,
               "DSFX / EAX 1.0 lowering mismatch")) {
      return 1;
    }
  }

  // 4. DirectSound cooperative level policy & EAX 4/5 bounded send array counts
  //    (Lean-extracted @lean-extracted invariants for Miles mss32/msseax parity).
  {
    if (!check(dxca::dsound::validateDsCoopLevel(true, 1u) == 1u &&
                   dxca::dsound::validateDsCoopLevel(true, 2u) == 1u &&
                   dxca::dsound::validateDsCoopLevel(true, 3u) == 1u &&
                   dxca::dsound::validateDsCoopLevel(true, 4u) == 2u &&
                   dxca::dsound::validateDsCoopLevel(false, 1u) == 1u &&
                   dxca::dsound::validateDsCoopLevel(false, 2u) == 0u &&
                   dxca::dsound::validateDsCoopLevel(false, 3u) == 0u &&
                   dxca::dsound::validateDsCoopLevel(false, 4u) == 0u &&
                   dxca::dsound::validateDsCoopLevel(true, 0u) == 0u &&
                   dxca::dsound::validateDsCoopLevel(true, 5u) == 0u,
               "validateDsCoopLevel policy mismatch")) {
      return 1;
    }
    if (!check(dxca::dsound::eax4SendArrayCount(0x20u, 16u, 4u) == 2u &&
                   dxca::dsound::eax4SendArrayCount(0x40u, 16u, 4u) == 4u &&
                   dxca::dsound::eax4SendArrayCount(0x60u, 24u, 4u) == 4u &&
                   dxca::dsound::eax4SendArrayCount(0x80u, 32u, 4u) == 4u &&
                   dxca::dsound::eax4SendArrayCount(0x200u, 24u, 4u) == 4u &&
                   dxca::dsound::eax4SendArrayCount(0x10u, 24u, 4u) == 0u &&
                   dxca::dsound::eax4SendArrayCount(0x60u, 0u, 4u) == 0u,
               "eax4SendArrayCount bounds mismatch")) {
      return 1;
    }
    if (!check(!dxca::dsound::dsShouldPreferVoiceVictim(false, false, 0u, false, 1ull, false, 10u,
                                                        true, 99ull) &&
                   !dxca::dsound::dsShouldPreferVoiceVictim(true, true, 0u, false, 1ull, false, 10u,
                                                            true, 99ull) &&
                   dxca::dsound::dsShouldPreferVoiceVictim(true, false, 5u, true, 50ull, false, 0u,
                                                           false, 0ull) &&
                   dxca::dsound::dsShouldPreferVoiceVictim(true, false, 1u, true, 50ull, true, 2u,
                                                           false, 10ull) &&
                   !dxca::dsound::dsShouldPreferVoiceVictim(true, false, 3u, false, 1ull, true, 2u,
                                                            true, 99ull) &&
                   dxca::dsound::dsShouldPreferVoiceVictim(true, false, 2u, false, 50ull, true, 2u,
                                                           true, 10ull) &&
                   !dxca::dsound::dsShouldPreferVoiceVictim(true, false, 2u, true, 1ull, true, 2u,
                                                            false, 99ull) &&
                   dxca::dsound::dsShouldPreferVoiceVictim(true, false, 2u, false, 10ull, true, 2u,
                                                           false, 20ull) &&
                   !dxca::dsound::dsShouldPreferVoiceVictim(true, false, 2u, false, 20ull, true, 2u,
                                                            false, 10ull),
               "dsShouldPreferVoiceVictim policy mismatch")) {
      return 1;
    }
  }

  // 5. Phase D3: All 9 DMO parameter validators, I3DL2 preset table, and EFX lowering fixes.
  {
    const float nanF = std::numeric_limits<float>::quiet_NaN();
    const float infF = std::numeric_limits<float>::infinity();
    if (!check(
            dxca::dsound::validateDsfxGargle(20u, 0u) &&
                !dxca::dsound::validateDsfxGargle(0u, 0u) &&
                !dxca::dsound::validateDsfxGargle(1001u, 0u) &&
                !dxca::dsound::validateDsfxGargle(20u, 2u) &&
                dxca::dsound::validateDsfxChorus(50.0f, 10.0f, 25.0f, 1.1f, 1, 16.0f, 3) &&
                !dxca::dsound::validateDsfxChorus(50.0f, 10.0f, 100.0f, 1.1f, 1, 16.0f, 3) &&
                !dxca::dsound::validateDsfxChorus(nanF, 10.0f, 25.0f, 1.1f, 1, 16.0f, 3) &&
                dxca::dsound::validateDsfxFlanger(50.0f, 100.0f, -50.0f, 0.25f, 1, 2.0f, 2) &&
                !dxca::dsound::validateDsfxFlanger(50.0f, 100.0f, -50.0f, 0.25f, 1, 5.0f, 2) &&
                dxca::dsound::validateDsfxEcho(50.0f, 50.0f, 500.0f, 500.0f, 0) &&
                !dxca::dsound::validateDsfxEcho(50.0f, 50.0f, 0.5f, 500.0f, 0) &&
                !dxca::dsound::validateDsfxEcho(50.0f, 50.0f, 500.0f, 500.0f, 2) &&
                dxca::dsound::validateDsfxDistortion(-18.0f, 15.0f, 2400.0f, 2400.0f, 8000.0f) &&
                !dxca::dsound::validateDsfxDistortion(1.0f, 15.0f, 2400.0f, 2400.0f, 8000.0f) &&
                dxca::dsound::validateDsfxCompressor(0.0f, 10.0f, 200.0f, -20.0f, 3.0f, 4.0f) &&
                !dxca::dsound::validateDsfxCompressor(0.0f, 0.001f, 200.0f, -20.0f, 3.0f, 4.0f) &&
                dxca::dsound::validateDsfxParamEq(8000.0f, 12.0f, 0.0f) &&
                !dxca::dsound::validateDsfxParamEq(50.0f, 12.0f, 0.0f) &&
                !dxca::dsound::validateDsfxParamEq(8000.0f, 12.0f, infF) &&
                dxca::dsound::validateDsfxWavesReverb(0.0f, 0.0f, 1000.0f, 0.001f) &&
                !dxca::dsound::validateDsfxWavesReverb(0.0f, 0.0f, 1000.0f, 1.0f) &&
                dxca::dsound::validateDsfxI3dl2Reverb(-1000, -100, 0.0f, 1.49f, 0.83f, -2602,
                                                      0.007f, 200, 0.011f, 100.0f, 100.0f,
                                                      5000.0f) &&
                !dxca::dsound::validateDsfxI3dl2Reverb(1, -100, 0.0f, 1.49f, 0.83f, -2602, 0.007f,
                                                       200, 0.011f, 100.0f, 100.0f, 5000.0f),
            "Phase D3 DMO parameter validators mismatch")) {
      return 1;
    }

    const auto p0 = dxca::dsound::lookupI3dl2EnvPreset(0u);
    const auto p1 = dxca::dsound::lookupI3dl2EnvPreset(1u);
    const auto p23 = dxca::dsound::lookupI3dl2EnvPreset(23u);
    const auto p27 = dxca::dsound::lookupI3dl2EnvPreset(27u);
    const auto p28 = dxca::dsound::lookupI3dl2EnvPreset(28u);
    const auto p29 = dxca::dsound::lookupI3dl2EnvPreset(29u);
    if (!check(p0.roomMb == p1.roomMb && p0.decayTimeMs == p1.decayTimeMs &&
                   p23.roomHfMb == -4000 && p27.decayTimeMs == 1800u &&
                   p28.reverbDelayUs == 60000u && p29.densityMilli == 750u,
               "I3DL2 environment preset mapping mismatch")) {
      return 1;
    }

    // WavesReverb must not double-scale reverbMix or crush gainHf at default hfRt=0.001.
    const auto wr = dxca::dsound::lowerDsfxWavesReverb(50u, 0.0f, -6.0f, 1000.0f, 0.001f);
    if (!check(std::fabs(wr.gain - 1.0f) < 1e-4f && wr.lateReverbGain > 0.45f &&
                   wr.lateReverbGain < 0.55f && wr.gainHf >= 0.5f,
               "WavesReverb lowering regression")) {
      return 1;
    }

    // Echo full [1, 2000] ms range and R < L swap preservation.
    const auto ecLong = dxca::dsound::lowerDsfxEcho(52u, 50.0f, 40.0f, 500.0f, 1500.0f, 0);
    const auto ecSwap = dxca::dsound::lowerDsfxEcho(52u, 50.0f, 40.0f, 1200.0f, 300.0f, 0);
    const auto ecSwapPan = dxca::dsound::lowerDsfxEcho(52u, 50.0f, 40.0f, 1200.0f, 300.0f, 1);
    const auto gTri = dxca::dsound::lowerDsfxGargle(50u, 20u, 0u);
    const auto peqNarrow = dxca::dsound::lowerDsfxParamEq(52u, 1000.0f, 1.0f, 6.0f);
    if (!check(std::fabs(ecLong.reflectionsDelay - 0.5f) < 1e-4f &&
                   std::fabs(ecLong.lateReverbDelay - 1.0f) < 1e-4f &&
                   std::fabs(ecLong.diffusion) < 1e-4f &&
                   std::fabs(ecSwap.reflectionsDelay - 0.3f) < 1e-4f &&
                   std::fabs(ecSwap.lateReverbDelay - 0.9f) < 1e-4f && ecSwap.diffusion < 0.0f &&
                   std::fabs(ecSwap.diffusion) < 0.01f &&
                   std::fabs(ecSwapPan.diffusion + 1.0f) < 1e-4f && gTri.decayHfLimit == 3u &&
                   peqNarrow.density > 0.08f && peqNarrow.density < 0.09f,
               "Phase D3 Echo/Gargle/ParamEq lowering mismatch")) {
      return 1;
    }
  }

  // 6. Residual DirectSound + DMO formalization (Batches 1-3): lifecycle, device/buffer controls,
  //    capture consume, EAX QuerySupport matrix, and DMO negotiation/streaming FSM.
  {
    const auto ta0 = dxca::dsound::stepDsoundTryAddRef(1u, 0u, true);
    const auto ta1 = dxca::dsound::stepDsoundTryAddRef(1u, 2u, true);
    const auto ir1 = dxca::dsound::stepDsoundInternalRelease(1u);
    const auto fr0 = dxca::dsound::resolveDsFrequency(false, true, true, 0u, 44100u);
    const auto sk0 = dxca::dsound::validateDsSeekPos(false, true, 400u, 4096u, 4u);
    const auto cc = dxca::dsound::stepCaptureRingConsume(5000u, 0u, 1024u, 4u);
    const auto dtTest = dxca::dsound::stepDmoSetType(false, false, false, 0u, 1u, true, true);
    const auto dsOut = dxca::dsound::stepDmoStreamOutput(true, true, 100u, 64u, 4u, true, 0u);
    const auto diPlan = dxca::dsound::planDmoInPlaceProcess(true, 64u, 0u, true, true, 4u);
    const auto ax = dxca::dsound::planVoiceAuxSendSlot(1u, 4u, 500u, 1000u);
    if (!check(!ta0.ok && ta0.nextTotalRef == 0u && ta1.ok && ta1.nextIfaceRef == 2u &&
                   ta1.nextTotalRef == 3u && ir1.shouldDestroy &&
                   dxca::dsound::validateDsSlotId(1u, 1u, 4u) &&
                   !dxca::dsound::validateDsSlotId(0u, 1u, 4u) &&
                   dxca::dsound::validateDsSpeakerConfig(0x00140004u) &&
                   !dxca::dsound::validateDsSpeakerConfig(0x000000FFu) &&
                   dxca::dsound::validateDsVolume(true, -5000) == 0u &&
                   dxca::dsound::validateDsVolume(true, 1) == 2u &&
                   dxca::dsound::validateDsPan(true, 10000) == 0u &&
                   dxca::dsound::validateDsPan(true, 10001) == 2u && fr0.status == 0u &&
                   fr0.nextFreq == 44100u &&
                   dxca::dsound::composeDsStatusFlags(true, true, false) == 5u &&
                   sk0.status == 0u && sk0.frameOffset == 100u && cc.valid &&
                   cc.alignedReadOff + cc.toReadBytes <= 5000u && (cc.toReadBytes % 4u) == 0u &&
                   dxca::dsound::validateDmoWaveFormat(3u, 2u, 48000u, 32u, 8u, 384000u, false,
                                                       true) &&
                   !dxca::dsound::validateDmoWaveFormat(1u, 2u, 44100u, 16u, 2u, 176400u, false,
                                                        false) &&
                   dtTest.code == 0u && !dtTest.commitFormat && dsOut.code == 0u &&
                   dsOut.copyBytes == 64u && dsOut.nextStagedBytes == 36u &&
                   dsOut.outStatus == 0x01000001u && diPlan.code == 0u && diPlan.frames == 16u &&
                   dxca::dsound::queryEaxPropSupport(0u, 2u) == 1u &&
                   dxca::dsound::queryEaxPropSupport(7u, 6u) == 1u &&
                   dxca::dsound::queryEaxPropSupport(9u, 31u) == 0u && ax.emit &&
                   ax.nextSendIdx == 2u && ax.inlineFlagBit == 4u,
               "DirectSound/DMO Batches 1-3 formal invariant mismatch")) {
      return 1;
    }
  }

  // 7. Batch 4 residual formalization & LockHierarchy runtime rank enforcement.
  {
    const auto szOk = dxca::dsound::computeDmoSizeInfo(0u, true, true, true, 2u);
    const auto szErr = dxca::dsound::computeDmoSizeInfo(1u, true, true, true, 4u);
    const auto stEmpty = dxca::dsound::computeDmoInputStatus(0u, true, false);
    const auto stFull = dxca::dsound::computeDmoInputStatus(0u, true, true);
    if (!check(dxca::dsound::validateDsCaptureLockArgs(1u, true, true, true, true) &&
                   !dxca::dsound::validateDsCaptureLockArgs(2u, true, true, false, false) &&
                   !dxca::dsound::validateDsCaptureLockArgs(0u, true, true, true, false) &&
                   dxca::dsound::composeDsCaptureStatusFlags(false, true) == 0u &&
                   dxca::dsound::composeDsCaptureStatusFlags(true, false) == 1u &&
                   dxca::dsound::composeDsCaptureStatusFlags(true, true) == 3u &&
                   dxca::dsound::validateDsCaptureFxAecMode(0u) &&
                   dxca::dsound::validateDsCaptureFxAecMode(2u) &&
                   !dxca::dsound::validateDsCaptureFxAecMode(3u) &&
                   dxca::dsound::resolveDsCaptureFxAecStatus(false) == 0u &&
                   dxca::dsound::resolveDsCaptureFxAecStatus(true) == 1u &&
                   dxca::dsound::validateDsEnumeratedGuidSlot(15u, 16u) &&
                   !dxca::dsound::validateDsEnumeratedGuidSlot(16u, 16u) &&
                   dxca::dsound::computeDsSpeedOfSoundMm(1000000u) == 343300u &&
                   dxca::dsound::computeDsSpeedOfSoundMm(0u) == 343300u &&
                   dxca::dsound::computeDsPitchRatioMicro(48000u, 48000u) == 1000000u &&
                   dxca::dsound::computeDsPitchRatioMicro(1u, 48000u) >= 100u &&
                   dxca::dsound::shouldMuteDs3dAtMaxDist(true, 100u, 100u) &&
                   !dxca::dsound::shouldMuteDs3dAtMaxDist(false, 100u, 100u) &&
                   !dxca::dsound::validateDs3dOrientationNonCollinear(0u) &&
                   dxca::dsound::validateDs3dOrientationNonCollinear(1u) &&
                   dxca::dsound::validateEax45SpeakerId(7) &&
                   !dxca::dsound::validateEax45SpeakerId(-1) &&
                   !dxca::dsound::validateEax45SpeakerId(8) &&
                   dxca::dsound::clampEax45SpeakerIdx(99) == 0u &&
                   dxca::dsound::clampEax45SpeakerIdx(5) == 5u &&
                   dxca::dsound::resolveEax45PrimarySlot(3u) == 3u &&
                   dxca::dsound::resolveEax45PrimarySlot(4u) == 0u &&
                   dxca::dsound::validateEax45FxPropIndex(2u) &&
                   dxca::dsound::validateEax45FxPropIndex(13u) &&
                   !dxca::dsound::validateEax45FxPropIndex(14u) &&
                   dxca::dsound::clampEax45MaxSends(0u) == 1u &&
                   dxca::dsound::clampEax45MaxSends(9u) == 4u &&
                   dxca::dsound::stepDmoProcessInput(0u, true, true, true, false) == 0u &&
                   dxca::dsound::stepDmoProcessInput(0u, true, true, true, true) == 4u &&
                   szOk.code == 0u && szOk.minSize == 4u && szOk.align == 2u && szErr.code == 1u &&
                   stEmpty.code == 0u && stEmpty.flags == 1u && stFull.code == 0u &&
                   stFull.flags == 0u && dxca::dsound::computeDmoCompressorLatencyHns(-5) == 0u &&
                   dxca::dsound::computeDmoCompressorLatencyHns(9000) == 40000u &&
                   dxca::dsound::computeDmoRingDelayFrames(20000u, 48000u, 960u, 65536u) == 960u &&
                   dxca::dsound::computeDmoRingDelayFrames(0u, 48000u, 960u, 65536u) == 1u &&
                   dxca::dsound::clampDmoFeedbackMilli(-1200, true) == -950 &&
                   dxca::dsound::clampDmoFeedbackMilli(-1200, false) == 0 &&
                   dxca::dsound::clampDmoFeedbackMilli(1200, true) == 950,
               "DirectSound/DMO Batch 4 residual formal invariants mismatch")) {
      return 1;
    }

    // LockHierarchy.tla runtime rank tracker: valid descending + recursive same-rank = 0 violations;
    // inverted acquisition (Voice -> Lifecycle or Xapo -> Voice) increments violation counter.
    const uint64_t v0 = dxca::protocol::lockHierarchyViolationCounter().load();
    {
      dxca::protocol::ScopedLockRankTracker l1(dxca::protocol::LockLevel::Lifecycle);
      dxca::protocol::ScopedLockRankTracker l1Rec(dxca::protocol::LockLevel::Lifecycle);
      dxca::protocol::ScopedLockRankTracker l2(dxca::protocol::LockLevel::Voice);
      dxca::protocol::ScopedLockRankTracker l3(dxca::protocol::LockLevel::Xapo);
      dxca::protocol::ScopedLockRankTracker inactive(dxca::protocol::LockLevel::Lifecycle, false);
    }
    const uint64_t v1 = dxca::protocol::lockHierarchyViolationCounter().load();
    {
      dxca::protocol::ScopedLockRankTracker l2(dxca::protocol::LockLevel::Voice);
      dxca::protocol::ScopedLockRankTracker badUp(dxca::protocol::LockLevel::Lifecycle);
    }
    const uint64_t v2 = dxca::protocol::lockHierarchyViolationCounter().load();
    {
      dxca::protocol::ScopedLockRankTracker l3(dxca::protocol::LockLevel::Xapo);
      dxca::protocol::ScopedLockRankTracker badUp2(dxca::protocol::LockLevel::Voice);
    }
    const uint64_t v3 = dxca::protocol::lockHierarchyViolationCounter().load();
    if (!check(v1 == v0 && v2 == v0 + 1u && v3 == v0 + 2u &&
                   dxca::protocol::threadHeldLockMask() == 0u,
               "LockHierarchy ScopedLockRankTracker invariant mismatch")) {
      return 1;
    }

    // Unified ScopedHierarchicalLock / ScopedHierarchicalSharedLock across std::mutex,
    // std::recursive_mutex, and std::shared_mutex (4-rank Callback->Lifecycle->Voice->Xapo).
    std::shared_mutex cbSharedMu;
    std::recursive_mutex lifeRecMu;
    std::mutex voiceMuA;
    std::mutex voiceMuB;
    std::mutex xapoMu;
    const uint64_t m0 = dxca::protocol::lockHierarchyViolationCounter().load();
    {
      dxca::protocol::ScopedHierarchicalSharedLock gCb(cbSharedMu,
                                                       dxca::protocol::LockLevel::Callback);
      dxca::protocol::ScopedHierarchicalLock gLife(lifeRecMu, dxca::protocol::LockLevel::Lifecycle);
      dxca::protocol::ScopedHierarchicalLock gLifeRec(lifeRecMu,
                                                      dxca::protocol::LockLevel::Lifecycle);
      dxca::protocol::ScopedHierarchicalLock gVoice(voiceMuA, dxca::protocol::LockLevel::Voice,
                                                    std::defer_lock);
      gVoice.lock();
      dxca::protocol::ScopedHierarchicalLock gXapo(xapoMu, dxca::protocol::LockLevel::Xapo);
      gXapo.unlock();
      gVoice.unlock();
    }
    const uint64_t m1 = dxca::protocol::lockHierarchyViolationCounter().load();
    {
      // Non-recursive std::mutex must flag same-rank nested acquisition (prevents self-deadlock).
      dxca::protocol::ScopedHierarchicalLock gVoice1(voiceMuA, dxca::protocol::LockLevel::Voice);
      dxca::protocol::ScopedHierarchicalLock gVoice2(voiceMuB, dxca::protocol::LockLevel::Voice);
    }
    const uint64_t m2 = dxca::protocol::lockHierarchyViolationCounter().load();
    {
      // Shared/exclusive std::shared_mutex inversion (Lifecycle -> Callback) must flag.
      dxca::protocol::ScopedHierarchicalLock gLife(lifeRecMu, dxca::protocol::LockLevel::Lifecycle);
      dxca::protocol::ScopedHierarchicalSharedLock badCb(cbSharedMu,
                                                         dxca::protocol::LockLevel::Callback);
    }
    const uint64_t m3 = dxca::protocol::lockHierarchyViolationCounter().load();
    {
      // Non-LIFO release of recursive same-rank locks must preserve held rank count.
      dxca::protocol::ScopedLockRankTracker rA(dxca::protocol::LockLevel::Voice, true, true);
      dxca::protocol::ScopedLockRankTracker rB(dxca::protocol::LockLevel::Voice, true, true);
      rA.release();
      dxca::protocol::ScopedLockRankTracker badAfterNonLifo(dxca::protocol::LockLevel::Lifecycle,
                                                            true, true);
    }
    const uint64_t m4 = dxca::protocol::lockHierarchyViolationCounter().load();
    if (!check(m1 == m0 && m2 == m0 + 1u && m3 == m0 + 2u && m4 == m0 + 3u &&
                   dxca::protocol::threadHeldLockMask() == 0u,
               "ScopedHierarchicalLock unified mutex/shared_mutex hierarchy invariant mismatch")) {
      return 1;
    }

    // Batch 5 final residual checks: session/pool FSM, cursor epoch, primary clock, DMO guards, EAX wire sizes.
    const auto s0Fail = dxca::dsound::stepDsSessionAcquire(0u, false);
    const auto s0Ok = dxca::dsound::stepDsSessionAcquire(0u, true);
    const auto s1Ok = dxca::dsound::stepDsSessionAcquire(1u, false);
    const auto r1 = dxca::dsound::stepDsSessionRelease(1u);
    const auto r2 = dxca::dsound::stepDsSessionRelease(2u);
    const auto clkPlay = dxca::dsound::resolvePrimaryClockOnPlay(100u, 50u, 200u, false);
    const auto clkKeep = dxca::dsound::resolvePrimaryClockOnPlay(100u, 50u, 200u, true);
    const auto dmoLkEnter = dxca::dsound::stepDmoLock(true, 0u);
    const auto dmoLkUnder = dxca::dsound::stepDmoLock(false, 0u);
    const auto dmoLkLeave = dxca::dsound::stepDmoLock(false, 1u);
    if (!check(!s0Fail.ok && s0Fail.nextRefs == 0u && !s0Fail.resetPools && s0Ok.ok &&
                   s0Ok.nextRefs == 1u && s0Ok.resetPools && s1Ok.ok && s1Ok.nextRefs == 2u &&
                   !s1Ok.resetPools && r1.nextRefs == 0u && r1.callClose && r2.nextRefs == 1u &&
                   !r2.callClose && dxca::dsound::validateDsPoolTransition(true, false) &&
                   !dxca::dsound::validateDsPoolTransition(true, true) &&
                   dxca::dsound::validateDsPoolTransition(false, true) &&
                   !dxca::dsound::validateDsPoolTransition(false, false) &&
                   dxca::dsound::shouldAcceptCursorSlotState(5u, 5u) &&
                   !dxca::dsound::shouldAcceptCursorSlotState(4u, 5u) &&
                   dxca::dsound::stepPrimaryClockAccum(100u, 50u, 120u, true) == 170u &&
                   dxca::dsound::stepPrimaryClockAccum(100u, 50u, 120u, false) == 100u &&
                   clkPlay.nextStartMs == 200u && clkKeep.nextStartMs == 50u &&
                   dxca::dsound::validateDmoStreamIndex(0u) &&
                   !dxca::dsound::validateDmoStreamIndex(1u) &&
                   dxca::dsound::validateDmoSupportedTypeIndex(0u, 1u) == 0u &&
                   dxca::dsound::validateDmoSupportedTypeIndex(0u, 2u) == 2u &&
                   dxca::dsound::validateDmoCurrentTypeQuery(0u, true, true) == 0u &&
                   dxca::dsound::validateDmoCurrentTypeQuery(0u, true, false) == 3u &&
                   dmoLkEnter.shouldEnter && dmoLkEnter.nextDepth == 1u &&
                   !dmoLkUnder.shouldLeave && dmoLkUnder.nextDepth == 0u &&
                   dmoLkLeave.shouldLeave && dmoLkLeave.nextDepth == 0u &&
                   dxca::dsound::eaxPropMinPayloadBytes(5u, 1u) == 112u &&
                   dxca::dsound::eaxPropMinPayloadBytes(5u, 13u) == 12u &&
                   dxca::dsound::validateEaxPropPayloadSize(5u, 13u, 12u) &&
                   !dxca::dsound::validateEaxPropPayloadSize(5u, 13u, 8u) &&
                   dxca::dsound::eaxPropMinPayloadBytes(8u, 0x10001u) == 28u,
               "DirectSound/DMO Batch 5 final residual invariant mismatch")) {
      return 1;
    }
  }

  std::printf(
      "dsound_core_spec ok: non_wrap=%llu wrap_split=%llu entire=%llu wrap_hit=%llu\n",
      static_cast<unsigned long long>(hits.count("non_wrap")),
      static_cast<unsigned long long>(hits.count("wrap_split")),
      static_cast<unsigned long long>(hits.count("entire_buffer")),
      static_cast<unsigned long long>(hits.count("wrap_hit_high") + hits.count("wrap_hit_low")));
  return 0;
}
