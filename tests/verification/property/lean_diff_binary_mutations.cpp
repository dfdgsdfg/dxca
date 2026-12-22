// SPDX-License-Identifier: LGPL-2.1-or-later
// Lean differential suite: production binary parser mutations.
#include "lean_oracle_client.hpp"

namespace dxca::test::lean_diff {

bool checkProductionBinaryMutations(LeanOracleClient& oracle, SplitMix64& rng) {
  auto putU16Le = [](std::vector<uint8_t>& b, size_t off, uint16_t v) {
    b[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
  };
  auto putU32Le = [](std::vector<uint8_t>& b, size_t off, uint32_t v) {
    b[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 2u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    b[off + 3u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
  };
  auto putU16Be = [](std::vector<uint8_t>& b, size_t off, uint16_t v) {
    b[off + 0u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>(v & 0xFFu);
  };
  auto putU32Be = [](std::vector<uint8_t>& b, size_t off, uint32_t v) {
    b[off + 0u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    b[off + 2u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 3u] = static_cast<uint8_t>(v & 0xFFu);
  };
  auto putF32Le = [](std::vector<uint8_t>& b, size_t off, float v) {
    std::memcpy(b.data() + off, &v, sizeof(float));
  };

  // 1. Real XACT WaveBank ("WBND") parser mutation checks against Lean val_wbnd / val_wbnd_slice
  {
    std::vector<uint8_t> canonical(384u, 0u);
    std::memcpy(canonical.data(), "WBND", 4u);
    putU32Le(canonical, 4u, 46u);  // version
    putU32Le(canonical, 8u, 44u);  // headerVersion
    // 5 segments starting at offset 12: BankData(52,80), EntryMeta(132,48), EntryNames(180,128), Extra(0,0), WaveData(320,64)
    putU32Le(canonical, 12u, 52u);
    putU32Le(canonical, 16u, 80u);
    putU32Le(canonical, 20u, 132u);
    putU32Le(canonical, 24u, 48u);
    putU32Le(canonical, 28u, 180u);
    putU32Le(canonical, 32u, 128u);
    putU32Le(canonical, 44u, 320u);
    putU32Le(canonical, 48u, 64u);
    // BankData @ 52
    putU32Le(canonical, 52u, 0u);  // flags (non-compact)
    putU32Le(canonical, 56u, 2u);  // entryCount
    std::memcpy(canonical.data() + 60u, "DIFF_WB", 7u);
    putU32Le(canonical, 124u, 24u);  // elemMetaSize
    putU32Le(canonical, 128u, 64u);  // elemNameSize
    // EntryMeta @ 132 (2 * 24B)
    const uint32_t pcmFmt =
        dxca::xact::encodePackedWaveFormat(dxca::xact::CodecTag::Pcm, 1u, 48000u, 2u, true);
    for (uint32_t e = 0u; e < 2u; ++e) {
      const size_t eo = 132u + e * 24u;
      putU32Le(canonical, eo + 0u, 16u << 4u);
      putU32Le(canonical, eo + 4u, pcmFmt);
      putU32Le(canonical, eo + 8u, e * 32u);
      putU32Le(canonical, eo + 12u, 32u);
    }
    std::memcpy(canonical.data() + 180u, "w0", 2u);
    std::memcpy(canonical.data() + 244u, "w1", 2u);

    dxca::xact::ParsedWaveBank wb{};
    std::vector<int16_t> pcm;
    if (!dxca::xact::parseWaveBank(canonical, wb) || wb.entries.size() != 2u ||
        !dxca::xact::decodeWaveEntryPcm16(canonical, wb, 0u, pcm) ||
        !dxca::xact::decodeWaveEntryPcm16(canonical, wb, 1u, pcm)) {
      std::fprintf(stderr, "Canonical WBND parse/decode failed!\n");
      return false;
    }

    for (int i = 0; i < 80; ++i) {
      std::vector<uint8_t> mut = canonical;
      const uint32_t kind = rng.range(0u, 9u);
      switch (kind) {
        case 0u:
          mut[0] = 'X';
          break;  // bad magic
        case 1u:
          putU32Le(mut, 4u, rng.range(0u, 90u));
          break;  // version
        case 2u:
          putU32Le(mut, 12u, rng.range(0u, 512u));
          break;  // bankDataOff
        case 3u:
          putU32Le(mut, 16u, rng.range(0u, 128u));
          break;  // bankDataLen
        case 4u:
          putU32Le(mut, 20u, rng.range(0u, 512u));
          break;  // entryMetaOff
        case 5u:
          putU32Le(mut, 24u, rng.range(0u, 96u));
          break;  // entryMetaLen
        case 6u:
          putU32Le(mut, 44u, rng.range(0u, 512u));
          break;  // waveDataOff
        case 7u:
          putU32Le(mut, 56u, rng.range(0u, 200000u));
          break;  // entryCount
        case 8u:
          putU32Le(mut, 140u, rng.range(0u, 512u));  // entry0 playOff
          putU32Le(mut, 144u, rng.range(0u, 512u));
          break;  // entry0 playLen
        default:
          mut.resize(rng.range(0u, 380u));
          break;  // file truncation
      }
      dxca::xact::ParsedWaveBank parsed{};
      const bool cppOk = dxca::xact::parseWaveBank(mut, parsed);
      if (mut.size() >= 52u) {
        const uint32_t magic = dxca::xact::readU32Le(mut, 0u);
        const uint32_t ver = dxca::xact::readU32Le(mut, 4u);
        const size_t segBase = (ver >= 42u) ? 12u : 8u;
        const uint32_t bOff = dxca::xact::readU32Le(mut, segBase + 0u);
        const uint32_t bLen = dxca::xact::readU32Le(mut, segBase + 4u);
        const uint32_t mOff = dxca::xact::readU32Le(mut, segBase + 8u);
        const uint32_t mLen = dxca::xact::readU32Le(mut, segBase + 12u);
        const uint32_t wOff = dxca::xact::readU32Le(mut, segBase + 32u);
        const uint32_t wLen = dxca::xact::readU32Le(mut, segBase + 36u);
        if (bLen >= 80u && static_cast<uint64_t>(bOff) + bLen <= mut.size()) {
          const uint32_t flags = dxca::xact::readU32Le(mut, bOff);
          const uint32_t cnt = dxca::xact::readU32Le(mut, bOff + 4u);
          const uint32_t elemMeta = dxca::xact::readU32Le(mut, bOff + 72u);
          const uint32_t cmp = ((flags & 0x00020000u) != 0u) ? 1u : 0u;
          std::ostringstream q;
          q << "val_wbnd " << magic << ' ' << ver << ' ' << mut.size() << ' ' << bOff << ' ' << bLen
            << ' ' << mOff << ' ' << mLen << ' ' << wOff << ' ' << wLen << ' ' << cnt << ' '
            << elemMeta << ' ' << cmp;
          const std::string leanRes = oracle.query(q.str());
          if (!expectEq("mut_wbnd_parser", cppOk ? "1" : "0", leanRes)) return false;
        } else if (cppOk) {
          std::fprintf(stderr, "WBND parser accepted out-of-bounds bankData segment!\n");
          return false;
        }
      } else if (cppOk) {
        std::fprintf(stderr, "WBND parser accepted <52B truncated blob!\n");
        return false;
      }
      if (cppOk && !parsed.entries.empty()) {
        std::vector<int16_t> dec;
        const bool decOk = dxca::xact::decodeWaveEntryPcm16(mut, parsed, 0u, dec);
        std::ostringstream qs;
        qs << "val_wbnd_slice " << mut.size() << ' ' << parsed.waveDataBaseOffset << ' '
           << parsed.entries[0].playOffset << ' ' << parsed.entries[0].playLength;
        const std::string leanSlice = oracle.query(qs.str());
        if (leanSlice == "0" && decOk) {
          std::fprintf(stderr, "WBND decodeWaveEntryPcm16 bypassed Lean val_wbnd_slice reject!\n");
          return false;
        }
      }
    }
  }

  // 2. Real XACT SoundBank ("SDBK") parser mutation checks against Lean val_sdbk
  {
    std::vector<uint8_t> canonical(160u, 0u);
    std::memcpy(canonical.data(), "SDBK", 4u);
    putU16Le(canonical, 6u, 46u);    // version
    putU16Le(canonical, 18u, 1u);    // simpleCount
    putU16Le(canonical, 20u, 0u);    // complexCount
    canonical[24u] = 1u;             // wbCount
    putU32Le(canonical, 28u, 112u);  // simpleCuesOff
    putU32Le(canonical, 36u, 128u);  // cueNamesOff
    putU32Le(canonical, 40u, 44u);   // wbNamesOff
    std::memcpy(canonical.data() + 44u, "WB0", 3u);
    std::memcpy(canonical.data() + 128u, "cue0", 4u);

    dxca::xact::ParsedSoundBank sb{};
    if (!dxca::xact::parseSoundBank(canonical, sb)) {
      std::fprintf(stderr, "Canonical SDBK parse failed!\n");
      return false;
    }
    for (int i = 0; i < 60; ++i) {
      std::vector<uint8_t> mut = canonical;
      const uint32_t kind = rng.range(0u, 4u);
      switch (kind) {
        case 0u:
          mut[0] = 'Z';
          break;
        case 1u:
          putU16Le(mut, 6u, static_cast<uint16_t>(rng.range(0u, 90u)));
          break;
        case 2u:
          putU16Le(mut, 18u, static_cast<uint16_t>(rng.range(0u, 45000u)));
          break;
        case 3u:
          putU16Le(mut, 20u, static_cast<uint16_t>(rng.range(0u, 45000u)));
          break;
        default:
          mut.resize(rng.range(0u, 64u));
          break;
      }
      dxca::xact::ParsedSoundBank parsed{};
      const bool cppOk = dxca::xact::parseSoundBank(mut, parsed);
      const uint32_t magic = dxca::xact::readU32Le(mut, 0u);
      const uint32_t ver = dxca::xact::readU16Le(mut, 6u);
      const uint32_t sc = dxca::xact::readU16Le(mut, 18u);
      const uint32_t cc = dxca::xact::readU16Le(mut, 20u);
      std::ostringstream q;
      q << "val_sdbk " << magic << ' ' << ver << ' ' << mut.size() << ' ' << sc << ' ' << cc;
      if (!expectEq("mut_sdbk_parser", cppOk ? "1" : "0", oracle.query(q.str()))) return false;
    }
  }

  // 3. Real XACT GlobalSettings ("XGSF") parser mutation checks against Lean val_xgsf
  {
    std::vector<uint8_t> canonical(96u, 0u);
    std::memcpy(canonical.data(), "XGSF", 4u);
    putU16Le(canonical, 6u, 46u);   // version
    putU16Le(canonical, 8u, 1u);    // catCount
    putU16Le(canonical, 10u, 1u);   // varCount
    putU16Le(canonical, 12u, 0u);   // rpcCount
    putU32Le(canonical, 16u, 32u);  // catsOff
    putU32Le(canonical, 20u, 44u);  // varsOff
    putU32Le(canonical, 28u, 64u);  // namesOff
    std::memcpy(canonical.data() + 64u, "Global\0Var0\0", 12u);

    dxca::xact::ParsedGlobalSettings gs{};
    if (!dxca::xact::parseGlobalSettings(canonical, gs)) {
      std::fprintf(stderr, "Canonical XGSF parse failed!\n");
      return false;
    }
    for (int i = 0; i < 60; ++i) {
      std::vector<uint8_t> mut = canonical;
      const uint32_t kind = rng.range(0u, 5u);
      switch (kind) {
        case 0u:
          mut[0] = 'Q';
          break;
        case 1u:
          putU16Le(mut, 6u, static_cast<uint16_t>(rng.range(0u, 90u)));
          break;
        case 2u:
          putU16Le(mut, 8u, static_cast<uint16_t>(rng.range(0u, 120u)));
          break;
        case 3u:
          putU16Le(mut, 10u, static_cast<uint16_t>(rng.range(0u, 400u)));
          break;
        case 4u:
          putU16Le(mut, 12u, static_cast<uint16_t>(rng.range(0u, 1500u)));
          break;
        default:
          mut.resize(rng.range(0u, 48u));
          break;
      }
      dxca::xact::ParsedGlobalSettings parsed{};
      const bool cppOk = dxca::xact::parseGlobalSettings(mut, parsed);
      const uint32_t magic = dxca::xact::readU32Le(mut, 0u);
      const uint32_t ver = dxca::xact::readU16Le(mut, 6u);
      const uint32_t cats = dxca::xact::readU16Le(mut, 8u);
      const uint32_t vars = dxca::xact::readU16Le(mut, 10u);
      const uint32_t rpcs = dxca::xact::readU16Le(mut, 12u);
      std::ostringstream q;
      q << "val_xgsf " << magic << ' ' << ver << ' ' << mut.size() << ' ' << cats << ' ' << vars
        << ' ' << rpcs;
      if (!expectEq("mut_xgsf_parser", cppOk ? "1" : "0", oracle.query(q.str()))) return false;
    }
  }

  // 4. Real DirectMusic SMF ("MThd") parser mutation checks against Lean val_smf
  {
    std::vector<uint8_t> canonical = {'M',   'T',   'h',   'd',   0x00u, 0x00u, 0x00u, 0x06u,
                                      0x00u, 0x00u, 0x00u, 0x01u, 0x01u, 0xE0u, 'M',   'T',
                                      'r',   'k',   0x00u, 0x00u, 0x00u, 0x08u, 0x00u, 0x90u,
                                      0x3Cu, 0x64u, 0x00u, 0xFFu, 0x2Fu, 0x00u};
    dxca::dmusic::DmusSegmentData seg{};
    if (!dxca::dmusic::parseSmfEvents(canonical, seg) || seg.midiEvents.empty()) {
      std::fprintf(stderr, "Canonical SMF parse failed!\n");
      return false;
    }
    for (int i = 0; i < 60; ++i) {
      std::vector<uint8_t> mut = canonical;
      const uint32_t kind = rng.range(0u, 5u);
      switch (kind) {
        case 0u:
          mut[0] = 'X';
          break;
        case 1u:
          putU32Be(mut, 4u, rng.range(0u, 48u));
          break;
        case 2u:
          putU16Be(mut, 8u, static_cast<uint16_t>(rng.range(0u, 4u)));
          break;
        case 3u:
          putU16Be(mut, 10u, static_cast<uint16_t>(rng.range(0u, 90u)));
          break;
        case 4u:
          putU16Be(mut, 12u, (i % 3 == 0) ? 0x8001u : static_cast<uint16_t>(rng.range(0u, 960u)));
          break;
        default:
          mut.resize(rng.range(0u, 20u));
          break;
      }
      dxca::dmusic::DmusSegmentData parsed{};
      const bool cppOk = dxca::dmusic::parseSmfEvents(mut, parsed);
      const uint32_t magic = dxca::dmusic::readU32Le(mut, 0u);
      const uint32_t hlen = dxca::dmusic::readU32Be(mut, 4u);
      const uint16_t fmt = dxca::dmusic::readU16Be(mut, 8u);
      const uint16_t trk = dxca::dmusic::readU16Be(mut, 10u);
      const uint16_t div = dxca::dmusic::readU16Be(mut, 12u);
      std::ostringstream q;
      q << "val_smf " << magic << ' ' << mut.size() << ' ' << hlen << ' ' << fmt << ' ' << trk
        << ' ' << div;
      if (!expectEq("mut_smf_parser", cppOk ? "1" : "0", oracle.query(q.str()))) return false;
    }
  }

  // 5. Real DXHR v1 ("DXHR") & v2 ("DXH2") file-loader mutation checks against Lean validators
  {
    struct TempFileGuard {
      std::string path;
      ~TempFileGuard() {
        if (!path.empty()) std::remove(path.c_str());
      }
      bool write(const std::vector<uint8_t>& bytes) const {
        std::FILE* fp = std::fopen(path.c_str(), "wb");
        if (!fp) return false;
        const size_t nw = bytes.empty() ? 0u : std::fwrite(bytes.data(), 1u, bytes.size(), fp);
        std::fclose(fp);
        return nw == bytes.size();
      }
    };
    TempFileGuard tmp{"/tmp/dxca_diff_hrir_" + std::to_string(::getpid()) + ".dxhr"};

    // DXHR v1 canonical blob: 20 + 24 * 5 * (2 + 2 * 32 * 4) = 30980 bytes
    constexpr uint32_t kV1Entries = dxca::protocol::kDxhrV1AzBins * dxca::protocol::kDxhrV1ElBins;
    constexpr size_t kV1Size = dxca::protocol::kDxhrV1HeaderBytes +
                               kV1Entries * (2u + 2u * dxca::protocol::kDxhrV1Taps * sizeof(float));
    std::vector<uint8_t> canonV1(kV1Size, 0u);
    putU32Le(canonV1, 0u, dxca::protocol::kDxhrMagic);
    putU32Le(canonV1, 4u, 48000u);
    putU32Le(canonV1, 8u, dxca::protocol::kDxhrV1AzBins);
    putU32Le(canonV1, 12u, dxca::protocol::kDxhrV1ElBins);
    putU32Le(canonV1, 16u, dxca::protocol::kDxhrV1Taps);
    if (!tmp.write(canonV1) || !dxca::runtime::loadHrirTableFromFile(tmp.path.c_str(), 48000u)) {
      std::fprintf(stderr, "Canonical DXHR v1 loadHrirTableFromFile failed!\n");
      return false;
    }
    for (int i = 0; i < 40; ++i) {
      std::vector<uint8_t> mut = canonV1;
      const uint32_t kind = rng.range(0u, 5u);
      switch (kind) {
        case 0u:
          mut[0] = 'B';
          break;
        case 1u:
          putU32Le(mut, 8u, rng.range(0u, 32u));
          break;
        case 2u:
          putU32Le(mut, 12u, rng.range(0u, 10u));
          break;
        case 3u:
          putU32Le(mut, 16u, rng.range(0u, 64u));
          break;
        case 4u:
          mut.resize(rng.range(0u, static_cast<uint32_t>(kV1Size - 1u)));
          break;
        default:
          putF32Le(mut, 22u, std::numeric_limits<float>::quiet_NaN());
          break;
      }
      if (!tmp.write(mut)) return false;
      const bool cppOk =
          (dxca::runtime::loadHrirTableFromFile(tmp.path.c_str(), 48000u) != nullptr);
      const uint32_t magic = (mut.size() >= 4u) ? dxca::xact::readU32Le(mut, 0u) : 0u;
      const uint32_t az = (mut.size() >= 12u) ? dxca::xact::readU32Le(mut, 8u) : 0u;
      const uint32_t el = (mut.size() >= 16u) ? dxca::xact::readU32Le(mut, 12u) : 0u;
      const uint32_t taps = (mut.size() >= 20u) ? dxca::xact::readU32Le(mut, 16u) : 0u;
      std::ostringstream q;
      q << "val_dxhr_v1 " << magic << ' ' << mut.size() << ' ' << az << ' ' << el << ' ' << taps;
      const std::string leanRes = oracle.query(q.str());
      if (leanRes == "0" && cppOk) {
        std::fprintf(stderr, "loadHrirTableFromFile(v1) bypassed Lean val_dxhr_v1 reject!\n");
        return false;
      }
      if (kind == 5u && cppOk) {
        std::fprintf(stderr, "loadHrirTableFromFile(v1) accepted NaN IR coefficient!\n");
        return false;
      }
    }

    // DXHR v2 ("DXH2") canonical blob: az=4, el=2, taps=32 -> 24 + 4*2 + 4*2*(8 + 8*32) = 2144 bytes
    constexpr uint32_t kAz = 4u, kEl = 2u, kTaps = 32u;
    constexpr size_t kV2Size = 24u + 4u * kEl + kAz * kEl * (8u + 8u * kTaps);
    std::vector<uint8_t> canonV2(kV2Size, 0u);
    putU32Le(canonV2, 0u, dxca::protocol::kDxhrV2Magic);
    putU16Le(canonV2, 4u, 2u);
    putU16Le(canonV2, 6u, 0u);
    putU32Le(canonV2, 8u, 48000u);
    putU32Le(canonV2, 12u, kAz);
    putU32Le(canonV2, 16u, kEl);
    putU32Le(canonV2, 20u, kTaps);
    if (!tmp.write(canonV2) || !dxca::runtime::loadHrirTableFromFile(tmp.path.c_str(), 48000u)) {
      std::fprintf(stderr, "Canonical DXHR v2 loadHrirTableFromFile failed!\n");
      return false;
    }
    for (int i = 0; i < 40; ++i) {
      std::vector<uint8_t> mut = canonV2;
      const uint32_t kind = rng.range(0u, 7u);
      switch (kind) {
        case 0u:
          mut[3] = '9';
          break;
        case 1u:
          putU16Le(mut, 4u, static_cast<uint16_t>(rng.range(0u, 4u)));
          break;
        case 2u:
          putU16Le(mut, 6u, static_cast<uint16_t>(rng.range(0u, 5u)));
          break;
        case 3u:
          putU32Le(mut, 8u, rng.range(1000u, 250000u));
          break;
        case 4u:
          putU32Le(mut, 12u, rng.range(0u, 80u));
          break;
        case 5u:
          putU32Le(mut, 20u, rng.range(0u, 140u));
          break;
        case 6u:
          mut.resize(rng.range(0u, static_cast<uint32_t>(kV2Size - 1u)));
          break;
        default:
          putF32Le(mut, 24u + 4u * kEl, std::numeric_limits<float>::infinity());
          break;
      }
      if (!tmp.write(mut)) return false;
      const bool cppOk =
          (dxca::runtime::loadHrirTableFromFile(tmp.path.c_str(), 48000u) != nullptr);
      const uint32_t magic = (mut.size() >= 4u) ? dxca::xact::readU32Le(mut, 0u) : 0u;
      const uint16_t ver = (mut.size() >= 6u) ? dxca::xact::readU16Le(mut, 4u) : 0u;
      const uint16_t flg = (mut.size() >= 8u) ? dxca::xact::readU16Le(mut, 6u) : 0u;
      const uint32_t sr = (mut.size() >= 12u) ? dxca::xact::readU32Le(mut, 8u) : 0u;
      const uint32_t az = (mut.size() >= 16u) ? dxca::xact::readU32Le(mut, 12u) : 0u;
      const uint32_t el = (mut.size() >= 20u) ? dxca::xact::readU32Le(mut, 16u) : 0u;
      const uint32_t taps = (mut.size() >= 24u) ? dxca::xact::readU32Le(mut, 20u) : 0u;
      std::ostringstream q;
      q << "val_dxhr_v2_spec " << magic << ' ' << ver << ' ' << flg << ' ' << mut.size() << ' '
        << sr << ' ' << az << ' ' << el << ' ' << taps;
      const std::string leanRes = oracle.query(q.str());
      if (leanRes == "0" && cppOk) {
        std::fprintf(stderr, "loadHrirTableFromFile(v2) bypassed Lean val_dxhr_v2_spec reject!\n");
        return false;
      }
      if (kind == 7u && cppOk) {
        std::fprintf(stderr, "loadHrirTableFromFile(v2) accepted Inf delay!\n");
        return false;
      }
    }
  }
  return true;
}

}  // namespace dxca::test::lean_diff
