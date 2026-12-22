// SPDX-License-Identifier: LGPL-2.1-or-later
// Lean differential suites: semantic lowering oracle and X3DAudio.
#include "lean_oracle_client.hpp"

namespace dxca::test::lean_diff {

bool checkSemanticLoweringOracle(LeanOracleClient& oracle, SplitMix64& rng) {
  namespace efx = dxca::generated::efx_schema;
  namespace sp = dxca::generated::spatial_ca;
  namespace ps = dxca::generated::peripheral_sem;

  // 1. EfxSchema & EaxLowering differential checks (randomized + extreme boundaries).
  const int32_t mbCases[] = {std::numeric_limits<int32_t>::min(),
                             -10000,
                             -9600,
                             -6000,
                             -2000,
                             -600,
                             -100,
                             0,
                             600,
                             2000,
                             10000,
                             std::numeric_limits<int32_t>::max()};
  for (int32_t mb : mbCases) {
    const uint32_t g = efx::mbToGainMilli(mb, 10000u);
    std::ostringstream q;
    q << "eax_mb_gain " << mb << " 10000";
    if (!expectEq("eax_mb_gain", std::to_string(g), oracle.query(q.str()))) return false;
    const uint32_t gm = efx::mbToGainMicro(mb, 10000000u);
    std::ostringstream qm;
    qm << "eax_mb_gain_micro " << mb << " 10000000";
    if (!expectEq("eax_mb_gain_micro", std::to_string(gm), oracle.query(qm.str()))) return false;
  }
  for (int i = 0; i < 40; ++i) {
    const int64_t d = static_cast<int64_t>(rng.range(0u, 2000u)) - 200;
    const int64_t df = static_cast<int64_t>(rng.range(0u, 2000u)) - 200;
    const int64_t g = static_cast<int64_t>(rng.range(0u, 2000u)) - 200;
    const int64_t dt = static_cast<int64_t>(rng.range(0u, 30000u)) - 500;
    const int64_t rd = static_cast<int64_t>(rng.range(0u, 500000u)) - 5000;
    const int64_t ld = static_cast<int64_t>(rng.range(0u, 200000u)) - 5000;
    const auto ir =
        efx::sanitizeReverbIr(d, df, g, 890, 1000, dt, 830, 50, rd, 1260, ld, 994, 0, i & 3u);
    std::ostringstream cpp, q;
    cpp << ir.densityMilli << ' ' << ir.diffusionMilli << ' ' << ir.gainMilli << ' '
        << ir.gainHfMilli << ' ' << ir.gainLfMilli << ' ' << ir.decayTimeMs << ' '
        << ir.decayHfRatioMilli << ' ' << ir.reflGainMilli << ' ' << ir.reflDelayUs << ' '
        << ir.lateGainMilli << ' ' << ir.lateDelayUs << ' ' << ir.airAbsMilli << ' '
        << ir.roomRolloffMilli << ' ' << ir.decayHfLimit;
    q << "efx_sanitize_reverb " << d << ' ' << df << ' ' << g << " 890 1000 " << dt << " 830 50 "
      << rd << " 1260 " << ld << " 994 0 " << (i & 3u);
    if (!expectEq("efx_sanitize_reverb", cpp.str(), oracle.query(q.str()))) return false;

    const auto ec = efx::sanitizeEchoIr(rd, ld, df, g, d - 1000, g);
    std::ostringstream ecCpp, ecQ;
    ecCpp << ec.delayUs << ' ' << ec.lrDelayUs << ' ' << ec.dampingMilli << ' ' << ec.feedbackMilli
          << ' ' << ec.spreadMilli << ' ' << ec.gainMilli;
    ecQ << "efx_sanitize_echo " << rd << ' ' << ld << ' ' << df << ' ' << g << ' ' << (d - 1000)
        << ' ' << g;
    if (!expectEq("efx_sanitize_echo", ecCpp.str(), oracle.query(ecQ.str()))) return false;

    const auto md = efx::sanitizeModIr((i & 1) != 0, i & 3u, d - 500, dt, df, g - 1000, rd, g);
    std::ostringstream mdCpp, mdQ;
    mdCpp << md.triangleWave << ' ' << md.phaseDeg << ' ' << md.rateMilliHz << ' ' << md.depthMilli
          << ' ' << md.feedbackMilli << ' ' << md.delayUs << ' ' << md.gainMilli;
    mdQ << "efx_sanitize_mod " << (i & 1) << ' ' << (i & 3u) << ' ' << (d - 500) << ' ' << dt << ' '
        << df << ' ' << (g - 1000) << ' ' << rd << ' ' << g;
    if (!expectEq("efx_sanitize_mod", mdCpp.str(), oracle.query(mdQ.str()))) return false;

    const int64_t rawThr = -static_cast<int64_t>(rng.range(0u, 8000u));
    const int64_t rawRat = static_cast<int64_t>(rng.range(0u, 4000u));
    const auto cp2 = efx::sanitizeCompressorIr(i & 3u, rd, ld, rawThr, rawRat, g);
    std::ostringstream cpCpp, cpQ;
    cpCpp << cp2.onOff << ' ' << cp2.attackUs << ' ' << cp2.releaseUs << ' ' << cp2.threshCentiDb
          << ' ' << cp2.ratioCenti << ' ' << cp2.makeupMilli;
    cpQ << "efx_sanitize_comp " << (i & 3u) << ' ' << rd << ' ' << ld << ' ' << rawThr << ' '
        << rawRat << ' ' << g;
    if (!expectEq("efx_sanitize_comp", cpCpp.str(), oracle.query(cpQ.str()))) return false;

    const int32_t lRoom = -static_cast<int32_t>(rng.range(0u, 11000u));
    const auto er = efx::lowerEaxReverbIr(lRoom, -400, 0, -1000, -200, -5, 5000, 850, 2000, 800,
                                          7000, 11000, 0, 0x20u, (i & 1) != 0, 900);
    std::ostringstream erCpp, erQ;
    erCpp << er.densityMilli << ' ' << er.diffusionMilli << ' ' << er.gainMilli << ' '
          << er.gainHfMilli << ' ' << er.gainLfMilli << ' ' << er.decayTimeMs << ' '
          << er.decayHfRatioMilli << ' ' << er.reflGainMilli << ' ' << er.reflDelayUs << ' '
          << er.lateGainMilli << ' ' << er.lateDelayUs << ' ' << er.airAbsMilli << ' '
          << er.roomRolloffMilli << ' ' << er.decayHfLimit;
    erQ << "eax_lower_reverb " << lRoom
        << " -400 0 -1000 -200 -5 5000 850 2000 800 7000 11000 0 32 " << (i & 1) << " 900";
    if (!expectEq("eax_lower_reverb", erCpp.str(), oracle.query(erQ.str()))) return false;

    const int64_t wdRaw = static_cast<int64_t>(rng.range(0u, 120000u));
    const auto xr2 = efx::lowerXa2ReverbIr(wdRaw, 80000, 10, 8, lRoom, -300, -500, 0, 10, 20, 2000,
                                           5000, (i & 1) != 0);
    std::ostringstream xrCpp, xrQ;
    xrCpp << xr2.reverb.densityMilli << ' ' << xr2.reverb.diffusionMilli << ' '
          << xr2.reverb.gainMilli << ' ' << xr2.reverb.gainHfMilli << ' ' << xr2.reverb.decayTimeMs
          << ' ' << xr2.reverb.decayHfRatioMilli << ' ' << xr2.reverb.reflGainMilli << ' '
          << xr2.reverb.reflDelayUs << ' ' << xr2.reverb.lateGainMilli << ' '
          << xr2.reverb.lateDelayUs << ' ' << xr2.hfRefHz << ' ' << xr2.wetGainMilli;
    xrQ << "xa2_reverb " << wdRaw << " 80000 10 8 " << lRoom << " -300 -500 0 10 20 2000 5000 "
        << (i & 1);
    if (!expectEq("xa2_reverb", xrCpp.str(), oracle.query(xrQ.str()))) return false;
  }

  // 2. SpatialAndCoreAudio differential checks (including UINT64_MAX / INT64_MIN overflow edges).
  for (uint32_t bits : {0u, 0x3F800000u, 0xBF800000u, 0x7F7FFFFFu, 0xFFFFFFFFu}) {
    if (!expectEq("sp_flip_z_bits", std::to_string(sp::flipZFloat32Bits(bits)),
                  oracle.query("sp_flip_z_bits " + std::to_string(bits)))) {
      return false;
    }
  }
  const uint64_t extremeDists[] = {0u,    500u,     1000u,
                                   5000u, 1000000u, std::numeric_limits<uint64_t>::max()};
  for (uint32_t m = 0u; m <= 6u; ++m) {
    for (uint64_t d : extremeDists) {
      const uint64_t r = (d == std::numeric_limits<uint64_t>::max())
                             ? std::numeric_limits<uint64_t>::max()
                             : 1000000u;
      const uint32_t g = sp::computeDistanceGainMicro(m, d, 1000u, 10000u, r);
      std::ostringstream q;
      q << "sp_dist_gain " << m << ' ' << d << " 1000 10000 " << r;
      if (!expectEq("sp_dist_gain", std::to_string(g), oracle.query(q.str()))) return false;
    }
  }
  const int64_t dopplerVels[] = {
      std::numeric_limits<int64_t>::min() + 1, -50000000, -5000000, 0, 5000000, 50000000,
      std::numeric_limits<int64_t>::max()};
  for (int64_t vl : dopplerVels) {
    const int64_t vs = (vl == std::numeric_limits<int64_t>::max()) ? -50000000 : -vl;
    const uint64_t p = sp::computeDopplerPitchNano(34330000, 1000000, vl, vs);
    std::ostringstream q;
    q << "sp_doppler 34330000 1000000 " << vl << ' ' << vs;
    if (!expectEq("sp_doppler", std::to_string(p), oracle.query(q.str()))) return false;
  }
  for (uint32_t ch : {1u, 2u, 4u, 6u, 7u, 8u}) {
    const auto w = sp::lookupDownmixWeights(ch);
    std::ostringstream cpp;
    cpp << w.frontNano << ' ' << w.centerNano << ' ' << w.lfeNano << ' ' << w.rearNano << ' '
        << w.sideNano << ' ' << w.backCenterNano;
    if (!expectEq("sp_downmix", cpp.str(), oracle.query("sp_downmix " + std::to_string(ch))))
      return false;
  }
  for (int i = 0; i < 30; ++i) {
    const uint32_t m = rng.range(0u, 1500u);
    const uint32_t p = rng.range(0u, 1500u);
    const uint32_t l = rng.range(0u, 1500u);
    const uint32_t r = rng.range(0u, 1500u);
    const auto gp =
        sp::computeWasapiGainPanMilli(m, p, l, r, (i & 1) != 0, (i & 2) != 0, (i & 4) != 0);
    std::ostringstream cpp, q;
    cpp << gp.gainMilli << ' ' << gp.panMilli;
    q << "sp_wasapi_gp " << m << ' ' << p << ' ' << l << ' ' << r << ' ' << ((i & 1) != 0 ? 1 : 0)
      << ' ' << ((i & 2) != 0 ? 1 : 0) << ' ' << ((i & 4) != 0 ? 1 : 0);
    if (!expectEq("sp_wasapi_gp", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (uint64_t l : {0ull, 200ull, 1000ull, 2500ull, 200000000ull}) {
    for (uint64_t r : {0ull, 800ull, 1000ull, 4000ull}) {
      const auto gp = sp::computeMatrixGainPanMilli(l, r, 4000u);
      std::ostringstream cpp, q;
      cpp << gp.gainMilli << ' ' << gp.panMilli;
      q << "sp_mat_gp " << l << ' ' << r << " 4000";
      if (!expectEq("sp_mat_gp", cpp.str(), oracle.query(q.str()))) return false;
    }
  }
  for (uint64_t tr : {0ull, 99999ull, 100000ull, 48000000ull, 96000000ull, 200000001ull}) {
    const uint32_t pr = sp::computeWasapiPitchRatioMicro(tr, 48000u);
    std::ostringstream q;
    q << "sp_wasapi_pitch " << tr << " 48000";
    if (!expectEq("sp_wasapi_pitch", std::to_string(pr), oracle.query(q.str()))) return false;
  }

  // 3. PeripheralSemantics differential checks (including INT32_MIN/MAX & UINT64_MAX overflow edges).
  const int32_t dlsEdges[] = {std::numeric_limits<int32_t>::min(), -12000, -1000, 0, 1200,
                              std::numeric_limits<int32_t>::max()};
  for (int32_t w : dlsEdges) {
    for (int32_t g : dlsEdges) {
      const int32_t v = ps::clampDlsSynthVolumeCenti(w, g);
      std::ostringstream q;
      q << "periph_dls_vol " << w << ' ' << g;
      if (!expectEq("periph_dls_vol", std::to_string(v), oracle.query(q.str()))) return false;
    }
  }
  const uint64_t mtEdges[] = {0u, 768u, 1000000u, 200000000000ull,
                              std::numeric_limits<uint64_t>::max()};
  for (uint64_t mt : mtEdges) {
    const uint64_t us = ps::dmusMusicTimeToMicros(mt, 120000u);
    std::ostringstream q;
    q << "periph_dmus_time " << mt << " 120000";
    if (!expectEq("periph_dmus_time", std::to_string(us), oracle.query(q.str()))) return false;
    const uint32_t back = ps::dmusMicrosToMusicTime(us, 120000u);
    std::ostringstream qb;
    qb << "periph_dmus_inv_time " << us << " 120000";
    if (!expectEq("periph_dmus_inv_time", std::to_string(back), oracle.query(qb.str())))
      return false;
  }
  for (int32_t base :
       {std::numeric_limits<int32_t>::min(), -10, 0, 10, std::numeric_limits<int32_t>::max()}) {
    for (int32_t delta :
         {std::numeric_limits<int32_t>::min(), -5, 5, std::numeric_limits<int32_t>::max()}) {
      const int32_t res = ps::applySapiXmlDelta(base, delta, -10, 10);
      std::ostringstream q;
      q << "periph_sapi_delta " << base << ' ' << delta << " -10 10";
      if (!expectEq("periph_sapi_delta", std::to_string(res), oracle.query(q.str()))) return false;
    }
  }
  for (int32_t mb : {-12000, -9600, -6000, -2000, -600, 0, 1000}) {
    const uint32_t vw = ps::dmusAttenMbToWinmmVol(mb);
    if (!expectEq("periph_dmus_atten", std::to_string(vw),
                  oracle.query("periph_dmus_atten " + std::to_string(mb)))) {
      return false;
    }
  }
  for (int32_t r : {-100, -10, 0, 5, 10, 100}) {
    if (!expectEq("periph_sapi_wpm", std::to_string(ps::sapiRateToSayWpm(r)),
                  oracle.query("periph_sapi_wpm " + std::to_string(r)))) {
      return false;
    }
  }
  const int64_t asioEdges[] = {std::numeric_limits<int64_t>::min() + 1,
                               -2000000000ll,
                               -1000000000ll,
                               -500000000ll,
                               0ll,
                               500000000ll,
                               1000000000ll,
                               2000000000ll,
                               std::numeric_limits<int64_t>::max()};
  for (int64_t s : asioEdges) {
    if (!expectEq("periph_asio_sample", std::to_string(ps::asioScaleSampleNanoToInt32(s)),
                  oracle.query("periph_asio_sample " + std::to_string(s)))) {
      return false;
    }
  }

  // 4. Complete EAX 1.0-5.0 & I3DL2 differential checks against Lean oracle.
  for (uint32_t env = 0u; env <= 32u; ++env) {
    const auto p = efx::lookupEaxEnvPreset(env);
    std::ostringstream cpp;
    cpp << p.roomMb << ' ' << p.roomHfMb << ' ' << p.envSizeMilli << ' ' << p.diffusionMilli << ' '
        << p.decayTimeMs << ' ' << p.decayHfRatioMilli << ' ' << p.reflMb << ' ' << p.reflDelayUs
        << ' ' << p.reverbMb << ' ' << p.reverbDelayUs << ' ' << p.airAbsMb << ' '
        << p.densityMilli;
    if (!expectEq("eax_env_preset", cpp.str(),
                  oracle.query("eax_env_preset " + std::to_string(env)))) {
      return false;
    }
  }
  for (int64_t mix : {-2000ll, -1000ll, -1ll, 0ll, 250ll, 500ll, 1000ll, 2500ll}) {
    if (!expectEq("eax10_buf_mix", std::to_string(efx::lowerEax10BufferMixMilli(mix)),
                  oracle.query("eax10_buf_mix " + std::to_string(mix)))) {
      return false;
    }
  }
  for (int i = 0; i < 40; ++i) {
    const int32_t ld =
        (i == 0) ? 0 : (i == 1 ? -10000 : static_cast<int32_t>(rng.range(0u, 14000u)) - 12000);
    const int32_t ldh = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int32_t lr = (i == 2) ? -10000 : static_cast<int32_t>(rng.range(0u, 14000u)) - 12000;
    const int32_t lrh = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int32_t lob = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int32_t loc = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int32_t lex = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int64_t odr = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
    const int64_t orr = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
    const int32_t ovh = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int64_t aa = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
    const int64_t rr = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
    const auto r =
        efx::lowerEaxSourceParams(ld, ldh, lr, lrh, lob, loc, lex, odr, orr, ovh, aa, rr);
    std::ostringstream cpp, q;
    cpp << r.directGainMicro << ' ' << r.roomSendGainMilli << ' ' << r.directHfGainMilli << ' '
        << r.roomHfGainMilli << ' ' << r.coneOuterGainHfMilli << ' ' << r.airAbsMilli << ' '
        << r.roomRolloffMilli;
    q << "eax_source_lower " << ld << ' ' << ldh << ' ' << lr << ' ' << lrh << ' ' << lob << ' '
      << loc << ' ' << lex << ' ' << odr << ' ' << orr << ' ' << ovh << ' ' << aa << ' ' << rr;
    if (!expectEq("eax_source_lower", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int64_t v : {0ll, 3ll, 4ll, 5ll, 6ll}) {
    for (int64_t ms : {-1ll, 0ll, 1ll, 2ll, 3ll, 4ll, 8ll}) {
      const auto s = efx::sanitizeEax45Session(v, ms, ms * 300ll);
      std::ostringstream cpp, q;
      cpp << (s.valid ? 1 : 0) << ' ' << s.version << ' ' << s.maxActiveSends << ' '
          << s.macroFxMilli;
      q << "eax45_session " << v << ' ' << ms << ' ' << (ms * 300ll);
      if (!expectEq("eax45_session", cpp.str(), oracle.query(q.str()))) return false;
    }
  }
  for (int32_t lv : {-12000, -10000, -3000, -600, 0, 500}) {
    for (int32_t lo : {-12000, -10000, -1200, 0, 200}) {
      std::ostringstream q;
      q << "eax45_slot_gain " << lv << ' ' << lo;
      if (!expectEq("eax45_slot_gain", std::to_string(efx::computeEax45SlotGainMilli(lv, lo)),
                    oracle.query(q.str()))) {
        return false;
      }
      for (int32_t le : {-10000, -600, 0}) {
        std::ostringstream qs;
        qs << "eax45_send_gain " << lv << ' ' << lo << ' ' << le;
        if (!expectEq("eax45_send_gain", std::to_string(efx::computeEax45SendGainMilli(lv, lo, le)),
                      oracle.query(qs.str()))) {
          return false;
        }
      }
    }
  }
  for (int i = 0; i < 20; ++i) {
    const int32_t lg = static_cast<int32_t>(rng.range(0u, 5000u)) - 2500;
    const int64_t lc = static_cast<int64_t>(rng.range(0u, 1000u));
    const int32_t m1g = static_cast<int32_t>(rng.range(0u, 5000u)) - 2500;
    const int64_t m1c = static_cast<int64_t>(rng.range(0u, 4000u));
    const int64_t m1w = static_cast<int64_t>(rng.range(0u, 1500u));
    const int32_t m2g = static_cast<int32_t>(rng.range(0u, 5000u)) - 2500;
    const int64_t m2c = static_cast<int64_t>(rng.range(0u, 10000u));
    const int64_t m2w = static_cast<int64_t>(rng.range(0u, 1500u));
    const int32_t hg = static_cast<int32_t>(rng.range(0u, 5000u)) - 2500;
    const int64_t hc = static_cast<int64_t>(rng.range(0u, 20000u));
    const auto r = efx::lowerEaxEqualizerIr(lg, lc, m1g, m1c, m1w, m2g, m2c, m2w, hg, hc);
    std::ostringstream cpp, q;
    cpp << r.lowGainMilli << ' ' << r.lowCutHz << ' ' << r.mid1GainMilli << ' ' << r.mid1CenterHz
        << ' ' << r.mid1WidthMilli << ' ' << r.mid2GainMilli << ' ' << r.mid2CenterHz << ' '
        << r.mid2WidthMilli << ' ' << r.highGainMilli << ' ' << r.highCutHz;
    q << "eax_lower_eq " << lg << ' ' << lc << ' ' << m1g << ' ' << m1c << ' ' << m1w << ' ' << m2g
      << ' ' << m2c << ' ' << m2w << ' ' << hg << ' ' << hc;
    if (!expectEq("eax_lower_eq", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int32_t res : {-500, 200, 600, 1999, 2000, 3500, 4000, 5999, 6000, 9000}) {
    for (int32_t pk : {-10000, -9000, -1200, 0, 1000, 2000, 3010, 6000}) {
      const auto w = efx::lowerEaxAutoWahIr(60000, 60000, res, pk);
      std::ostringstream cpp, q;
      cpp << w.attackUs << ' ' << w.releaseUs << ' ' << w.resonanceCenti << ' ' << w.peakGainMicro;
      q << "eax_lower_autowah 60000 60000 " << res << ' ' << pk;
      if (!expectEq("eax_lower_autowah", cpp.str(), oracle.query(q.str()))) return false;
    }
  }
  for (uint32_t wv = 0u; wv <= 4u; ++wv) {
    const auto rm = efx::lowerEaxRingModIr(440000ll * static_cast<int64_t>(wv + 1u), 800ll, wv);
    std::ostringstream cpp, q;
    cpp << rm.freqMilliHz << ' ' << rm.hpCutHz << ' ' << rm.waveform << ' ' << rm.unipolarAm;
    q << "eax_lower_ringmod " << (440000ll * static_cast<int64_t>(wv + 1u)) << " 800 " << wv;
    if (!expectEq("eax_lower_ringmod", cpp.str(), oracle.query(q.str()))) return false;

    const auto fs = efx::lowerEaxFreqShifterIr(100000ll * static_cast<int64_t>(wv), wv, 4u - wv);
    std::ostringstream cppF, qF;
    cppF << fs.freqMilliHz << ' ' << fs.packedDirs;
    qF << "eax_lower_fshift " << (100000ll * static_cast<int64_t>(wv)) << ' ' << wv << ' '
       << (4u - wv);
    if (!expectEq("eax_lower_fshift", cppF.str(), oracle.query(qF.str()))) return false;
  }

  // 5. EAX environment-size scaling, EAX 3.0 extended reverb, HF LPF filters, slot lock, 3D factors, 5.0 speakers.
  for (int i = 0; i < 32; ++i) {
    const int64_t oldSz = (i == 0) ? 7500ll : static_cast<int64_t>(rng.range(500u, 110000u));
    const int64_t newSz = (i == 0) ? 7500ll : static_cast<int64_t>(rng.range(500u, 110000u));
    const int64_t dm = static_cast<int64_t>(rng.range(50u, 25000u));
    const int64_t rd = static_cast<int64_t>(rng.range(0u, 350000u));
    const int64_t vd = static_cast<int64_t>(rng.range(0u, 120000u));
    const int32_t rm = static_cast<int32_t>(rng.range(0u, 12000u)) - 10500;
    const int32_t vm = static_cast<int32_t>(rng.range(0u, 13000u)) - 10500;
    const uint32_t fl = rng.range(0u, 63u);
    const auto sc = efx::scaleEaxReverbByEnvSize(oldSz, newSz, dm, rd, vd, rm, vm, fl);
    std::ostringstream cpp, q;
    cpp << sc.decayTimeMs << ' ' << sc.reflDelayUs << ' ' << sc.reverbDelayUs << ' ' << sc.reflMb
        << ' ' << sc.reverbMb;
    q << "eax_env_scale " << oldSz << ' ' << newSz << ' ' << dm << ' ' << rd << ' ' << vd << ' '
      << rm << ' ' << vm << ' ' << fl;
    if (!expectEq("eax_env_scale", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 24; ++i) {
    const int32_t lr = (i == 0) ? -10000 : static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int32_t lrh = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int32_t lrl = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int32_t lrf = static_cast<int32_t>(rng.range(0u, 12000u)) - 10500;
    const int32_t lrv = static_cast<int32_t>(rng.range(0u, 13000u)) - 10500;
    const int32_t aa = static_cast<int32_t>(rng.range(0u, 200u)) - 150;
    const int64_t es = static_cast<int64_t>(rng.range(500u, 110000u));
    const int64_t df = static_cast<int64_t>(rng.range(0u, 1200u));
    const int64_t dt = static_cast<int64_t>(rng.range(50u, 25000u));
    const int64_t dhf = static_cast<int64_t>(rng.range(50u, 2500u));
    const int64_t dlf = static_cast<int64_t>(rng.range(50u, 2500u));
    const int64_t rd = static_cast<int64_t>(rng.range(0u, 320000u));
    const int64_t ld = static_cast<int64_t>(rng.range(0u, 120000u));
    const int64_t ed = static_cast<int64_t>(rng.range(0u, 1200u));
    const int64_t md = static_cast<int64_t>(rng.range(0u, 1200u));
    const int64_t rr = static_cast<int64_t>(rng.range(0u, 12000u));
    const uint32_t fl = rng.range(0u, 63u);
    const auto r = efx::lowerEax30ReverbIr(lr, lrh, lrl, lrf, lrv, aa, es, df, dt, dhf, dlf, rd, ld,
                                           ed, md, rr, fl);
    std::ostringstream cpp, q;
    cpp << r.densityMilli << ' ' << r.diffusionMilli << ' ' << r.gainMilli << ' ' << r.gainHfMilli
        << ' ' << r.gainLfMilli << ' ' << r.decayTimeMs << ' ' << r.decayHfRatioMilli << ' '
        << r.reflGainMilli << ' ' << r.reflDelayUs << ' ' << r.lateGainMilli << ' ' << r.lateDelayUs
        << ' ' << r.airAbsMilli << ' ' << r.roomRolloffMilli << ' ' << r.decayHfLimit;
    q << "eax30_lower_reverb " << lr << ' ' << lrh << ' ' << lrl << ' ' << lrf << ' ' << lrv << ' '
      << aa << ' ' << es << ' ' << df << ' ' << dt << ' ' << dhf << ' ' << dlf << ' ' << rd << ' '
      << ld << ' ' << ed << ' ' << md << ' ' << rr << ' ' << fl;
    if (!expectEq("eax30_lower_reverb", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 32; ++i) {
    const int32_t dhf = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int32_t rhf = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int32_t lob = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int64_t obl = static_cast<int64_t>(rng.range(0u, 1200u)) - 100;
    const int32_t loc = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int64_t ocl = static_cast<int64_t>(rng.range(0u, 1200u)) - 100;
    const int32_t lex = static_cast<int32_t>(rng.range(0u, 11000u)) - 10500;
    const int64_t exl = static_cast<int64_t>(rng.range(0u, 1200u)) - 100;
    const auto f = efx::computeEaxSourceFilterParams(dhf, rhf, lob, obl, loc, ocl, lex, exl);
    std::ostringstream cpp, q;
    cpp << f.directLpGainHfMilli << ' ' << f.roomLpGainHfMilli;
    q << "eax_src_filter " << dhf << ' ' << rhf << ' ' << lob << ' ' << obl << ' ' << loc << ' '
      << ocl << ' ' << lex << ' ' << exl;
    if (!expectEq("eax_src_filter", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (uint32_t lk = 0u; lk <= 1u; ++lk) {
    for (uint32_t isL = 0u; isL <= 1u; ++isL) {
      const bool ok = efx::eax45SlotWriteAllowed(lk != 0u, isL != 0u);
      std::ostringstream q;
      q << "eax45_slot_lock " << lk << ' ' << isL;
      if (!expectEq("eax45_slot_lock", ok ? "1" : "0", oracle.query(q.str()))) return false;
    }
  }
  for (uint32_t ver : {0u, 2u, 3u, 4u}) {
    for (int i = 0; i < 8; ++i) {
      const int64_t lr = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
      const int64_t sr = (i == 0) ? 0ll : static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
      const int64_t ld = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
      const int64_t sd = (i == 1) ? 0ll : static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
      const auto f = efx::computeEaxSource3dFactors(lr, sr, ld, sd, ver);
      std::ostringstream cpp, q;
      cpp << f.effectiveRolloffMilli << ' ' << f.effectiveDopplerMilli;
      q << "eax_src_3d_factors " << lr << ' ' << sr << ' ' << ld << ' ' << sd << ' ' << ver;
      if (!expectEq("eax_src_3d_factors", cpp.str(), oracle.query(q.str()))) return false;
    }
  }
  for (int i = 0; i < 24; ++i) {
    int32_t sp[8]{};
    for (int k = 0; k < 8; ++k) {
      sp[k] =
          (i == 0) ? -10000 : ((i == 1) ? 0 : static_cast<int32_t>(rng.range(0u, 11000u)) - 10500);
    }
    const auto m = efx::computeEax50SpeakerGainPanMilli(sp[0], sp[1], sp[2], sp[3], sp[4], sp[5],
                                                        sp[6], sp[7]);
    std::ostringstream cpp, q;
    cpp << m.gainMilli << ' ' << m.panMilli;
    q << "eax50_speaker_mix";
    for (int k = 0; k < 8; ++k)
      q << ' ' << sp[k];
    if (!expectEq("eax50_speaker_mix", cpp.str(), oracle.query(q.str()))) return false;
  }

  // 6. Control-ring packet framing, EFX ID bounds & atomic batch drain cutoff vs Lean WireValidate.
  for (uint32_t op = 0u; op <= 25u; ++op) {
    for (uint32_t pb : {0u, 8u, 16u, 24u, 56u, 64u, 72u, 128u, 256u, 264u}) {
      for (uint32_t vid : {0u, 1u, 255u, 256u}) {
        const bool ok = dxca::protocol::validateControlPacketPayload(op, pb, vid);
        std::ostringstream q;
        q << "val_ctrl_pkt " << op << ' ' << pb << ' ' << vid;
        if (!expectEq("val_ctrl_pkt", ok ? "1" : "0", oracle.query(q.str()))) return false;
      }
    }
  }
  for (uint32_t op : {15u, 16u, 17u, 18u, 19u}) {
    for (uint32_t i1 : {0u, 1u, 18u, 19u, 63u, 64u}) {
      for (uint32_t i2 : {0u, 1u, 63u, 64u}) {
        const bool ok = dxca::protocol::validateEfxCommandIds(op, i1, i2);
        std::ostringstream q;
        q << "val_efx_ids " << op << ' ' << i1 << ' ' << i2;
        if (!expectEq("val_efx_ids", ok ? "1" : "0", oracle.query(q.str()))) return false;
      }
    }
  }
  for (int i = 0; i < 24; ++i) {
    const uint32_t df = (i % 5 == 0) ? 64u : rng.range(0u, 63u);
    uint32_t ss[4]{};
    uint32_t ff[4]{};
    for (int k = 0; k < 4; ++k) {
      ss[k] = (i % 7 == k) ? 19u : rng.range(0u, 18u);
      ff[k] = (i % 9 == k) ? 64u : rng.range(0u, 63u);
    }
    const bool ok = dxca::protocol::validateVoiceEfxSlots(df, ss, ff);
    std::ostringstream q;
    q << "val_voice_efx_slots " << df << ' ' << ss[0] << ' ' << ss[1] << ' ' << ss[2] << ' '
      << ss[3] << ' ' << ff[0] << ' ' << ff[1] << ' ' << ff[2] << ' ' << ff[3];
    if (!expectEq("val_voice_efx_slots", ok ? "1" : "0", oracle.query(q.str()))) return false;
  }
  for (uint32_t cap : {64u, 4096u}) {
    for (uint32_t depth : {0u, 1u, 2u}) {
      for (uint32_t pending : {0u, 1u, 10u, cap / 2u - 1u, cap / 2u, cap - 1u}) {
        const uint32_t ls = (pending >= 3u) ? (pending - 3u) : 0u;
        const uint32_t got = dxca::protocol::planBatchSafeDrainCount(pending, ls, depth, cap);
        std::ostringstream q;
        q << "plan_batch_drain " << pending << ' ' << ls << ' ' << depth << ' ' << cap;
        if (!expectEq("plan_batch_drain", std::to_string(got), oracle.query(q.str()))) return false;
      }
    }
  }
  return true;
}

bool checkX3dAudio(LeanOracleClient& oracle, SplitMix64& rng) {
  namespace sp = dxca::generated::spatial_ca;
  namespace xa2 = dxca::xaudio2;

  // 1. Default X3DAudio distance curves (Volume, LFE, LPFDirect, LPFReverb, Reverb).
  for (uint64_t nd :
       {0ull, 1ull, 250ull, 500ull, 999ull, 1000ull, 1001ull, 2000ull, 10000ull, 1000000ull}) {
    std::ostringstream cpp, q;
    cpp << sp::x3dDefaultVolumeGainMilli(nd) << ' ' << sp::x3dDefaultLfeGainMilli(nd) << ' '
        << sp::x3dDefaultLpfDirectMilli(nd) << ' ' << sp::x3dDefaultLpfReverbMilli(nd) << ' '
        << sp::x3dDefaultReverbGainMilli(nd);
    q << "x3d_defaults " << nd;
    if (!expectEq("x3d_defaults", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 24; ++i) {
    const uint64_t nd = rng.range(0u, 50000u);
    std::ostringstream cpp, q;
    cpp << sp::x3dDefaultVolumeGainMilli(nd) << ' ' << sp::x3dDefaultLfeGainMilli(nd) << ' '
        << sp::x3dDefaultLpfDirectMilli(nd) << ' ' << sp::x3dDefaultLpfReverbMilli(nd) << ' '
        << sp::x3dDefaultReverbGainMilli(nd);
    q << "x3d_defaults " << nd;
    if (!expectEq("x3d_defaults_rnd", cpp.str(), oracle.query(q.str()))) return false;
  }

  // 2. Custom distance curve segment interpolation + live evalCurve parity.
  for (int i = 0; i < 40; ++i) {
    const uint64_t d0 = (i == 0) ? 500ull : rng.range(0u, 2000u);
    const uint64_t d1 = (i == 0) ? 500ull : ((i == 1) ? 200ull : rng.range(0u, 3000u));
    const uint64_t v0 = rng.range(0u, 2500u);
    const uint64_t v1 = rng.range(0u, 2500u);
    const uint64_t nd = rng.range(0u, 3500u);
    const uint64_t mv = (i % 2 == 0) ? 2000ull : 1000ull;
    const uint32_t got = sp::x3dLerpCurveSegmentMilli(d0, v0, d1, v1, nd, mv);
    std::ostringstream q;
    q << "x3d_lerp_seg " << d0 << ' ' << v0 << ' ' << d1 << ' ' << v1 << ' ' << nd << ' ' << mv;
    if (!expectEq("x3d_lerp_seg", std::to_string(got), oracle.query(q.str()))) return false;
  }
  {
    const xa2::X3dDistancePoint pts[2] = {{0.2f, 1.0f}, {0.8f, 0.25f}};
    const float live = xa2::evalCurve(pts, 2u, 0.5f, 0.0f, 2000u);
    const uint32_t expected =
        static_cast<uint32_t>(std::stoul(oracle.query("x3d_lerp_seg 200 1000 800 250 500 2000")));
    if (std::llround(static_cast<double>(live) * 1000.0) != static_cast<long long>(expected)) {
      std::fprintf(stderr, "x3d_evalCurve live mismatch: got=%f expectedMilli=%u\n", live,
                   expected);
      return false;
    }
  }

  // 3. Cone LPF combination & multiplicative gain combination.
  for (uint64_t c : {0ull, 100ull, 500ull, 900ull, 1000ull, 2000ull}) {
    std::ostringstream q;
    q << "x3d_cone_lpf " << c;
    if (!expectEq("x3d_cone_lpf", std::to_string(sp::x3dCombineConeLpfMilli(c)),
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (int i = 0; i < 24; ++i) {
    const uint64_t b = rng.range(0u, 2500u);
    const uint64_t f = rng.range(0u, 2500u);
    const uint64_t m = (i % 2 == 0) ? 2000ull : 1000ull;
    std::ostringstream q;
    q << "x3d_combine_gain " << b << ' ' << f << ' ' << m;
    if (!expectEq("x3d_combine_gain", std::to_string(sp::x3dCombineGainMilli(b, f, m)),
                  oracle.query(q.str()))) {
      return false;
    }
  }

  // 4. Cone evaluator.
  for (int i = 0; i < 32; ++i) {
    const uint64_t a = rng.range(0u, 6500u);
    const uint64_t inA = (i == 0) ? 0ull : rng.range(0u, 3200u);
    const uint64_t outA = (i == 0) ? 0ull : rng.range(0u, 6500u);
    const uint64_t iv = rng.range(0u, 2200u);
    const uint64_t ov = rng.range(0u, 2200u);
    const uint64_t mv = (i % 2 == 0) ? 2000ull : 1000ull;
    std::ostringstream q;
    q << "x3d_eval_cone " << a << ' ' << inA << ' ' << outA << ' ' << iv << ' ' << ov << ' ' << mv;
    if (!expectEq("x3d_eval_cone", std::to_string(sp::x3dEvalConeMilli(a, inA, outA, iv, ov, mv)),
                  oracle.query(q.str()))) {
      return false;
    }
  }

  // 5. Doppler factor & ITD relative delay.
  for (int i = 0; i < 32; ++i) {
    const int64_t c =
        (i == 0) ? 0ll : ((i == 1) ? -343500ll : static_cast<int64_t>(rng.range(1000u, 1000000u)));
    const int64_t ds = (i == 2) ? 0ll : static_cast<int64_t>(rng.range(0u, 5000u)) - 500;
    const int64_t vl = static_cast<int64_t>(rng.range(0u, 400000u)) - 200000;
    const int64_t ve = static_cast<int64_t>(rng.range(0u, 400000u)) - 200000;
    std::ostringstream q;
    q << "x3d_doppler " << c << ' ' << ds << ' ' << vl << ' ' << ve;
    if (!expectEq("x3d_doppler", std::to_string(sp::x3dComputeDopplerMilli(c, ds, vl, ve)),
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (int64_t pan : {-1500ll, -1000ll, -333ll, 0ll, 333ll, 1000ll, 1500ll}) {
    for (uint32_t isL = 0u; isL <= 1u; ++isL) {
      for (uint32_t isR = 0u; isR <= 1u; ++isR) {
        std::ostringstream q;
        q << "x3d_delay " << pan << ' ' << isL << ' ' << isR;
        if (!expectEq("x3d_delay",
                      std::to_string(sp::x3dComputeRelativeDelayMicro(pan, isL != 0u, isR != 0u)),
                      oracle.query(q.str()))) {
          return false;
        }
      }
    }
  }

  // 6. Speaker role decoder across all standard Windows speaker masks.
  for (uint32_t mask :
       {0x0u, 0x4u, 0x3u, 0xBu, 0x33u, 0x3Bu, 0x37u, 0x3Fu, 0x13Fu, 0x60Fu, 0x63Fu}) {
    for (uint32_t dstCh : {1u, 2u, 3u, 5u, 6u, 8u}) {
      for (uint32_t slot = 0u; slot < dstCh; ++slot) {
        std::ostringstream q;
        q << "x3d_role " << mask << ' ' << slot << ' ' << dstCh;
        if (!expectEq("x3d_role", std::to_string(sp::x3dSpeakerRoleForSlot(mask, slot, dstCh)),
                      oracle.query(q.str()))) {
          return false;
        }
      }
    }
  }

  // 7. InnerRadius spread, dedicated LFE azimuth, and multichannel channelRadius weight.
  for (int i = 0; i < 24; ++i) {
    const uint64_t d = (i == 0) ? 0ull : rng.range(0u, 10000u);
    const uint64_t ir = (i == 1) ? 0ull : rng.range(0u, 10000u);
    const uint64_t ia = rng.range(0u, 6500u);
    std::ostringstream q;
    q << "x3d_inner_spread " << d << ' ' << ir << ' ' << ia;
    if (!expectEq("x3d_inner_spread", std::to_string(sp::x3dComputeInnerSpreadMilli(d, ir, ia)),
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (uint64_t az : {0ull, 1571ull, 3142ull, 6279ull, 6280ull, 6283ull, 9000ull}) {
    std::ostringstream q;
    q << "x3d_lfe_az " << az;
    if (!expectEq("x3d_lfe_az", sp::x3dIsDedicatedLfeAzimuth(az) ? "1" : "0",
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (int i = 0; i < 20; ++i) {
    const uint64_t d = (i == 0) ? 0ull : rng.range(0u, 10000u);
    const uint64_t r = (i == 1) ? 0ull : rng.range(0u, 5000u);
    std::ostringstream q;
    q << "x3d_ch_rad_w " << d << ' ' << r;
    if (!expectEq("x3d_ch_rad_w", std::to_string(sp::x3dComputeChannelRadiusWeightMilli(d, r)),
                  oracle.query(q.str()))) {
      return false;
    }
  }

  // 8. Speaker-slot gain matrix synthesis (ZeroCenter, RedirectToLfe, explicit LFE, surround).
  for (uint32_t role = 0u; role <= 10u; ++role) {
    for (int i = 0; i < 8; ++i) {
      const uint32_t fl = ((i & 1) ? 0x10000u : 0u) | ((i & 2) ? 0x20000u : 0u);
      const bool hLfe = (i & 4) != 0;
      const bool hSur = (i % 2) == 0;
      const uint64_t dg = rng.range(0u, 2200u);
      const uint64_t lb = rng.range(0u, 2200u);
      const uint64_t rb = rng.range(0u, 2200u);
      const uint64_t lfe = rng.range(0u, 2200u);
      const int64_t pan = static_cast<int64_t>(rng.range(0u, 2400u)) - 1200;
      const int64_t fdot = static_cast<int64_t>(rng.range(0u, 2400u)) - 1200;
      const uint32_t got =
          sp::x3dComputeSpeakerSlotGainMilli(role, fl, hLfe, hSur, dg, lb, rb, lfe, pan, fdot);
      std::ostringstream q;
      q << "x3d_slot_gain " << role << ' ' << fl << ' ' << (hLfe ? 1 : 0) << ' ' << (hSur ? 1 : 0)
        << ' ' << dg << ' ' << lb << ' ' << rb << ' ' << lfe << ' ' << pan << ' ' << fdot;
      if (!expectEq("x3d_slot_gain", std::to_string(got), oracle.query(q.str()))) return false;
    }
  }

  // 9. Handle init validation & 0-channel / conditional output write guards + live x3dAudioInit check.
  for (uint32_t mask : {0u, 0x3u, 0x3Fu, 0x63Fu}) {
    for (int64_t spd : {-343500ll, 0ll, 1ll, 343500ll}) {
      const uint32_t got = sp::x3dResolveInitMask(mask, spd);
      std::ostringstream q;
      q << "x3d_init_mask " << mask << ' ' << spd;
      if (!expectEq("x3d_init_mask", std::to_string(got), oracle.query(q.str()))) return false;

      xa2::X3dHandleState st{};
      const bool ok = xa2::x3dAudioInit(mask, static_cast<float>(spd) * 0.001f, st);
      if (ok != (got != 0u) || (ok && st.speakerChannelMask != got)) {
        std::fprintf(stderr, "x3d_init live mismatch: mask=%u spd=%lld ok=%d got=%u st=%u\n", mask,
                     static_cast<long long>(spd), ok ? 1 : 0, got, st.speakerChannelMask);
        return false;
      }
    }
  }
  for (uint32_t fl : {0u, 0x1u, 0x2u, 0x40u, 0x43u}) {
    for (uint32_t sc : {0u, 1u, 6u}) {
      for (uint32_t dc : {0u, 2u, 6u}) {
        for (uint32_t hc : {0u, 1u}) {
          std::ostringstream cpp, q;
          cpp << (sp::x3dShouldWriteMatrix(fl, sc, dc) ? "1" : "0") << ' '
              << (sp::x3dShouldWriteDelay(fl, dc) ? "1" : "0") << ' '
              << (sp::x3dShouldWriteEmitterAngle(fl, hc != 0u) ? "1" : "0");
          q << "x3d_write_guards " << fl << ' ' << sc << ' ' << dc << ' ' << hc;
          if (!expectEq("x3d_write_guards", cpp.str(), oracle.query(q.str()))) return false;
        }
      }
    }
  }

  // 10. Remaining X3DAudio glue helpers (surround mask, ITD L/R roles, dedicated LFE slot,
  //     flagged scalar outputs, curve segment matching, speed sanitization, init/calc pointer guards).
  for (int i = 0; i < 64; ++i) {
    const uint32_t mask =
        (i < 8) ? std::array<uint32_t, 8>{0u, 0x3u, 0xBu, 0x33u, 0x3Fu, 0x13Fu, 0x60Fu, 0x63Fu}[i]
                : rng.range(0u, 0x7FFu);
    const uint32_t role = static_cast<uint32_t>(i % 12);
    const uint64_t lfeM = (i == 0) ? 0ull : rng.range(0u, 2500u);
    const uint32_t fl = rng.range(0u, 0x7Fu);
    const uint32_t kind = static_cast<uint32_t>(i % 5);
    const uint64_t nd = rng.range(0u, 2500u);
    const int64_t spd =
        (i % 4 == 0) ? 0ll
                     : ((i % 4 == 1) ? -343500ll : static_cast<int64_t>(rng.range(1u, 500000u)));
    const uint32_t ptrBits = static_cast<uint32_t>(i % 16);
    std::ostringstream cpp, q;
    cpp << (sp::x3dHasSurroundSpeakers(mask) ? "1" : "0") << ' '
        << (sp::x3dRoleIsLeft(role) ? "1" : "0") << ' ' << (sp::x3dRoleIsRight(role) ? "1" : "0")
        << ' ' << sp::x3dComputeDedicatedLfeSlotGainMilli(role, lfeM) << ' '
        << (sp::x3dShouldWriteFlaggedOutput(fl, kind) ? "1" : "0") << ' '
        << (sp::x3dCurveSegmentMatches(nd, lfeM) ? "1" : "0") << ' '
        << sp::x3dSanitizeSpeedOfSoundMm(spd) << ' '
        << sp::x3dValidateInitArgs((ptrBits & 1u) != 0u, mask, spd) << ' '
        << (sp::x3dValidateCalcArgs((ptrBits & 1u) != 0u, (ptrBits & 2u) != 0u,
                                    (ptrBits & 4u) != 0u, (ptrBits & 8u) != 0u)
                ? "1"
                : "0");
    q << "x3d_glue " << mask << ' ' << role << ' ' << lfeM << ' ' << fl << ' ' << kind << ' ' << nd
      << ' ' << spd << ' ' << ptrBits;
    if (!expectEq("x3d_glue", cpp.str(), oracle.query(q.str()))) return false;
  }

  // 11. DirectSound Phase D1: circular lock overlap, one-shot safe notify, capture cursors, pan combine.
  for (int i = 0; i < 40; ++i) {
    const uint32_t buf = (i == 0) ? 0u : (6u * (10u + rng.range(0u, 400u)));
    const uint32_t oa = rng.range(0u, buf + 16u);
    const uint32_t la = rng.range(0u, buf + 16u);
    const uint32_t ob = rng.range(0u, buf + 16u);
    const uint32_t lb = rng.range(0u, buf + 16u);
    std::ostringstream q;
    q << "ds_lock_overlap " << buf << ' ' << oa << ' ' << la << ' ' << ob << ' ' << lb;
    if (!expectEq("ds_lock_overlap",
                  dxca::dsound::locksOverlapCircular(buf, oa, la, ob, lb) ? "1" : "0",
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (int i = 0; i < 32; ++i) {
    const uint32_t buf = 4096u;
    const uint32_t prev = (i < 4) ? 3000u : rng.range(0u, buf);
    const uint32_t cur = (i < 4) ? 0u : rng.range(0u, buf);
    const uint32_t tgt = (i < 4) ? 0u : rng.range(0u, buf + 8u);
    const bool lp = (i & 1) != 0;
    const bool pl = (i & 2) != 0;
    std::ostringstream q;
    q << "ds_notify_safe " << prev << ' ' << cur << ' ' << tgt << ' ' << buf << ' ' << (lp ? 1 : 0)
      << ' ' << (pl ? 1 : 0);
    if (!expectEq("ds_notify_safe",
                  dxca::dsound::notifyOffsetCrossedSafe(prev, cur, tgt, buf, lp, pl) ? "1" : "0",
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (int i = 0; i < 24; ++i) {
    const uint32_t ba = (i == 0) ? 0u : std::array<uint32_t, 5>{1u, 2u, 4u, 6u, 12u}[i % 5];
    const uint32_t buf = (i == 1) ? 0u : (ba * (16u + rng.range(0u, 400u)));
    const uint32_t rc = rng.range(0u, buf + 32u);
    const bool cap = (i & 1) != 0;
    const auto c = dxca::dsound::computeCaptureCursors(rc, ba, buf, cap);
    std::ostringstream cpp, q;
    cpp << c.capturePos << ' ' << c.readPos;
    q << "ds_cap_cursors " << rc << ' ' << ba << ' ' << buf << ' ' << (cap ? 1 : 0);
    if (!expectEq("ds_cap_cursors", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int32_t sp : {-12000, -10000, -3000, -600, 0, 600, 3000, 10000, 12000}) {
    for (int32_t pp : {-10000, -600, 0, 600, 10000}) {
      const auto m = dxca::dsound::combineDsPanGainMilli(sp, pp);
      std::ostringstream cpp, q;
      cpp << m.gainMilli << ' ' << m.panMilli;
      q << "ds_combine_pan " << sp << ' ' << pp;
      if (!expectEq("ds_combine_pan", cpp.str(), oracle.query(q.str()))) return false;
    }
  }

  // 12. DirectSound Phase D2 P1 validators (buffer flags, QI, Play, GetFormat, DS3D, SetFX, Acquire, Capture).
  for (int i = 0; i < 40; ++i) {
    const bool d8 = (i & 1) != 0;
    const bool pr = (i % 5 == 0);
    const uint32_t fl = rng.range(0u, 0xFFFFFu);
    const uint32_t bb = (i % 4 == 0) ? 4096u : (4u * rng.range(0u, 20000u));
    const uint32_t ba = (i == 0) ? 0u : 4u;
    const uint32_t bps = 192000u;
    std::ostringstream q;
    q << "ds_p1_buf_flags " << (d8 ? 1 : 0) << ' ' << (pr ? 1 : 0) << ' ' << fl << ' ' << bb << ' '
      << ba << ' ' << bps;
    if (!expectEq("ds_p1_buf_flags",
                  std::to_string(dxca::dsound::validateDsBufferDescFlags(d8, pr, fl, bb, ba, bps)),
                  oracle.query(q.str()))) {
      return false;
    }
  }
  for (int i = 0; i < 32; ++i) {
    const bool d8 = (i & 1) != 0;
    const bool pr = (i & 2) != 0;
    const uint32_t bf = rng.range(0u, 0x7FFFFu);
    const uint32_t rk = static_cast<uint32_t>(i % 7);
    const uint32_t r1 = (i % 6 == 0) ? 1u : 0u;
    const uint32_t r2 = (i % 5 == 0) ? 2u : 0u;
    const uint32_t pf = rng.range(0u, 0x7Fu);
    const bool ext = (i & 4) != 0;
    const uint32_t alloc = std::array<uint32_t, 5>{0u, 15u, 16u, 18u, 40u}[i % 5];
    const auto gf = dxca::dsound::planDsGetFormat(ext, r1 == 0u, alloc, r2 == 0u);
    std::ostringstream cpp, q;
    cpp << (dxca::dsound::resolveDsBufferQi(d8, pr, bf, rk) ? "1" : "0") << ' '
        << (dxca::dsound::validateDsPlayFlags(pr, bf, r1, r2, pf) ? "1" : "0") << ' '
        << (gf.ok ? "1" : "0") << ' ' << gf.copyBytes << ' ' << gf.writtenBytes;
    q << "ds_p1_qi_play_fmt " << (d8 ? 1 : 0) << ' ' << (pr ? 1 : 0) << ' ' << bf << ' ' << rk
      << ' ' << r1 << ' ' << r2 << ' ' << pf << ' ' << (ext ? 1 : 0) << ' ' << alloc;
    if (!expectEq("ds_p1_qi_play_fmt", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 32; ++i) {
    const uint32_t ap = static_cast<uint32_t>(i % 4);
    const uint32_t ic = rng.range(0u, 400u);
    const uint32_t oc = rng.range(0u, 400u);
    const uint32_t md = static_cast<uint32_t>(i % 4);
    const int64_t mn = static_cast<int64_t>(rng.range(0u, 20000u)) - 1000;
    const int64_t mx = static_cast<int64_t>(rng.range(0u, 20000u)) - 1000;
    const int32_t cv = static_cast<int32_t>(rng.range(0u, 12000u)) - 11000;
    const int64_t df = static_cast<int64_t>(rng.range(0u, 10000u)) - 1000;
    const int64_t dp = static_cast<int64_t>(rng.range(0u, 12000u)) - 1000;
    const int64_t ro = static_cast<int64_t>(rng.range(0u, 12000u)) - 1000;
    std::ostringstream cpp, q;
    cpp << (dxca::dsound::validateDs3dApply(ap) ? "1" : "0") << ' '
        << (dxca::dsound::validateDs3dBufferScalars(ic, oc, md, mn, mx, cv) ? "1" : "0") << ' '
        << (dxca::dsound::validateDs3dListenerScalars(df, dp, ro) ? "1" : "0");
    q << "ds_p1_3d " << ap << ' ' << ic << ' ' << oc << ' ' << md << ' ' << mn << ' ' << mx << ' '
      << cv << ' ' << df << ' ' << dp << ' ' << ro;
    if (!expectEq("ds_p1_3d", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 40; ++i) {
    const uint32_t bm = rng.range(0u, 127u);
    const uint32_t ec = static_cast<uint32_t>(i % 6);
    const uint32_t cl = static_cast<uint32_t>((i + 1) % 6);
    const uint32_t sz = (i % 3 == 0) ? 36u : 20u;
    const uint32_t fl = (i % 2 == 0) ? 0x80000000u : rng.range(0u, 0x4Fu);
    const uint32_t r1 = (i % 7 == 0) ? 1u : 0u;
    const uint32_t bb = 4u * rng.range(0u, 4096u);
    const uint32_t ba = (i == 0) ? 0u : 4u;
    const uint32_t fxc = static_cast<uint32_t>(i % 3);
    const bool kd = (i % 2) == 0;
    std::ostringstream cpp, q;
    cpp << dxca::dsound::validateSetFxPreconditions((bm & 1u) != 0u, (bm & 2u) != 0u,
                                                    (bm & 4u) != 0u, (bm & 8u) != 0u, ec,
                                                    (bm & 16u) != 0u, (bm & 32u) != 0u)
        << ' ' << dxca::dsound::classifyDsEffectDesc(sz, 36u, fl, r1, 0u, kd) << ' '
        << dxca::dsound::validateAcquireResources((bm & 1u) != 0u, (bm & 2u) != 0u,
                                                  (bm & 64u) != 0u, fl, ec, cl, (bm & 32u) != 0u)
        << ' ' << dxca::dsound::validateDsCaptureCreate(fl, bb, ba, fxc, (bm & 16u) != 0u);
    q << "ds_p1_fx_cap " << bm << ' ' << ec << ' ' << cl << ' ' << sz << ' ' << fl << ' ' << r1
      << ' ' << bb << ' ' << ba << ' ' << fxc << ' ' << (kd ? 1 : 0);
    if (!expectEq("ds_p1_fx_cap", cpp.str(), oracle.query(q.str()))) return false;
  }

  // Phase D3: I3DL2 environment presets (0..31), all 9 DSFX validators, and DSFX lowerers.
  for (uint32_t pr = 0u; pr <= 31u; ++pr) {
    const auto p = dxca::dsound::lookupI3dl2EnvPreset(pr);
    std::ostringstream cpp, q;
    cpp << p.roomMb << ' ' << p.roomHfMb << ' ' << p.decayTimeMs << ' ' << p.decayHfRatioMilli
        << ' ' << p.reflMb << ' ' << p.reflDelayUs << ' ' << p.reverbMb << ' ' << p.reverbDelayUs
        << ' ' << p.diffusionMilli << ' ' << p.densityMilli;
    q << "dsfx_i3dl2_preset " << pr;
    if (!expectEq("dsfx_i3dl2_preset", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 48; ++i) {
    const uint32_t gr = (i == 0) ? 0u : ((i == 1) ? 1001u : rng.range(1u, 1000u));
    const uint32_t gw = static_cast<uint32_t>(i % 3);
    const int64_t wd = static_cast<int64_t>(rng.range(0u, 120000u)) - 5000;
    const int64_t dp = static_cast<int64_t>(rng.range(0u, 120000u)) - 5000;
    const int64_t fb = static_cast<int64_t>(rng.range(0u, 220000u)) - 110000;
    const int64_t fr = static_cast<int64_t>(rng.range(0u, 12000u)) - 500;
    const int64_t dl = static_cast<int64_t>(rng.range(0u, 2200000u)) - 1000;
    const int64_t ph = static_cast<int64_t>(i % 7) - 1;
    const int64_t gDb = static_cast<int64_t>(rng.range(0u, 16000u)) - 10000;
    const int64_t hz = static_cast<int64_t>(rng.range(0u, 18000u)) - 50;
    std::ostringstream cpp, q;
    cpp << (dxca::efx_ir::validateDsfxGargleParams(gr, gw) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxChorusParams(wd, dp, fb, fr, gw, dl, ph) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxFlangerParams(wd, dp, fb, fr, gw, dl, ph) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxEchoParams(wd, fb, dl, dl, ph) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxDistortionParams(gDb, wd, hz, hz, hz) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxCompressorParams(gDb, dl, 200000, gDb, 300, 4000) ? "1" : "0")
        << ' ' << (dxca::efx_ir::validateDsfxParamEqParams(hz, 1200, gDb) ? "1" : "0") << ' '
        << (dxca::efx_ir::validateDsfxWavesReverbParams(gDb, gDb, 1000000, 500) ? "1" : "0");
    q << "dsfx_validate_core " << gr << ' ' << gw << ' ' << wd << ' ' << dp << ' ' << fb << ' '
      << fr << ' ' << dl << ' ' << ph << ' ' << gDb << ' ' << hz;
    if (!expectEq("dsfx_validate_core", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 32; ++i) {
    const int64_t rm = (i == 0) ? -1000 : static_cast<int64_t>(rng.range(0u, 11000u)) - 10500;
    const int64_t rhf = (i == 0) ? -100 : static_cast<int64_t>(rng.range(0u, 11000u)) - 10500;
    const int64_t rr = (i == 0) ? 0 : static_cast<int64_t>(rng.range(0u, 11000u)) - 500;
    const int64_t dt = (i == 0) ? 1490 : static_cast<int64_t>(rng.range(0u, 22000u));
    const int64_t dhf = (i == 0) ? 830 : static_cast<int64_t>(rng.range(0u, 2200u));
    const int64_t rf = (i == 0) ? -2602 : static_cast<int64_t>(rng.range(0u, 12000u)) - 10500;
    const int64_t rfd = (i == 0) ? 7000 : static_cast<int64_t>(rng.range(0u, 320000u)) - 1000;
    const int64_t rv = (i == 0) ? 200 : static_cast<int64_t>(rng.range(0u, 13000u)) - 10500;
    const int64_t rvd = (i == 0) ? 11000 : static_cast<int64_t>(rng.range(0u, 110000u)) - 1000;
    const int64_t df = (i == 0) ? 100000 : static_cast<int64_t>(rng.range(0u, 110000u)) - 5000;
    const int64_t dn = (i == 0) ? 100000 : static_cast<int64_t>(rng.range(0u, 110000u)) - 5000;
    const int64_t hfr = (i == 0) ? 5000 : static_cast<int64_t>(rng.range(0u, 22000u));
    const bool ok = dxca::efx_ir::validateDsfxI3dl2ReverbParams(rm, rhf, rr, dt, dhf, rf, rfd, rv,
                                                                rvd, df, dn, hfr);
    std::ostringstream q;
    q << "dsfx_validate_i3dl2 " << rm << ' ' << rhf << ' ' << rr << ' ' << dt << ' ' << dhf << ' '
      << rf << ' ' << rfd << ' ' << rv << ' ' << rvd << ' ' << df << ' ' << dn << ' ' << hfr;
    if (!expectEq("dsfx_validate_i3dl2", ok ? "1" : "0", oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 48; ++i) {
    const int64_t lUs = static_cast<int64_t>(rng.range(0u, 2200000u)) - 5000;
    const int64_t rUs = static_cast<int64_t>(rng.range(0u, 2200000u)) - 5000;
    const int64_t fb = static_cast<int64_t>(rng.range(0u, 1100u)) - 50;
    const int32_t pan = (i % 2 == 0) ? 0 : 1;
    const int64_t wd = static_cast<int64_t>(rng.range(0u, 1100u)) - 50;
    const uint32_t gr = rng.range(0u, 1200u);
    const uint32_t gw = static_cast<uint32_t>(i % 3);
    const int64_t wIn = static_cast<int64_t>(rng.range(0u, 10000u)) - 9800;
    const int64_t wMix = static_cast<int64_t>(rng.range(0u, 10000u)) - 9800;
    const int64_t peBw = static_cast<int64_t>(rng.range(50u, 3800u));
    const auto ec = dxca::efx_ir::lowerDsfxEchoIr(lUs, rUs, fb, pan, wd);
    const auto ga = dxca::efx_ir::lowerDsfxGargleIr(gr, gw);
    const auto wr = dxca::efx_ir::lowerDsfxWavesReverbIr(wIn, wMix, 1500, 500);
    const auto pe = dxca::efx_ir::lowerDsfxParamEqIr(1000, peBw, wIn);
    std::ostringstream cpp, q;
    cpp << ec.delayUs << ' ' << ec.lrDelayUs << ' ' << ec.spreadMilli << ' ' << ga.rateHz << ' '
        << ga.waveform << ' ' << wr.gainMilli << ' ' << wr.lateGainMilli << ' ' << pe.mid1WidthMilli
        << ' ' << pe.mid1GainMilli;
    q << "dsfx_lower_new " << lUs << ' ' << rUs << ' ' << fb << ' ' << pan << ' ' << wd << ' ' << gr
      << ' ' << gw << ' ' << wIn << ' ' << wMix << ' ' << peBw;
    if (!expectEq("dsfx_lower_new", cpp.str(), oracle.query(q.str()))) return false;
  }

  // DirectSound + DMO Batches 1-3 residual formalization differential queries.
  for (int i = 0; i < 48; ++i) {
    const uint32_t bm = rng.range(0u, 63u);
    const uint32_t spk = (i == 0) ? 0u : ((i == 1) ? 0x00140004u : rng.range(0u, 0x00B50010u));
    const int32_t vMb = static_cast<int32_t>(rng.range(0u, 22000u)) - 11000;
    const uint32_t freq = (i % 5 == 0) ? 0u : rng.range(0u, 210000u);
    const uint32_t sz = (i == 0) ? 0u : (4u * rng.range(1u, 4096u));
    const uint32_t playP = rng.range(0u, sz + 64u);
    const uint32_t fl = static_cast<uint32_t>(i % 8);
    const uint32_t pKind = static_cast<uint32_t>(i % 11);
    const uint32_t pId =
        (i % 4 == 0) ? (0x10000u + static_cast<uint32_t>(i % 10)) : static_cast<uint32_t>(i % 35);
    const auto ta = dxca::dsound::stepDsoundTryAddRef(1u, spk, (bm & 1u) != 0u);
    const auto ir = dxca::dsound::stepDsoundInternalRelease(spk);
    const auto dv = dxca::dsound::validateDsVolume((bm & 2u) != 0u, vMb);
    const auto dp = dxca::dsound::validateDsPan((bm & 2u) != 0u, vMb);
    const auto fr = dxca::dsound::resolveDsFrequency((bm & 4u) != 0u, (bm & 8u) != 0u,
                                                     (bm & 2u) != 0u, freq, 44100u);
    const auto wl = dxca::dsound::computeFallbackWriteLead(playP, sz, 4u, (bm & 16u) != 0u);
    const auto st =
        dxca::dsound::composeDsStatusFlags((bm & 4u) != 0u, (bm & 16u) != 0u, (bm & 32u) != 0u);
    const auto lk = dxca::dsound::validateDsLockArgs((bm & 4u) != 0u, (bm & 8u) != 0u, fl, true,
                                                     true, (bm & 1u) != 0u, (bm & 2u) != 0u);
    const auto sk =
        dxca::dsound::validateDsSeekPos((bm & 4u) != 0u, (bm & 8u) != 0u, playP, sz, 4u);
    const auto qs = dxca::dsound::queryEaxPropSupport(pKind, pId);
    const auto ax = dxca::dsound::planVoiceAuxSendSlot(pKind % 5u, 4u, freq % 1500u, sz % 1500u);
    std::ostringstream cpp, q;
    cpp << (ta.ok ? "1" : "0") << ' ' << ta.nextTotalRef << ' ' << ir.nextTotalRef << ' '
        << (ir.shouldDestroy ? "1" : "0") << ' '
        << (dxca::dsound::validateDsSpeakerConfig(spk) ? "1" : "0") << ' ' << dv << ' ' << dp << ' '
        << fr.status << ' ' << fr.nextFreq << ' ' << wl << ' ' << st << ' ' << lk << ' '
        << sk.status << ' ' << sk.frameOffset << ' ' << qs << ' ' << (ax.emit ? "1" : "0") << ' '
        << ax.nextSendIdx << ' ' << ax.inlineFlagBit;
    q << "ds_b123_ctrl " << bm << ' ' << spk << ' ' << vMb << ' ' << freq << ' ' << playP << ' '
      << sz << ' ' << fl << ' ' << pKind << ' ' << pId;
    if (!expectEq("ds_b123_ctrl", cpp.str(), oracle.query(q.str()))) return false;
  }
  for (int i = 0; i < 48; ++i) {
    const uint64_t r = rng.range(0u, 8192u);
    const uint64_t w = (i % 5 == 0) ? r : (r + rng.range(0u, 4096u));
    const uint32_t cap = (i == 0) ? 0u : (64u * rng.range(1u, 32u));
    const uint32_t bpf = std::array<uint32_t, 4>{0u, 2u, 4u, 8u}[i % 4];
    const uint32_t bm = rng.range(0u, 63u);
    const uint32_t sIdx = (i % 7 == 0) ? 1u : 0u;
    const uint32_t fl = static_cast<uint32_t>(i % 4);
    const uint32_t stg = rng.range(0u, 256u);
    const uint32_t maxO = rng.range(0u, 256u);
    const auto cc = dxca::dsound::stepCaptureRingConsume(w, r, cap, bpf);
    const auto dt = dxca::dsound::stepDmoSetType((bm & 1u) != 0u, (bm & 2u) != 0u, (bm & 4u) != 0u,
                                                 sIdx, fl, (bm & 8u) != 0u, (bm & 16u) != 0u);
    const auto ds = dxca::dsound::stepDmoStreamOutput((bm & 2u) != 0u, (bm & 4u) != 0u, stg, maxO,
                                                      bpf, (bm & 32u) != 0u, fl);
    const auto di = dxca::dsound::planDmoInPlaceProcess((bm & 32u) != 0u, stg, fl, (bm & 2u) != 0u,
                                                        (bm & 4u) != 0u, bpf);
    const bool dw = dxca::dsound::validateDmoWaveFormat(
        (bm & 1u) != 0u ? 3u : 1u, (bm & 2u) != 0u ? 2u : 1u, 48000u, (bm & 1u) != 0u ? 32u : 16u,
        bpf, 48000u * bpf, false, (bm & 1u) != 0u);
    std::ostringstream cpp, q;
    cpp << (cc.valid ? "1" : "0") << ' ' << cc.alignedReadOff << ' ' << cc.toReadBytes << ' '
        << dt.code << ' ' << (dt.commitFormat ? "1" : "0") << ' ' << ds.code << ' ' << ds.copyBytes
        << ' ' << ds.nextStagedBytes << ' ' << ds.outStatus << ' '
        << (ds.discardInPlace ? "1" : "0") << ' ' << di.code << ' ' << di.frames << ' '
        << (dw ? "1" : "0");
    q << "ds_b123_cap_dmo " << w << ' ' << r << ' ' << cap << ' ' << bpf << ' ' << bm << ' ' << sIdx
      << ' ' << fl << ' ' << stg << ' ' << maxO;
    if (!expectEq("ds_b123_cap_dmo", cpp.str(), oracle.query(q.str()))) return false;
  }

  // DirectSound + DMO Batch 4 residual formalization differential queries (all 20 functions).
  for (int i = 0; i < 64; ++i) {
    const uint32_t bm = rng.range(0u, 31u);
    const uint32_t fl = (i == 0) ? 0u : ((i == 1) ? 1u : ((i == 2) ? 2u : rng.range(0u, 20u)));
    const uint32_t dfMicro = (i == 0) ? 0u : ((i == 1) ? 1000000u : rng.range(0u, 5000000u));
    const uint32_t freq = (i == 0) ? 0u : rng.range(1u, 4000000u);
    const int32_t spkId = static_cast<int32_t>(rng.range(0u, 14u)) - 3;
    const uint32_t prop = static_cast<uint32_t>(i % 18);
    const uint32_t sIdx = (i % 5 == 0) ? 1u : 0u;
    const int32_t pdUs = static_cast<int32_t>(rng.range(0u, 6000u)) - 1200;
    const uint32_t dUs = (i == 0) ? 0u : rng.range(1u, 3000000u);
    const uint32_t maxD = (i == 0) ? 0u : rng.range(1u, 70000u);
    const auto sz = dxca::dsound::computeDmoSizeInfo(sIdx, (bm & 1u) != 0u, (bm & 2u) != 0u,
                                                     (bm & 4u) != 0u, fl);
    const auto ist = dxca::dsound::computeDmoInputStatus(sIdx, (bm & 1u) != 0u, (bm & 8u) != 0u);
    std::ostringstream cpp, q;
    cpp << (dxca::dsound::validateDsCaptureLockArgs(fl, (bm & 1u) != 0u, (bm & 2u) != 0u,
                                                    (bm & 4u) != 0u, (bm & 8u) != 0u)
                ? "1"
                : "0")
        << ' ' << dxca::dsound::composeDsCaptureStatusFlags((bm & 1u) != 0u, (bm & 2u) != 0u) << ' '
        << (dxca::dsound::validateDsCaptureFxAecMode(fl) ? "1" : "0") << ' '
        << dxca::dsound::resolveDsCaptureFxAecStatus((bm & 1u) != 0u) << ' '
        << (dxca::dsound::validateDsEnumeratedGuidSlot(fl, 16u) ? "1" : "0") << ' '
        << dxca::dsound::computeDsSpeedOfSoundMm(dfMicro) << ' '
        << dxca::dsound::computeDsPitchRatioMicro(freq, 48000u) << ' '
        << (dxca::dsound::shouldMuteDs3dAtMaxDist((bm & 4u) != 0u, dfMicro, freq) ? "1" : "0")
        << ' ' << (dxca::dsound::validateDs3dOrientationNonCollinear(dfMicro) ? "1" : "0") << ' '
        << (dxca::dsound::validateEax45SpeakerId(spkId) ? "1" : "0") << ' '
        << dxca::dsound::clampEax45SpeakerIdx(spkId) << ' '
        << dxca::dsound::resolveEax45PrimarySlot(fl) << ' '
        << (dxca::dsound::validateEax45FxPropIndex(prop) ? "1" : "0") << ' '
        << dxca::dsound::clampEax45MaxSends(fl) << ' '
        << dxca::dsound::stepDmoProcessInput(sIdx, (bm & 1u) != 0u, (bm & 2u) != 0u,
                                             (bm & 4u) != 0u, (bm & 8u) != 0u)
        << ' ' << sz.code << ' ' << sz.minSize << ' ' << sz.align << ' ' << ist.code << ' '
        << ist.flags << ' ' << dxca::dsound::computeDmoCompressorLatencyHns(pdUs) << ' '
        << dxca::dsound::computeDmoRingDelayFrames(dUs, 48000u, maxD, 65536u) << ' '
        << dxca::dsound::clampDmoFeedbackMilli(pdUs, (bm & 16u) != 0u);
    q << "ds_b4_residual " << bm << ' ' << fl << ' ' << dfMicro << ' ' << freq << ' ' << spkId
      << ' ' << prop << ' ' << sIdx << ' ' << pdUs << ' ' << dUs << ' ' << maxD;
    if (!expectEq("ds_b4_residual", cpp.str(), oracle.query(q.str()))) return false;
  }

  // DirectSound + DMO Batch 5 final residual formalization differential queries (all 12 functions).
  for (int i = 0; i < 64; ++i) {
    const uint32_t bm = rng.range(0u, 15u);
    const uint32_t refs = (i < 4) ? static_cast<uint32_t>(i) : rng.range(0u, 8u);
    const uint32_t ep = rng.range(0u, 20u);
    const uint32_t seq = rng.range(0u, 20u);
    const uint64_t acc = rng.range(0u, 10000u);
    const uint64_t st = rng.range(0u, 5000u);
    const uint64_t now = (i % 4 == 0) ? rng.range(0u, 128u) : rng.range(0u, 10000u);
    const uint32_t pKind = static_cast<uint32_t>(i % 11);
    const uint32_t pId =
        (i % 5 == 0) ? (0x10000u + static_cast<uint32_t>(i % 10)) : static_cast<uint32_t>(i % 34);
    const auto acq = dxca::dsound::stepDsSessionAcquire(refs, (bm & 1u) != 0u);
    const auto rel = dxca::dsound::stepDsSessionRelease(refs);
    const auto pp = dxca::dsound::resolvePrimaryClockOnPlay(acc, st, now, (bm & 4u) != 0u);
    const auto lk = dxca::dsound::stepDmoLock((bm & 8u) != 0u, refs);
    std::ostringstream cpp, q;
    cpp << (acq.ok ? "1" : "0") << ' ' << acq.nextRefs << ' ' << (acq.resetPools ? "1" : "0") << ' '
        << rel.nextRefs << ' ' << (rel.callClose ? "1" : "0") << ' '
        << (dxca::dsound::validateDsPoolTransition((bm & 1u) != 0u, (bm & 2u) != 0u) ? "1" : "0")
        << ' ' << (dxca::dsound::shouldAcceptCursorSlotState(ep, seq) ? "1" : "0") << ' '
        << dxca::dsound::stepPrimaryClockAccum(acc, st, now, (bm & 4u) != 0u) << ' '
        << pp.nextAccumMs << ' ' << pp.nextStartMs << ' '
        << (dxca::dsound::validateDmoStreamIndex(refs % 3u) ? "1" : "0") << ' '
        << dxca::dsound::validateDmoSupportedTypeIndex(refs % 3u, ep % 4u) << ' '
        << dxca::dsound::validateDmoCurrentTypeQuery(refs % 3u, (bm & 1u) != 0u, (bm & 2u) != 0u)
        << ' ' << (lk.shouldEnter ? "1" : "0") << ' ' << (lk.shouldLeave ? "1" : "0") << ' '
        << lk.nextDepth << ' ' << dxca::dsound::eaxPropMinPayloadBytes(pKind, pId) << ' '
        << (dxca::dsound::validateEaxPropPayloadSize(pKind, pId, static_cast<uint32_t>(now)) ? "1"
                                                                                             : "0");
    q << "ds_b5_final " << bm << ' ' << refs << ' ' << ep << ' ' << seq << ' ' << acc << ' ' << st
      << ' ' << now << ' ' << pKind << ' ' << pId;
    if (!expectEq("ds_b5_final", cpp.str(), oracle.query(q.str()))) return false;
  }
  return true;
}

}  // namespace dxca::test::lean_diff
