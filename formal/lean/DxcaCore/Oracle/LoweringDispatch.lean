import DxcaCore.Oracle.Protocol

open DxcaCore

namespace DxcaCore.Oracle

def dispatchLowering (sess : Session) (toks : Array String) : Session × Option String :=
  match toks[0]! with
    -- Area 14: Semantic Lowering SSOT (EfxSchema, EaxLowering, SpatialAndCoreAudio, PeripheralSemantics)
    | "efx_sanitize_reverb" =>
      if toks.size == 15 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]!,
              parseInt? toks[13]!, parseNat? toks[14]! with
        | some d, some df, some g, some gh, some gl, some dt, some dhf,
          some rg, some rd, some lg, some ld, some aa, some rr, some lim =>
          let r := EfxSchema.sanitizeReverbIr d df g gh gl dt dhf rg rd lg ld aa rr lim
          (sess, some s!"{r.densityMilli} {r.diffusionMilli} {r.gainMilli} {r.gainHfMilli} {r.gainLfMilli} {r.decayTimeMs} {r.decayHfRatioMilli} {r.reflGainMilli} {r.reflDelayUs} {r.lateGainMilli} {r.lateDelayUs} {r.airAbsMilli} {r.roomRolloffMilli} {r.decayHfLimit}")
        | _, _, _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "efx_sanitize_echo" =>
      if toks.size == 7 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]! with
        | some dl, some lrd, some dmp, some fb, some spr, some g =>
          let r := EfxSchema.sanitizeEchoIr dl lrd dmp fb spr g
          (sess, some s!"{r.delayUs} {r.lrDelayUs} {r.dampingMilli} {r.feedbackMilli} {r.spreadMilli} {r.gainMilli}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "efx_sanitize_mod" =>
      if toks.size == 9 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]! with
        | some isFl, some tri, some ph, some rt, some dp, some fb, some dl, some g =>
          let r := EfxSchema.sanitizeModIr (isFl != 0) tri ph rt dp fb dl g
          (sess, some s!"{r.triangleWave} {r.phaseDeg} {r.rateMilliHz} {r.depthMilli} {r.feedbackMilli} {r.delayUs} {r.gainMilli}")
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "efx_sanitize_comp" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]! with
        | some on, some att, some rel, some thr, some rat, some mk =>
          let r := EfxSchema.sanitizeCompressorIr on att rel thr rat mk
          (sess, some s!"{r.onOff} {r.attackUs} {r.releaseUs} {r.threshCentiDb} {r.ratioCenti} {r.makeupMilli}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_mb_gain" =>
      if toks.size == 3 then
        match parseInt? toks[1]!, parseNat? toks[2]! with
        | some mb, some maxM => (sess, some s!"{EaxLowering.mbToGainMilli mb maxM}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_mb_gain_micro" =>
      if toks.size == 3 then
        match parseInt? toks[1]!, parseNat? toks[2]! with
        | some mb, some maxM => (sess, some s!"{EaxLowering.mbToGainMicro mb maxM}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_lower_reverb" =>
      if toks.size == 17 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]!,
              parseInt? toks[13]!, parseNat? toks[14]!, parseNat? toks[15]!, parseInt? toks[16]! with
        | some lr, some lrh, some lrl, some lrf, some lrv, some aa, some es, some df,
          some dt, some dhf, some rd, some ld, some rr, some fl, some ues, some dOv =>
          let r := EaxLowering.lowerEaxReverbIr lr lrh lrl lrf lrv aa es df dt dhf rd ld rr fl (ues != 0) dOv
          (sess, some s!"{r.densityMilli} {r.diffusionMilli} {r.gainMilli} {r.gainHfMilli} {r.gainLfMilli} {r.decayTimeMs} {r.decayHfRatioMilli} {r.reflGainMilli} {r.reflDelayUs} {r.lateGainMilli} {r.lateDelayUs} {r.airAbsMilli} {r.roomRolloffMilli} {r.decayHfLimit}")
        | _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_env_preset" =>
      match toks[1]? >>= parseNat? with
      | some env =>
        let p := EaxLowering.lookupEaxEnvPreset env
        (sess, some s!"{p.roomMb} {p.roomHfMb} {p.envSizeMilli} {p.diffusionMilli} {p.decayTimeMs} {p.decayHfRatioMilli} {p.reflMb} {p.reflDelayUs} {p.reverbMb} {p.reverbDelayUs} {p.airAbsMb} {p.densityMilli}")
      | none => (sess, some "error bad_args")
    | "eax10_buf_mix" =>
      match toks[1]? >>= parseInt? with
      | some m => (sess, some s!"{EaxLowering.lowerEax10BufferMixMilli m}")
      | none => (sess, some "error bad_args")
    | "eax_source_lower" =>
      if toks.size == 13 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]! with
        | some ld, some ldh, some lr, some lrh, some lob, some loc, some lex,
          some odr, some orr, some ovh, some aa, some rr =>
          let r := EaxLowering.lowerEaxSourceParams ld ldh lr lrh lob loc lex odr orr ovh aa rr
          (sess, some s!"{r.directGainMicro} {r.roomSendGainMilli} {r.directHfGainMilli} {r.roomHfGainMilli} {r.coneOuterGainHfMilli} {r.airAbsMilli} {r.roomRolloffMilli}")
        | _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax45_session" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]! with
        | some v, some ms, some mf =>
          let s := EaxLowering.sanitizeEax45Session v ms mf
          (sess, some s!"{boolTo01 s.valid} {s.version} {s.maxActiveSends} {s.macroFxMilli}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax45_slot_gain" =>
      if toks.size == 3 then
        match parseInt? toks[1]!, parseInt? toks[2]! with
        | some lv, some lo => (sess, some s!"{EaxLowering.computeEax45SlotGainMilli lv lo}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax45_send_gain" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]! with
        | some ls, some lo, some le => (sess, some s!"{EaxLowering.computeEax45SendGainMilli ls lo le}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_lower_eq" =>
      if toks.size == 11 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]! with
        | some lg, some lc, some m1g, some m1c, some m1w, some m2g, some m2c, some m2w, some hg, some hc =>
          let r := EaxLowering.lowerEaxEqualizerIr lg lc m1g m1c m1w m2g m2c m2w hg hc
          (sess, some s!"{r.lowGainMilli} {r.lowCutHz} {r.mid1GainMilli} {r.mid1CenterHz} {r.mid1WidthMilli} {r.mid2GainMilli} {r.mid2CenterHz} {r.mid2WidthMilli} {r.highGainMilli} {r.highCutHz}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_lower_autowah" =>
      if toks.size == 5 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]! with
        | some att, some rel, some res, some pk =>
          let r := EaxLowering.lowerEaxAutoWahIr att rel res pk
          (sess, some s!"{r.attackUs} {r.releaseUs} {r.resonanceCenti} {r.peakGainMicro}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_lower_ringmod" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseNat? toks[3]! with
        | some fr, some hp, some wv =>
          let r := EaxLowering.lowerEaxRingModIr fr hp wv
          (sess, some s!"{r.freqMilliHz} {r.hpCutHz} {r.waveform} {r.unipolarAm}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_lower_fshift" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some fr, some dl, some dr =>
          let r := EaxLowering.lowerEaxFreqShifterIr fr dl dr
          (sess, some s!"{r.freqMilliHz} {r.packedDirs}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_env_scale" =>
      if toks.size == 9 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseNat? toks[8]! with
        | some os, some ns, some dm, some rd, some vd, some rm, some vm, some fl =>
          let r := EaxLowering.scaleEaxReverbByEnvSize os ns dm rd vd rm vm fl
          (sess, some s!"{r.decayTimeMs} {r.reflDelayUs} {r.reverbDelayUs} {r.reflMb} {r.reverbMb}")
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax30_lower_reverb" =>
      if toks.size == 18 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]!,
              parseInt? toks[13]!, parseInt? toks[14]!, parseInt? toks[15]!, parseInt? toks[16]!,
              parseNat? toks[17]! with
        | some lr, some lrh, some lrl, some lrf, some lrv, some aa, some es, some df,
          some dt, some dhf, some dlf, some rd, some ld, some ed, some md, some rr, some fl =>
          let r := EaxLowering.lowerEax30ReverbIr lr lrh lrl lrf lrv aa es df dt dhf dlf rd ld ed md rr fl
          (sess, some s!"{r.densityMilli} {r.diffusionMilli} {r.gainMilli} {r.gainHfMilli} {r.gainLfMilli} {r.decayTimeMs} {r.decayHfRatioMilli} {r.reflGainMilli} {r.reflDelayUs} {r.lateGainMilli} {r.lateDelayUs} {r.airAbsMilli} {r.roomRolloffMilli} {r.decayHfLimit}")
        | _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_src_filter" =>
      if toks.size == 9 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]! with
        | some dhf, some rhf, some lob, some obl, some loc, some ocl, some lex, some exl =>
          let r := EaxLowering.computeEaxSourceFilterParams dhf rhf lob obl loc ocl lex exl
          (sess, some s!"{r.directLpGainHfMilli} {r.roomLpGainHfMilli}")
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax45_slot_lock" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some lk, some isL =>
          (sess, some (boolTo01 (EaxLowering.eax45SlotWriteAllowed (lk != 0) (isL != 0))))
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax_src_3d_factors" =>
      if toks.size == 6 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!, parseNat? toks[5]! with
        | some lr, some sr, some ld, some sd, some ver =>
          let r := EaxLowering.computeEaxSource3dFactors lr sr ld sd ver
          (sess, some s!"{r.effectiveRolloffMilli} {r.effectiveDopplerMilli}")
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "eax50_speaker_mix" =>
      if toks.size == 9 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]! with
        | some fl, some fr, some c, some lfe, some rl, some rr, some sl, some sr =>
          let m := EaxLowering.computeEax50SpeakerGainPanMilli fl fr c lfe rl rr sl sr
          (sess, some s!"{m.gainMilli} {m.panMilli}")
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "xa2_reverb" =>
      if toks.size == 14 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]!,
              parseNat? toks[13]! with
        | some wd, some dn, some ld, some heq, some rm, some rhf, some rfg, some rvg,
          some rfd, some rvd, some dt, some rfq, some dlf =>
          let x := EaxLowering.lowerXa2ReverbIr wd dn ld heq rm rhf rfg rvg rfd rvd dt rfq (dlf != 0)
          (sess, some s!"{x.reverb.densityMilli} {x.reverb.diffusionMilli} {x.reverb.gainMilli} {x.reverb.gainHfMilli} {x.reverb.decayTimeMs} {x.reverb.decayHfRatioMilli} {x.reverb.reflGainMilli} {x.reverb.reflDelayUs} {x.reverb.lateGainMilli} {x.reverb.lateDelayUs} {x.hfRefHz} {x.wetGainMilli}")
        | _, _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_flip_z_bits" =>
      match toks[1]? >>= parseNat? with
      | some bits => (sess, some s!"{SpatialAndCoreAudio.flipZFloat32Bits bits}")
      | none => (sess, some "error bad_args")
    | "sp_dist_gain" =>
      if toks.size == 6 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!, parseNat? toks[5]! with
        | some m, some d, some r, some mx, some ro =>
          (sess, some s!"{SpatialAndCoreAudio.computeDistanceGainMicro m d r mx ro}")
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_doppler" =>
      if toks.size == 5 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]! with
        | some sp, some fac, some vl, some vs =>
          (sess, some s!"{SpatialAndCoreAudio.computeDopplerPitchNano sp fac vl vs}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_downmix" =>
      match toks[1]? >>= parseNat? with
      | some ch =>
        let w := SpatialAndCoreAudio.lookupDownmixWeights ch
        (sess, some s!"{w.frontNano} {w.centerNano} {w.lfeNano} {w.rearNano} {w.sideNano} {w.backCenterNano}")
      | none => (sess, some "error bad_args")
    | "sp_auhal_period" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some req, some guard, some bt =>
          (sess, some s!"{SpatialAndCoreAudio.negotiateAuhalPeriodFrames req (guard != 0) (bt != 0)}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_wasapi_gp" =>
      if toks.size == 8 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]! with
        | some m, some p, some l, some r, some hc, some sc, some mt =>
          let gp := SpatialAndCoreAudio.computeWasapiGainPanMilli m p l r (hc != 0) (sc != 0) (mt != 0)
          (sess, some s!"{gp.gainMilli} {gp.panMilli}")
        | _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_mat_gp" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some l, some r, some mx =>
          let gp := SpatialAndCoreAudio.computeMatrixGainPanMilli l r mx
          (sess, some s!"{gp.gainMilli} {gp.panMilli}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "sp_wasapi_pitch" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some tr, some br => (sess, some s!"{SpatialAndCoreAudio.computeWasapiPitchRatioMicro tr br}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "periph_dls_vol" =>
      if toks.size == 3 then
        match parseInt? toks[1]!, parseInt? toks[2]! with
        | some w, some g => (sess, some s!"{PeripheralSemantics.clampDlsSynthVolumeCenti w g}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "periph_dmus_time" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some mt, some bpm => (sess, some s!"{PeripheralSemantics.dmusMusicTimeToMicros mt bpm}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "periph_dmus_inv_time" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some us, some bpm => (sess, some s!"{PeripheralSemantics.dmusMicrosToMusicTime us bpm}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "periph_sapi_delta" =>
      if toks.size == 5 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]! with
        | some b, some d, some lo, some hi =>
          (sess, some s!"{PeripheralSemantics.applySapiXmlDelta b d lo hi}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "periph_dmus_atten" =>
      match toks[1]? >>= parseInt? with
      | some mb => (sess, some s!"{PeripheralSemantics.dmusAttenMbToWinmmVol mb}")
      | none => (sess, some "error bad_args")
    | "periph_sapi_wpm" =>
      match toks[1]? >>= parseInt? with
      | some r => (sess, some s!"{PeripheralSemantics.sapiRateToSayWpm r}")
      | none => (sess, some "error bad_args")
    | "periph_asio_sample" =>
      match toks[1]? >>= parseInt? with
      | some s => (sess, some s!"{PeripheralSemantics.asioScaleSampleNanoToInt32 s}")
      | none => (sess, some "error bad_args")
    | "val_ctrl_pkt" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some op, some pb, some vid =>
          (sess, some (boolTo01 (WireValidate.validateControlPacketPayload op pb vid)))
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_efx_ids" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some op, some i1, some i2 =>
          (sess, some (boolTo01 (WireValidate.validateEfxCommandIds op i1 i2)))
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "val_voice_efx_slots" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some d, some s0, some s1, some s2, some s3, some f0, some f1, some f2, some f3 =>
          (sess, some (boolTo01 (WireValidate.validateVoiceEfxSlots d s0 s1 s2 s3 f0 f1 f2 f3)))
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "plan_batch_drain" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some p, some ls, some d, some cap =>
          (sess, some s!"{WireValidate.planBatchSafeDrainCount p ls d cap}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_defaults" =>
      match toks[1]? >>= parseNat? with
      | some nd =>
        let v := SpatialAndCoreAudio.x3dDefaultVolumeGainMilli nd
        let lfe := SpatialAndCoreAudio.x3dDefaultLfeGainMilli nd
        let lpfd := SpatialAndCoreAudio.x3dDefaultLpfDirectMilli nd
        let lpfr := SpatialAndCoreAudio.x3dDefaultLpfReverbMilli nd
        let rev := SpatialAndCoreAudio.x3dDefaultReverbGainMilli nd
        (sess, some s!"{v} {lfe} {lpfd} {lpfr} {rev}")
      | none => (sess, some "error bad_args")
    | "x3d_lerp_seg" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]! with
        | some d0, some v0, some d1, some v1, some nd, some mv =>
          (sess, some s!"{SpatialAndCoreAudio.x3dLerpCurveSegmentMilli d0 v0 d1 v1 nd mv}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_cone_lpf" =>
      match toks[1]? >>= parseNat? with
      | some c => (sess, some s!"{SpatialAndCoreAudio.x3dCombineConeLpfMilli c}")
      | none => (sess, some "error bad_args")
    | "x3d_combine_gain" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some b, some f, some m =>
          (sess, some s!"{SpatialAndCoreAudio.x3dCombineGainMilli b f m}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_eval_cone" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]! with
        | some a, some i, some o, some iv, some ov, some mv =>
          (sess, some s!"{SpatialAndCoreAudio.x3dEvalConeMilli a i o iv ov mv}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_doppler" =>
      if toks.size == 5 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]! with
        | some c, some ds, some vl, some ve =>
          (sess, some s!"{SpatialAndCoreAudio.x3dComputeDopplerMilli c ds vl ve}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_delay" =>
      if toks.size == 4 then
        match parseInt? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some p, some isL, some isR =>
          (sess, some s!"{SpatialAndCoreAudio.x3dComputeRelativeDelayMicro p (isL != 0) (isR != 0)}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_role" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some mask, some slot, some dstCh =>
          (sess, some s!"{SpatialAndCoreAudio.x3dSpeakerRoleForSlotFlat mask slot dstCh}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_inner_spread" =>
      if toks.size == 4 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]! with
        | some d, some ir, some ia =>
          (sess, some s!"{SpatialAndCoreAudio.x3dComputeInnerSpreadMilli d ir ia}")
        | _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_lfe_az" =>
      match toks[1]? >>= parseNat? with
      | some az => (sess, some (boolTo01 (SpatialAndCoreAudio.x3dIsDedicatedLfeAzimuth az)))
      | none => (sess, some "error bad_args")
    | "x3d_ch_rad_w" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseNat? toks[2]! with
        | some d, some r =>
          (sess, some s!"{SpatialAndCoreAudio.x3dComputeChannelRadiusWeightMilli d r}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_slot_gain" =>
      if toks.size == 11 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]! with
        | some role, some fl, some hLfe, some hSur, some dg, some lb, some rb, some lfe, some p, some f =>
          (sess, some s!"{SpatialAndCoreAudio.x3dComputeSpeakerSlotGainMilli role fl (hLfe != 0) (hSur != 0) dg lb rb lfe p f}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_init_mask" =>
      if toks.size == 3 then
        match parseNat? toks[1]!, parseInt? toks[2]! with
        | some mask, some spd =>
          (sess, some s!"{SpatialAndCoreAudio.x3dResolveInitMask mask spd}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_write_guards" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some fl, some sc, some dc, some hc =>
          let wm := boolTo01 (SpatialAndCoreAudio.x3dShouldWriteMatrix fl sc dc)
          let wd := boolTo01 (SpatialAndCoreAudio.x3dShouldWriteDelay fl dc)
          let wa := boolTo01 (SpatialAndCoreAudio.x3dShouldWriteEmitterAngle fl (hc != 0))
          (sess, some s!"{wm} {wd} {wa}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "x3d_glue" =>
      if toks.size == 9 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseInt? toks[7]!, parseNat? toks[8]! with
        | some mask, some role, some lfeM, some fl, some kind, some nd, some spd, some ptrBits =>
          let sur := boolTo01 (SpatialAndCoreAudio.x3dHasSurroundSpeakers mask)
          let isL := boolTo01 (SpatialAndCoreAudio.x3dRoleIsLeft role)
          let isR := boolTo01 (SpatialAndCoreAudio.x3dRoleIsRight role)
          let lfeSlot := SpatialAndCoreAudio.x3dComputeDedicatedLfeSlotGainMilli role lfeM
          let scW := boolTo01 (SpatialAndCoreAudio.x3dShouldWriteFlaggedOutput fl kind)
          let segM := boolTo01 (SpatialAndCoreAudio.x3dCurveSegmentMatches nd lfeM)
          let sanS := SpatialAndCoreAudio.x3dSanitizeSpeedOfSoundMm spd
          let initV := SpatialAndCoreAudio.x3dValidateInitArgs ((ptrBits &&& 1) != 0) mask spd
          let calcV := boolTo01 (SpatialAndCoreAudio.x3dValidateCalcArgs
            ((ptrBits &&& 1) != 0) ((ptrBits &&& 2) != 0)
            ((ptrBits &&& 4) != 0) ((ptrBits &&& 8) != 0))
          (sess, some s!"{sur} {isL} {isR} {lfeSlot} {scW} {segM} {sanS} {initV} {calcV}")
        | _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | _ => (sess, some unhandledSentinel)

end DxcaCore.Oracle
