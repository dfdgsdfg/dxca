// SPDX-License-Identifier: LGPL-2.1-or-later
// Structure-aware minimal valid binary seeds for all 16 codec/parser/DSP fuzz selectors.
#pragma once

#include "dxca/audio_c.h"
#include "protocol/wire_validate.hpp"
#include "sapi_core.hpp"
#include "xact_core.hpp"
#include "xwma_decoder.hpp"

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace dxca::fuzz {

inline void writeU16Le(std::vector<uint8_t>& b, size_t off, uint16_t v) {
  if (off + 2u > b.size()) return;
  b[off] = static_cast<uint8_t>(v & 0xFFu);
  b[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
}

inline void writeU32Le(std::vector<uint8_t>& b, size_t off, uint32_t v) {
  if (off + 4u > b.size()) return;
  b[off] = static_cast<uint8_t>(v & 0xFFu);
  b[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
  b[off + 2u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
  b[off + 3u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

inline void writeF32Le(std::vector<uint8_t>& b, size_t off, float v) {
  if (off + 4u > b.size()) return;
  uint32_t bits = 0u;
  std::memcpy(&bits, &v, sizeof(bits));
  writeU32Le(b, off, bits);
}

inline std::vector<uint8_t> withSelector(uint8_t sel, const std::vector<uint8_t>& body) {
  std::vector<uint8_t> out;
  out.reserve(body.size() + 1u);
  out.push_back(sel);
  out.insert(out.end(), body.begin(), body.end());
  return out;
}

inline std::vector<uint8_t> seedWbnd() {
  const uint32_t bdOff = 52u, bdLen = 88u, mOff = 140u, mLen = 24u, nOff = 164u, nLen = 64u,
                 wOff = 228u, wLen = 32u;
  std::vector<uint8_t> b(wOff + wLen, 0u);
  std::memcpy(b.data(), "WBND", 4u);
  writeU32Le(b, 4u, 44u);
  writeU32Le(b, 8u, 44u);
  writeU32Le(b, 12u, bdOff);
  writeU32Le(b, 16u, bdLen);
  writeU32Le(b, 20u, mOff);
  writeU32Le(b, 24u, mLen);
  writeU32Le(b, 28u, nOff);
  writeU32Le(b, 32u, nLen);
  writeU32Le(b, 44u, wOff);
  writeU32Le(b, 48u, wLen);
  writeU32Le(b, bdOff + 4u, 1u);
  std::memcpy(b.data() + bdOff + 8u, "FuzzWB", 6u);
  writeU32Le(b, bdOff + 72u, 24u);
  writeU32Le(b, bdOff + 76u, 64u);
  writeU32Le(b, mOff + 0u, 16u << 4u);
  writeU32Le(b, mOff + 4u,
             dxca::xact::encodePackedWaveFormat(dxca::xact::CodecTag::Pcm, 1u, 48000u, 2u, true));
  writeU32Le(b, mOff + 8u, 0u);
  writeU32Le(b, mOff + 12u, wLen);
  std::memcpy(b.data() + nOff, "Beep", 4u);
  return withSelector(0u, b);
}

inline std::vector<uint8_t> seedSdbk() {
  std::vector<uint8_t> b(192u, 0u);
  std::memcpy(b.data(), "SDBK", 4u);
  writeU16Le(b, 6u, 46u);
  writeU16Le(b, 18u, 1u);
  writeU16Le(b, 20u, 0u);
  writeU16Le(b, 22u, 1u);
  b[24u] = 1u;
  writeU32Le(b, 28u, 128u);
  writeU32Le(b, 36u, 140u);
  writeU32Le(b, 40u, 160u);
  std::memcpy(b.data() + 140u, "Cue0", 4u);
  std::memcpy(b.data() + 160u, "FuzzWB", 6u);
  return withSelector(1u, b);
}

inline std::vector<uint8_t> seedXgsf() {
  std::vector<uint8_t> b(128u, 0u);
  std::memcpy(b.data(), "XGSF", 4u);
  writeU16Le(b, 6u, 46u);
  writeU16Le(b, 8u, 1u);
  writeU32Le(b, 16u, 48u);
  writeU32Le(b, 28u, 96u);
  b[48u] = 255u;
  return withSelector(2u, b);
}

inline std::vector<uint8_t> seedSmf() {
  const std::vector<uint8_t> smf = {
      'M', 'T', 'h', 'd', 0,  0,    0,    6,  0,   0,    0,    1,  0, 96,   'M',  'T',  'r',
      'k', 0,   0,   0,   12, 0x00, 0x90, 60, 100, 0x40, 0x80, 60, 0, 0x00, 0xFF, 0x2F, 0x00,
  };
  return withSelector(3u, smf);
}

inline std::vector<uint8_t> seedRiffWave() {
  std::vector<uint8_t> b(52u, 0u);
  std::memcpy(b.data() + 0u, "RIFF", 4u);
  writeU32Le(b, 4u, 44u);
  std::memcpy(b.data() + 8u, "WAVE", 4u);
  std::memcpy(b.data() + 12u, "fmt ", 4u);
  writeU32Le(b, 16u, 16u);
  writeU16Le(b, 20u, 1u);      // PCM
  writeU16Le(b, 22u, 1u);      // mono
  writeU32Le(b, 24u, 48000u);  // rate
  writeU32Le(b, 28u, 96000u);  // byteRate
  writeU16Le(b, 32u, 2u);      // blockAlign
  writeU16Le(b, 34u, 16u);     // bits
  std::memcpy(b.data() + 36u, "data", 4u);
  writeU32Le(b, 40u, 8u);
  return withSelector(3u, b);
}

inline std::vector<uint8_t> seedAdpcmMs() {
  std::vector<uint8_t> b(6u + 32u, 0u);
  b[0] = 1u;  // mono
  writeU16Le(b, 1u, 32u);
  writeU16Le(b, 3u, 0u);
  b[5] = 0u;  // MS-ADPCM
  b[6] = 0u;
  writeU16Le(b, 7u, 16u);
  return withSelector(4u, b);
}

inline std::vector<uint8_t> seedAdpcmMsOverflowRegression() {
  // Regression seed from ASan+UBSan libFuzzer hunt: repeated nibble=8 (768x adapt)
  // previously triggered signed int32_t overflow in decodeMsAdpcmToS16 delta update.
  std::vector<uint8_t> b(6u + 48u, 0x88u);
  b[0] = 1u;  // mono
  writeU16Le(b, 1u, 48u);
  writeU16Le(b, 3u, 0u);
  b[5] = 0u;  // MS-ADPCM
  b[6] = 0u;
  writeU16Le(b, 7u, 16384u);  // large initial delta
  writeU16Le(b, 9u, 0u);
  writeU16Le(b, 11u, 0u);
  return withSelector(4u, b);
}

inline std::vector<uint8_t> seedAdpcmIma() {
  std::vector<uint8_t> b(6u + 36u, 0u);
  b[0] = 1u;
  writeU16Le(b, 1u, 36u);
  writeU16Le(b, 3u, 65u);
  b[5] = 1u;  // IMA-ADPCM
  return withSelector(4u, b);
}

inline std::vector<uint8_t> seedXwma() {
  std::vector<uint8_t> b(16u + 8u, 0u);
  writeU16Le(b, 0u, dxca::xaudio2::kWaveFormatWmaAudio2);
  writeU16Le(b, 2u, 2u);
  writeU32Le(b, 4u, 48000u);
  writeU32Le(b, 8u, 16000u);
  writeU16Le(b, 12u, 1024u);
  writeU16Le(b, 14u, 16u);
  writeU32Le(b, 16u, 4096u);
  writeU32Le(b, 20u, 8192u);
  return withSelector(5u, b);
}

inline std::vector<uint8_t> seedPcm() {
  std::vector<uint8_t> b(1u + 64u, 0u);
  b[0] = DXCA_FMT_STEREO16;
  return withSelector(6u, b);
}

inline std::vector<uint8_t> seedSapi() {
  const std::string xml =
      "<rate absspeed=\"2\"><pitch absmiddle=\"-1\">Hello &amp; world</pitch></rate>";
  std::vector<uint8_t> b;
  b.push_back(static_cast<uint8_t>(dxca::sapi::kSpfIsXml));
  b.insert(b.end(), xml.begin(), xml.end());
  return withSelector(7u, b);
}

inline std::vector<uint8_t> seedConfig() {
  const std::string ini =
      "[default]\nsample_rate = 48000\nperiod_frames = 256\n[app:game.exe]\nhrtf = kemar\n";
  std::vector<uint8_t> b(ini.begin(), ini.end());
  return withSelector(8u, b);
}

inline std::vector<uint8_t> seedRing() {
  std::vector<uint8_t> b(12u, 0u);
  writeU32Le(b, 0u, 512u);
  writeU16Le(b, 4u, 16u);
  writeU16Le(b, 6u, 64u);
  writeU32Le(b, 8u, 16u);
  return withSelector(9u, b);
}

inline std::vector<uint8_t> seedDxhrV2() {
  // Minimal valid DXHR v2 ("DXH2"): 2 azBins x 2 elBins x 32 taps.
  const uint32_t az = 2u, el = 2u, taps = 32u;
  const size_t entryBytes = 8u + 2u * taps * sizeof(float);
  const size_t total = 24u + el * sizeof(float) + az * el * entryBytes;
  std::vector<uint8_t> b(8u + total, 0u);
  writeF32Le(b, 0u, 30.0f);   // azDeg
  writeF32Le(b, 4u, -10.0f);  // elDeg
  const size_t base = 8u;
  writeU32Le(b, base + 0u, dxca::protocol::kDxhrV2Magic);
  writeU16Le(b, base + 4u, 2u);
  writeU16Le(b, base + 6u, 0u);
  writeU32Le(b, base + 8u, 48000u);
  writeU32Le(b, base + 12u, az);
  writeU32Le(b, base + 16u, el);
  writeU32Le(b, base + 20u, taps);
  writeF32Le(b, base + 24u, -20.0f);
  writeF32Le(b, base + 28u, 20.0f);
  size_t off = base + 24u + el * sizeof(float);
  for (uint32_t i = 0u; i < az * el; ++i) {
    writeF32Le(b, off, 1.0f);
    writeF32Le(b, off + 4u, 2.0f);
    off += 8u;
    writeF32Le(b, off, 1.0f);
    writeF32Le(b, off + taps * sizeof(float), 1.0f);
    off += 2u * taps * sizeof(float);
  }
  return withSelector(10u, b);
}

inline std::vector<uint8_t> seedX3dAndXa2() {
  std::vector<uint8_t> b(64u, 0u);
  writeF32Le(b, 0u, 343.5f);  // speed of sound
  writeF32Le(b, 4u, 3.0f);    // emitter x
  writeF32Le(b, 8u, 0.5f);    // emitter y
  writeF32Le(b, 12u, 4.0f);   // emitter z
  writeF32Le(b, 16u, 1.0f);   // vel x
  writeF32Le(b, 20u, 0.0f);   // vel y
  writeF32Le(b, 24u, -2.0f);  // vel z
  writeF32Le(b, 28u, 1.0f);   // curve scaler
  writeF32Le(b, 32u, 1.0f);   // doppler scaler
  writeF32Le(b, 36u, 0.5f);   // cutoff / reverb decay
  writeF32Le(b, 40u, 1.0f);   // resonance / wet-dry
  b[44u] = 2u;                // dst channels
  b[45u] = 0xFFu;             // flags
  return withSelector(11u, b);
}

inline std::vector<uint8_t> seedAvrtAndConfig() {
  std::vector<uint8_t> b(32u, 0u);
  b[0] = 0u;                     // Pro Audio
  b[1] = 2u;                     // Audio
  b[2] = 2u;                     // AVRT_PRIORITY_CRITICAL (+2)
  writeU32Le(b, 4u, 100000u);    // periodHns
  writeU32Le(b, 8u, 10000000u);  // qpcFreq
  writeU32Le(b, 12u, 256u);      // periodFrames
  writeU32Le(b, 16u, 48000u);    // sampleRate
  return withSelector(12u, b);
}

inline std::vector<uint8_t> seedDsoundAndOpenAl() {
  std::vector<uint8_t> b(48u, 0u);
  writeU32Le(b, 0u, 4096u);    // bufBytes
  writeU32Le(b, 4u, 512u);     // lockOff
  writeU32Le(b, 8u, 1024u);    // lockBytes
  writeU32Le(b, 12u, 256u);    // prevPlay
  writeU32Le(b, 16u, 768u);    // curPlay
  writeU32Le(b, 20u, 600u);    // notifyPos
  writeF32Le(b, 24u, 2.5f);    // distance
  writeF32Le(b, 28u, 1.0f);    // refDist
  writeF32Le(b, 32u, 100.0f);  // maxDist
  writeF32Le(b, 36u, 1.0f);    // rolloff
  return withSelector(13u, b);
}

inline std::vector<uint8_t> seedGuardsStateful() {
  std::vector<uint8_t> b(48u, 0u);
  for (size_t i = 0u; i < b.size(); ++i) {
    b[i] = static_cast<uint8_t>((i * 37u + 11u) & 0xFFu);
  }
  return withSelector(14u, b);
}

inline std::vector<uint8_t> seedMixerRtStream() {
  // Sequence of compact 8-byte commands driving live MixerRt + EfxDspRt.
  std::vector<uint8_t> b = {
      0, 0, 1, 0, 0,   0,   0,   0,  // createVoice 1
      1, 0, 1, 0, 0,   0,   0,   0,  // setStaticBuffer v=1 buf=1
      3, 0, 1, 0, 128, 128, 64,  0,  // setVoiceParams v=1
      4, 0, 1, 1, 100, 50,  200, 0,  // setEfxEffect slot=1 type=reverb
      5, 0, 1, 1, 128, 0,   0,   0,  // setEfxSlot + send
      2, 0, 1, 0, 0,   0,   0,   0,  // playVoice 1
      6, 0, 1, 0, 0,   0,   0,   0,  // renderBlock
      7, 0, 1, 0, 0,   0,   0,   0,  // deleteVoice 1
  };
  return withSelector(15u, b);
}

inline std::vector<std::vector<uint8_t>> allStructuredSeeds() {
  return {
      seedWbnd(),
      seedSdbk(),
      seedXgsf(),
      seedSmf(),
      seedRiffWave(),
      seedAdpcmMs(),
      seedAdpcmMsOverflowRegression(),
      seedAdpcmIma(),
      seedXwma(),
      seedPcm(),
      seedSapi(),
      seedConfig(),
      seedRing(),
      seedDxhrV2(),
      seedX3dAndXa2(),
      seedAvrtAndConfig(),
      seedDsoundAndOpenAl(),
      seedGuardsStateful(),
      seedMixerRtStream(),
  };
}

}  // namespace dxca::fuzz
