// SPDX-License-Identifier: LGPL-2.1-or-later
#include "xact_core.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

void requireCheck(bool cond, const char* expr, int line) {
  if (!cond) {
    std::fprintf(stderr, "[xact-core-spec] FAIL line %d: %s\n", line, expr);
    std::exit(1);
  }
}

#define DXCA_REQUIRE(expr) requireCheck(static_cast<bool>(expr), #expr, __LINE__)

using namespace dxca::xact;

void writeU16(std::vector<uint8_t>& buf, size_t off, uint16_t v) {
  buf[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
  buf[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
}

void writeU32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
  buf[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
  buf[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
  buf[off + 2u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
  buf[off + 3u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

void writeF32(std::vector<uint8_t>& buf, size_t off, float v) {
  uint32_t raw = 0u;
  std::memcpy(&raw, &v, sizeof(raw));
  writeU32(buf, off, raw);
}

std::vector<uint8_t> buildSyntheticWaveBank() {
  // Layout: Header(52) + BankData(88) + EntryMeta(48) + EntryNames(128) + WaveData(PCM + ADPCM).
  std::vector<uint8_t> adpcmBlock(29u, 0u);
  adpcmBlock[0] = 0u;              // pred 0
  writeU16(adpcmBlock, 1u, 64u);   // iDelta
  writeU16(adpcmBlock, 3u, 100u);  // sample1
  writeU16(adpcmBlock, 5u, 0u);    // sample2
  std::vector<uint8_t> pcmBytes(64u, 0u);
  for (size_t i = 0u; i < 32u; ++i) {
    writeU16(pcmBytes, i * 2u, static_cast<uint16_t>(static_cast<int16_t>((i + 1) * 100)));
  }

  const uint32_t bankDataOff = 52u;
  const uint32_t bankDataLen = 88u;
  const uint32_t metaOff = bankDataOff + bankDataLen;
  const uint32_t metaLen = 48u;
  const uint32_t namesOff = metaOff + metaLen;
  const uint32_t namesLen = 128u;
  const uint32_t waveOff = namesOff + namesLen;
  const uint32_t waveLen = static_cast<uint32_t>(pcmBytes.size() + adpcmBlock.size());

  std::vector<uint8_t> out(waveOff + waveLen, 0u);
  std::memcpy(out.data(), "WBND", 4u);
  writeU32(out, 4u, 44u);  // version
  writeU32(out, 8u, 44u);  // headerVersion
  writeU32(out, 12u, bankDataOff);
  writeU32(out, 16u, bankDataLen);
  writeU32(out, 20u, metaOff);
  writeU32(out, 24u, metaLen);
  writeU32(out, 28u, namesOff);
  writeU32(out, 32u, namesLen);
  writeU32(out, 44u, waveOff);
  writeU32(out, 48u, waveLen);

  writeU32(out, bankDataOff + 0u, 0u);  // non-compact, in-memory
  writeU32(out, bankDataOff + 4u, 2u);  // 2 entries
  std::memcpy(out.data() + bankDataOff + 8u, "TestBank", 8u);
  writeU32(out, bankDataOff + 72u, 24u);
  writeU32(out, bankDataOff + 76u, 64u);

  // Entry 0: Mono PCM 16-bit 48 kHz
  writeU32(out, metaOff + 0u, 32u << 4u);
  writeU32(out, metaOff + 4u, encodePackedWaveFormat(CodecTag::Pcm, 1u, 48000u, 2u, true));
  writeU32(out, metaOff + 8u, 0u);
  writeU32(out, metaOff + 12u, static_cast<uint32_t>(pcmBytes.size()));

  // Entry 1: Mono MS-ADPCM 44.1 kHz (blockAlign = 7 + 22 => 29)
  writeU32(out, metaOff + 24u, 46u << 4u);
  writeU32(out, metaOff + 28u, encodePackedWaveFormat(CodecTag::Adpcm, 1u, 44100u, 7u, true));
  writeU32(out, metaOff + 32u, static_cast<uint32_t>(pcmBytes.size()));
  writeU32(out, metaOff + 36u, static_cast<uint32_t>(adpcmBlock.size()));

  std::memcpy(out.data() + namesOff + 0u, "BeepPcm", 7u);
  std::memcpy(out.data() + namesOff + 64u, "HitAdpcm", 8u);
  std::memcpy(out.data() + waveOff, pcmBytes.data(), pcmBytes.size());
  std::memcpy(out.data() + waveOff + pcmBytes.size(), adpcmBlock.data(), adpcmBlock.size());
  return out;
}

std::vector<uint8_t> buildSyntheticSoundBank() {
  const uint32_t simpleOff = 128u;
  const uint32_t complexOff = simpleOff + 12u;
  const uint32_t varOff = complexOff + 16u;
  const uint32_t namesOff = varOff + 12u;
  const uint32_t wbNamesOff = namesOff + 32u;
  std::vector<uint8_t> out(wbNamesOff + 64u, 0u);
  std::memcpy(out.data(), "SDBK", 4u);
  writeU16(out, 6u, 46u);
  writeU16(out, 18u, 1u);  // 1 simple cue
  writeU16(out, 20u, 1u);  // 1 complex cue
  writeU16(out, 22u, 2u);  // total cues
  out[24u] = 1u;           // 1 wavebank
  writeU32(out, 28u, simpleOff);
  writeU32(out, 32u, complexOff);
  writeU32(out, 36u, namesOff);
  writeU32(out, 40u, wbNamesOff);
  std::memcpy(out.data() + 44u, "MainSnd", 7u);

  // Simple cue 0 -> wave 0 bank 0 cat 1 -6.0dB +0 cents maxInst 4
  writeU16(out, simpleOff + 0u, 0u);
  out[simpleOff + 2u] = 0u;
  writeU16(out, simpleOff + 4u, 1u);
  writeU16(out, simpleOff + 6u, static_cast<uint16_t>(static_cast<int16_t>(-600)));
  writeU16(out, simpleOff + 8u, 0u);
  out[simpleOff + 10u] = 4u;

  // Complex cue 1 -> 2 variations
  writeU16(out, complexOff + 0u, 2u);
  writeU16(out, complexOff + 2u, 2u);
  writeU16(out, complexOff + 4u, 0u);
  writeU16(out, complexOff + 6u, static_cast<uint16_t>(static_cast<int16_t>(200)));
  out[complexOff + 8u] = 2u;
  writeU32(out, complexOff + 12u, varOff);

  writeU16(out, varOff + 0u, 0u);
  out[varOff + 2u] = 0u;
  out[varOff + 4u] = 0u;
  out[varOff + 5u] = 127u;
  writeU16(out, varOff + 6u, 1u);
  out[varOff + 8u] = 0u;
  out[varOff + 10u] = 128u;
  out[varOff + 11u] = 255u;

  std::memcpy(out.data() + namesOff, "UiClick\0Impact\0", 15u);
  std::memcpy(out.data() + wbNamesOff, "TestBank", 8u);
  return out;
}

std::vector<uint8_t> buildSyntheticXgs() {
  const uint32_t catsOff = 48u;
  const uint32_t varsOff = catsOff + 24u;
  const uint32_t rpcsOff = varsOff + 16u;
  const uint32_t ptsOff = rpcsOff + 8u;
  const uint32_t namesOff = ptsOff + 24u;
  std::vector<uint8_t> out(namesOff + 32u, 0u);
  std::memcpy(out.data(), "XGSF", 4u);
  writeU16(out, 6u, 46u);
  writeU16(out, 8u, 2u);   // 2 cats
  writeU16(out, 10u, 1u);  // 1 var
  writeU16(out, 12u, 1u);  // 1 rpc
  writeU32(out, 16u, catsOff);
  writeU32(out, 20u, varsOff);
  writeU32(out, 24u, rpcsOff);
  writeU32(out, 28u, namesOff);

  // Cat 0 Global, Cat 1 SFX max=2 steal=ReplaceQuietest(3)
  out[catsOff + 0u] = 255u;
  out[catsOff + 12u] = 2u;
  out[catsOff + 13u] = static_cast<uint8_t>(StealPolicy::ReplaceQuietest);

  // Var 0 Distance [0..100], init 25
  writeF32(out, varsOff + 4u, 25.0f);
  writeF32(out, varsOff + 8u, 0.0f);
  writeF32(out, varsOff + 12u, 100.0f);

  // RPC 0 -> var 0 linear 0dB -> -24dB
  writeU16(out, rpcsOff + 0u, 0u);
  out[rpcsOff + 3u] = 2u;
  writeU32(out, rpcsOff + 4u, ptsOff);
  writeF32(out, ptsOff + 0u, 0.0f);
  writeF32(out, ptsOff + 4u, 0.0f);
  writeF32(out, ptsOff + 12u, 100.0f);
  writeF32(out, ptsOff + 16u, -24.0f);

  std::memcpy(out.data() + namesOff, "Global\0SFX\0Distance\0", 20u);
  return out;
}

void testParsersAndDecoders() {
  const auto wbBytes = buildSyntheticWaveBank();
  ParsedWaveBank wb{};
  DXCA_REQUIRE(parseWaveBank(wbBytes, wb));
  DXCA_REQUIRE(wb.entries.size() == 2u && wb.name == "TestBank");
  DXCA_REQUIRE(wb.entries[0].name == "BeepPcm" && wb.entries[0].format.codec == CodecTag::Pcm);
  DXCA_REQUIRE(wb.entries[1].name == "HitAdpcm" && wb.entries[1].format.codec == CodecTag::Adpcm);

  std::vector<int16_t> pcm;
  DXCA_REQUIRE(decodeWaveEntryPcm16(wbBytes, wb, 0u, pcm));
  DXCA_REQUIRE(pcm.size() == 32u && pcm[0] == 100 && pcm[31] == 3200);
  DXCA_REQUIRE(decodeWaveEntryPcm16(wbBytes, wb, 1u, pcm));
  DXCA_REQUIRE(pcm.size() >= 16u);

  const auto sbBytes = buildSyntheticSoundBank();
  ParsedSoundBank sb{};
  DXCA_REQUIRE(parseSoundBank(sbBytes, sb));
  DXCA_REQUIRE(sb.cues.size() == 2u && sb.waveBankNames.size() == 1u);
  DXCA_REQUIRE(sb.cues[0].name == "UiClick" && std::fabs(sb.cues[0].volumeDb + 6.0f) < 0.05f);
  DXCA_REQUIRE(sb.cues[1].name == "Impact" && sb.cues[1].isComplex &&
               sb.cues[1].variations.size() == 2u);

  const auto xgsBytes = buildSyntheticXgs();
  ParsedGlobalSettings xgs{};
  DXCA_REQUIRE(parseGlobalSettings(xgsBytes, xgs));
  DXCA_REQUIRE(xgs.categories.size() == 2u && xgs.categories[1].name == "SFX");
  DXCA_REQUIRE(xgs.variables.size() == 1u && xgs.variables[0].name == "Distance");
  DXCA_REQUIRE(std::fabs(evaluateRpcCurve(xgs.rpcCurves[0], 50.0f) + 12.0f) < 0.01f);
  // Real XACT3 v46 packed SDBK: simple cues + complex sound (clips/events) + variation-table cue + wrapped soundOff OOB test.
  {
    const uint32_t wbNamesOff = 144u;
    const uint32_t simpleOff = wbNamesOff + 64u;
    const uint32_t complexOff = simpleOff + 10u;        // 2 * 5B
    const uint32_t sound0Off = complexOff + 30u;        // 2 * 15B
    const uint32_t soundCplxOff = sound0Off + 12u;      // 12B simple sound
    const uint32_t clipEventsOff = soundCplxOff + 20u;  // 10B + 9B clip + 1B pad
    const uint32_t varTableOff = clipEventsOff + 20u;   // 1B + 6B + 9B event + pad
    const uint32_t cueNamesOff = varTableOff + 20u;     // 8B hdr + 2 * 5B wave entries
    std::vector<uint8_t> realSb(cueNamesOff + 48u, 0u);
    std::memcpy(realSb.data(), "SDBK", 4u);
    writeU16(realSb, 6u, 46u);
    writeU16(realSb, 19u, 2u);  // 2 simple cues
    writeU16(realSb, 21u, 2u);  // 2 complex cues (1 complex sound + 1 variation table)
    realSb[27u] = 1u;           // 1 wavebank
    writeU32(realSb, 34u, simpleOff);
    writeU32(realSb, 38u, complexOff);
    writeU32(realSb, 42u, cueNamesOff);
    writeU32(realSb, 58u, wbNamesOff);
    std::memcpy(realSb.data() + 74u, "RealBank", 8u);
    std::memcpy(realSb.data() + wbNamesOff, "RealWaves", 9u);
    // Simple cue 0 -> valid sound0 (0xB4 = 0 dB, wave 3, wb 0)
    realSb[simpleOff + 0u] = 0u;
    writeU32(realSb, simpleOff + 1u, sound0Off);
    realSb[sound0Off + 0u] = 0u;
    writeU16(realSb, sound0Off + 1u, 1u);
    realSb[sound0Off + 3u] = 0xB4u;  // 0 dB
    writeU16(realSb, sound0Off + 9u, 3u);
    realSb[sound0Off + 11u] = 0u;
    // Simple cue 1 -> wrapped soundOff = 0xFFFFFFF8 must NOT OOB read
    realSb[simpleOff + 5u] = 0u;
    writeU32(realSb, simpleOff + 6u, 0xFFFFFFF8u);
    // Complex cue 0 -> single complex sound (cFlags = 0x04, maxInstances = 3)
    realSb[complexOff + 0u] = 0x04u;
    writeU32(realSb, complexOff + 1u, soundCplxOff);
    realSb[complexOff + 9u] = 3u;
    // Complex sound (sFlags = 0x01, 1 clip -> PlayWave event wave 7 wb 0)
    realSb[soundCplxOff + 0u] = 0x01u;
    writeU16(realSb, soundCplxOff + 1u, 1u);
    realSb[soundCplxOff + 3u] = 0xB4u;
    realSb[soundCplxOff + 9u] = 1u;  // 1 clip
    writeU32(realSb, soundCplxOff + 11u, clipEventsOff);
    realSb[clipEventsOff + 0u] = 1u;           // 1 event
    writeU32(realSb, clipEventsOff + 1u, 1u);  // evType = 1 (PlayWave)
    writeU16(realSb, clipEventsOff + 8u, 7u);  // waveIndex = 7
    realSb[clipEventsOff + 10u] = 0u;          // wbIndex = 0
    // Complex cue 1 -> variation table (cFlags = 0x00, maxInstances = 5, 2 Wave entries)
    realSb[complexOff + 15u] = 0x00u;
    writeU32(realSb, complexOff + 16u, varTableOff);
    realSb[complexOff + 24u] = 5u;
    writeU16(realSb, varTableOff + 0u, 2u);  // 2 entries
    writeU16(realSb, varTableOff + 2u, 0u);  // tableType 0 (Wave)
    writeU16(realSb, varTableOff + 8u, 11u);
    realSb[varTableOff + 10u] = 0u;
    realSb[varTableOff + 11u] = 0u;
    realSb[varTableOff + 12u] = 127u;
    writeU16(realSb, varTableOff + 13u, 12u);
    realSb[varTableOff + 15u] = 0u;
    realSb[varTableOff + 16u] = 128u;
    realSb[varTableOff + 17u] = 255u;
    std::memcpy(realSb.data() + cueNamesOff, "Footstep\0BadWrap\0CplxSnd\0VarCue\0", 32u);

    ParsedSoundBank rsb{};
    DXCA_REQUIRE(parseSoundBank(realSb, rsb));
    DXCA_REQUIRE(rsb.waveBankNames.size() == 1u && rsb.waveBankNames[0] == "RealWaves");
    DXCA_REQUIRE(rsb.cues.size() == 4u && rsb.cues[0].name == "Footstep");
    DXCA_REQUIRE(std::fabs(rsb.cues[0].volumeDb) < 0.05f);
    DXCA_REQUIRE(rsb.cues[0].variations.size() == 1u && rsb.cues[0].variations[0].waveIndex == 3u);
    DXCA_REQUIRE(rsb.cues[1].variations.empty());
    DXCA_REQUIRE(rsb.cues[2].name == "CplxSnd" && rsb.cues[2].maxInstances == 3u &&
                 rsb.cues[2].variations.size() == 1u && rsb.cues[2].variations[0].waveIndex == 7u);
    DXCA_REQUIRE(rsb.cues[3].name == "VarCue" && rsb.cues[3].maxInstances == 5u &&
                 rsb.cues[3].variations.size() == 2u &&
                 rsb.cues[3].variations[0].waveIndex == 11u &&
                 rsb.cues[3].variations[1].waveIndex == 12u);
  }

  // Real XACT3 tool-version 42 packed XGSF (catNamesOff@57, varNamesOff@61, rpcsOff@65, stride 10B, steal>>3, 5B RPC header).
  {
    const uint32_t catsOff = 80u;
    const uint32_t varsOff = catsOff + 20u;      // 2 * 10B
    const uint32_t catNamesOff = varsOff + 13u;  // 1 * 13B
    const uint32_t varNamesOff = catNamesOff + 16u;
    const uint32_t rpcsOff = varNamesOff + 16u;
    std::vector<uint8_t> realXgs(rpcsOff + 32u, 0u);
    std::memcpy(realXgs.data(), "XGSF", 4u);
    writeU16(realXgs, 6u, 42u);  // Genuine XACT3 XGSF tool version = 42
    writeU16(realXgs, 19u, 2u);  // 2 categories
    writeU16(realXgs, 21u, 1u);  // 1 variable
    writeU16(realXgs, 27u, 1u);  // 1 RPC
    writeU32(realXgs, 33u, catsOff);
    writeU32(realXgs, 37u, varsOff);
    writeU32(realXgs, 57u, catNamesOff);
    writeU32(realXgs, 61u, varNamesOff);
    writeU32(realXgs, 65u, rpcsOff);
    // Cat 0 (10B): maxInst=8, fadeIn=10, fadeOut=20, steal=ReplaceQuietest(3)<<3, vol=0xB4 (0dB)
    realXgs[catsOff + 0u] = 8u;
    writeU16(realXgs, catsOff + 1u, 10u);
    writeU16(realXgs, catsOff + 3u, 20u);
    realXgs[catsOff + 5u] = static_cast<uint8_t>(3u << 3u);
    realXgs[catsOff + 8u] = 0xB4u;
    // Cat 1 (10B): maxInst=4, fadeIn=15, fadeOut=25, steal=FailToPlay(0)<<3, vol=0x5A (-12dB)
    realXgs[catsOff + 10u] = 4u;
    writeU16(realXgs, catsOff + 11u, 15u);
    writeU16(realXgs, catsOff + 13u, 25u);
    realXgs[catsOff + 15u] = 0u;
    realXgs[catsOff + 18u] = 0x5Au;
    // Var 0 (13B)
    realXgs[varsOff + 0u] = 0u;
    writeF32(realXgs, varsOff + 1u, 10.0f);
    writeF32(realXgs, varsOff + 5u, 0.0f);
    writeF32(realXgs, varsOff + 9u, 100.0f);
    std::memcpy(realXgs.data() + catNamesOff, "Global\0SFX\0", 11u);
    std::memcpy(realXgs.data() + varNamesOff, "Dist\0", 5u);
    // RPC 0 (5B header: u16 var=0, u8 pts=2, u16 property=0 (Volume in 1/100 dB))
    writeU16(realXgs, rpcsOff + 0u, 0u);
    realXgs[rpcsOff + 2u] = 2u;
    writeU16(realXgs, rpcsOff + 3u, 0u);
    writeF32(realXgs, rpcsOff + 5u, 0.0f);
    writeF32(realXgs, rpcsOff + 9u, 0.0f);
    writeF32(realXgs, rpcsOff + 14u, 100.0f);
    writeF32(realXgs, rpcsOff + 18u, -2400.0f);

    ParsedGlobalSettings rxgs{};
    DXCA_REQUIRE(parseGlobalSettings(realXgs, rxgs));
    DXCA_REQUIRE(rxgs.isRealPacked);
    DXCA_REQUIRE(rxgs.categories.size() == 2u && rxgs.categories[0].name == "Global" &&
                 rxgs.categories[1].name == "SFX");
    DXCA_REQUIRE(rxgs.categories[0].stealPolicy == StealPolicy::ReplaceQuietest);
    DXCA_REQUIRE(rxgs.categories[1].fadeInMs == 15u &&
                 std::fabs(rxgs.categories[1].volumeDb + 12.04f) < 0.2f);
    DXCA_REQUIRE(rxgs.variables.size() == 1u && rxgs.variables[0].name == "Dist");
    DXCA_REQUIRE(rxgs.rpcCurves.size() == 1u &&
                 std::fabs(evaluateRpcCurve(rxgs.rpcCurves[0], 50.0f) + 1200.0f) < 0.5f);
  }
}

void testCategoryStealingAndFuzzSafety() {
  std::vector<CategorySlotState> slots;
  DXCA_REQUIRE(acquireCategorySlot(slots, 2u, StealPolicy::ReplaceQuietest, 10u, 0.8f, 1u).allowed);
  DXCA_REQUIRE(acquireCategorySlot(slots, 2u, StealPolicy::ReplaceQuietest, 11u, 0.2f, 2u).allowed);
  const auto stolen = acquireCategorySlot(slots, 2u, StealPolicy::ReplaceQuietest, 12u, 0.6f, 3u);
  DXCA_REQUIRE(stolen.allowed && stolen.stolenCueId == 11u);
  const auto rejected = acquireCategorySlot(slots, 2u, StealPolicy::FailToPlay, 13u, 1.0f, 4u);
  DXCA_REQUIRE(!rejected.allowed);

  // Truncated / malformed fuzz payloads must never crash or OOB.
  for (uint32_t seed = 1u; seed <= 64u; ++seed) {
    std::vector<uint8_t> junk((seed * 19u) % 257u, static_cast<uint8_t>(seed * 37u));
    if (junk.size() >= 4u) {
      std::memcpy(junk.data(), (seed & 1u) ? "WBND" : "SDBK", 4u);
    }
    ParsedWaveBank wb{};
    ParsedSoundBank sb{};
    ParsedGlobalSettings xgs{};
    (void)parseWaveBank(junk, wb);
    (void)parseSoundBank(junk, sb);
    (void)parseGlobalSettings(junk, xgs);
  }
}

}  // namespace

int main() {
  testParsersAndDecoders();
  testCategoryStealingAndFuzzSafety();
  std::printf("[xact-core-spec] PASS\n");
  return 0;
}
