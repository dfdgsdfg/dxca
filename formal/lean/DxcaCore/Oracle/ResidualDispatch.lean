import DxcaCore.Oracle.Protocol

open DxcaCore

namespace DxcaCore.Oracle

def dispatchResidual (sess : Session) (toks : Array String) : Session × Option String :=
  match toks[0]! with
    | "ds_lock_overlap" =>
      if toks.size == 6 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!, parseNat? toks[5]! with
        | some b, some oa, some la, some ob, some lb =>
          (sess, some (boolTo01 (CircularCursor.locksOverlapCircular b oa la ob lb)))
        | _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_notify_safe" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]! with
        | some pr, some cu, some tg, some b, some lp, some pl =>
          (sess, some (boolTo01 (CircularCursor.notifyOffsetCrossedSafe pr cu tg b (lp != 0) (pl != 0))))
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_cap_cursors" =>
      if toks.size == 5 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]! with
        | some rc, some ba, some b, some cap =>
          let c := CircularCursor.computeCaptureCursorsFlat rc ba b (cap != 0)
          (sess, some s!"{c.capturePos} {c.readPos}")
        | _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_combine_pan" =>
      if toks.size == 3 then
        match parseInt? toks[1]!, parseInt? toks[2]! with
        | some sp, some pp =>
          let m := EaxLowering.combineDsPanGainMilli sp pp
          (sess, some s!"{m.gainMilli} {m.panMilli}")
        | _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_p1_buf_flags" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]! with
        | some d8, some pr, some fl, some bb, some ba, some bps =>
          (sess, some s!"{CircularCursor.validateDsBufferDescFlags (d8 != 0) (pr != 0) fl bb ba bps}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_p1_qi_play_fmt" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some d8, some pr, some bf, some rk, some r1, some r2, some pf, some ext, some alloc =>
          let qi := boolTo01 (CircularCursor.resolveDsBufferQi (d8 != 0) (pr != 0) bf rk)
          let pl := boolTo01 (CircularCursor.validateDsPlayFlags (pr != 0) bf r1 r2 pf)
          let gf := CircularCursor.planDsGetFormat (ext != 0) (r1 == 0) alloc (r2 == 0)
          (sess, some s!"{qi} {pl} {boolTo01 gf.ok} {gf.copyBytes} {gf.writtenBytes}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_p1_3d" =>
      if toks.size == 11 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]! with
        | some ap, some ic, some oc, some md, some mn, some mx, some cv, some df, some dp, some ro =>
          let va := boolTo01 (CircularCursor.validateDs3dApply ap)
          let vb := boolTo01 (CircularCursor.validateDs3dBufferScalars ic oc md mn mx cv)
          let vl := boolTo01 (CircularCursor.validateDs3dListenerScalars df dp ro)
          (sess, some s!"{va} {vb} {vl}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_p1_fx_cap" =>
      if toks.size == 11 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]!, parseNat? toks[10]! with
        | some bmask, some ec, some cl, some sz, some fl, some r1, some bb, some ba, some fxc, some kd =>
          let pre := CircularCursor.validateSetFxPreconditions
            ((bmask &&& 1) != 0) ((bmask &&& 2) != 0) ((bmask &&& 4) != 0) ((bmask &&& 8) != 0)
            ec ((bmask &&& 16) != 0) ((bmask &&& 32) != 0)
          let desc := CircularCursor.classifyDsEffectDesc sz 36 fl r1 0 (kd != 0)
          let acq := CircularCursor.validateAcquireResources
            ((bmask &&& 1) != 0) ((bmask &&& 2) != 0) ((bmask &&& 64) != 0)
            fl ec cl ((bmask &&& 32) != 0)
          let cap := CircularCursor.validateDsCaptureCreate fl bb ba fxc ((bmask &&& 16) != 0)
          (sess, some s!"{pre} {desc} {acq} {cap}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "dsfx_i3dl2_preset" =>
      match toks[1]? >>= parseNat? with
      | some pr =>
        let p := EaxLowering.lookupI3dl2EnvPreset pr
        (sess, some s!"{p.roomMb} {p.roomHfMb} {p.decayTimeMs} {p.decayHfRatioMilli} {p.reflMb} {p.reflDelayUs} {p.reverbMb} {p.reverbDelayUs} {p.diffusionMilli} {p.densityMilli}")
      | none => (sess, some "error bad_args")
    | "dsfx_validate_core" =>
      if toks.size == 11 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]! with
        | some gr, some gw, some wd, some dp, some fb, some fr, some dl, some ph, some gDb, some hz =>
          let vg := boolTo01 (EaxLowering.validateDsfxGargleParams gr gw)
          let vc := boolTo01 (EaxLowering.validateDsfxChorusParams wd dp fb fr gw dl ph)
          let vf := boolTo01 (EaxLowering.validateDsfxFlangerParams wd dp fb fr gw dl ph)
          let ve := boolTo01 (EaxLowering.validateDsfxEchoParams wd fb dl dl ph)
          let vd := boolTo01 (EaxLowering.validateDsfxDistortionParams gDb wd hz hz hz)
          let vco := boolTo01 (EaxLowering.validateDsfxCompressorParams gDb dl 200000 gDb 300 4000)
          let vpe := boolTo01 (EaxLowering.validateDsfxParamEqParams hz 1200 gDb)
          let vwr := boolTo01 (EaxLowering.validateDsfxWavesReverbParams gDb gDb 1000000 500)
          (sess, some s!"{vg} {vc} {vf} {ve} {vd} {vco} {vpe} {vwr}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "dsfx_validate_i3dl2" =>
      if toks.size == 13 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]!, parseInt? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]!, parseInt? toks[10]!, parseInt? toks[11]!, parseInt? toks[12]! with
        | some rm, some rhf, some rr, some dt, some dhf, some rf,
          some rfd, some rv, some rvd, some df, some dn, some hfr =>
          (sess, some (boolTo01 (EaxLowering.validateDsfxI3dl2ReverbParams rm rhf rr dt dhf rf rfd rv rvd df dn hfr)))
        | _, _, _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "dsfx_lower_new" =>
      if toks.size == 11 then
        match parseInt? toks[1]!, parseInt? toks[2]!, parseInt? toks[3]!, parseInt? toks[4]!,
              parseInt? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!,
              parseInt? toks[8]!, parseInt? toks[9]!, parseInt? toks[10]! with
        | some lUs, some rUs, some fb, some pan, some wd, some gr, some gw, some wIn, some wMix, some peBw =>
          let ec := EaxLowering.lowerDsfxEchoIr lUs rUs fb pan wd
          let ga := EaxLowering.lowerDsfxGargleIr gr gw
          let wr := EaxLowering.lowerDsfxWavesReverbIr wIn wMix 1500 500
          let pe := EaxLowering.lowerDsfxParamEqIr 1000 peBw wIn
          (sess, some s!"{ec.delayUs} {ec.lrDelayUs} {ec.spreadMilli} {ga.rateHz} {ga.waveform} {wr.gainMilli} {wr.lateGainMilli} {pe.mid1WidthMilli} {pe.mid1GainMilli}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_b123_ctrl" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseInt? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some bm, some spk, some vMb, some freq, some playP, some sz, some fl, some pKind, some pId =>
          let ta := CircularCursor.stepDsoundTryAddRef 1 spk ((bm &&& 1) != 0)
          let ir := CircularCursor.stepDsoundInternalRelease spk
          let dv := CircularCursor.validateDsVolume ((bm &&& 2) != 0) vMb
          let dp := CircularCursor.validateDsPan ((bm &&& 2) != 0) vMb
          let fr := CircularCursor.resolveDsFrequency ((bm &&& 4) != 0) ((bm &&& 8) != 0) ((bm &&& 2) != 0) freq 44100
          let wl := CircularCursor.computeFallbackWriteLead playP sz 4 ((bm &&& 16) != 0)
          let st := CircularCursor.composeDsStatusFlags ((bm &&& 4) != 0) ((bm &&& 16) != 0) ((bm &&& 32) != 0)
          let lk := CircularCursor.validateDsLockArgs ((bm &&& 4) != 0) ((bm &&& 8) != 0) fl true true ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let sk := CircularCursor.validateDsSeekPos ((bm &&& 4) != 0) ((bm &&& 8) != 0) playP sz 4
          let qs := EaxLowering.queryEaxPropSupport pKind pId
          let ax := EaxLowering.planVoiceAuxSendSlot (pKind % 5) 4 (freq % 1500) (sz % 1500)
          (sess, some s!"{boolTo01 ta.ok} {ta.nextTotalRef} {ir.nextTotalRef} {boolTo01 ir.shouldDestroy} {boolTo01 (CircularCursor.validateDsSpeakerConfig spk)} {dv} {dp} {fr.status} {fr.nextFreq} {wl} {st} {lk} {sk.status} {sk.frameOffset} {qs} {boolTo01 ax.emit} {ax.nextSendIdx} {ax.inlineFlagBit}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_b123_cap_dmo" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some w, some r, some cap, some bpf, some bm, some sIdx, some fl, some stg, some maxO =>
          let cc := CircularCursor.stepCaptureRingConsume w r cap bpf
          let dt := CircularCursor.stepDmoSetType ((bm &&& 1) != 0) ((bm &&& 2) != 0) ((bm &&& 4) != 0) sIdx fl ((bm &&& 8) != 0) ((bm &&& 16) != 0)
          let ds := CircularCursor.stepDmoStreamOutput ((bm &&& 2) != 0) ((bm &&& 4) != 0) stg maxO bpf ((bm &&& 32) != 0) fl
          let di := CircularCursor.planDmoInPlaceProcess ((bm &&& 32) != 0) stg fl ((bm &&& 2) != 0) ((bm &&& 4) != 0) bpf
          let dw := CircularCursor.validateDmoWaveFormat (if (bm &&& 1) != 0 then 3 else 1) (if (bm &&& 2) != 0 then 2 else 1) 48000 (if (bm &&& 1) != 0 then 32 else 16) bpf (48000 * bpf) false ((bm &&& 1) != 0)
          (sess, some s!"{boolTo01 cc.valid} {cc.alignedReadOff} {cc.toReadBytes} {dt.code} {boolTo01 dt.commitFormat} {ds.code} {ds.copyBytes} {ds.nextStagedBytes} {ds.outStatus} {boolTo01 ds.discardInPlace} {di.code} {di.frames} {boolTo01 dw}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_b4_residual" =>
      if toks.size == 11 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseInt? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseInt? toks[8]!,
              parseNat? toks[9]!, parseNat? toks[10]! with
        | some bm, some fl, some dfMicro, some freq, some spkId, some prop, some sIdx, some pdUs,
          some dUs, some maxD =>
          let cl := boolTo01 (CircularCursor.validateDsCaptureLockArgs fl ((bm &&& 1) != 0) ((bm &&& 2) != 0) ((bm &&& 4) != 0) ((bm &&& 8) != 0))
          let cs := CircularCursor.composeDsCaptureStatusFlags ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let am := boolTo01 (CircularCursor.validateDsCaptureFxAecMode fl)
          let ast := CircularCursor.resolveDsCaptureFxAecStatus ((bm &&& 1) != 0)
          let eg := boolTo01 (CircularCursor.validateDsEnumeratedGuidSlot fl 16)
          let sos := CircularCursor.computeDsSpeedOfSoundMm dfMicro
          let pr := CircularCursor.computeDsPitchRatioMicro freq 48000
          let mt := boolTo01 (CircularCursor.shouldMuteDs3dAtMaxDist ((bm &&& 4) != 0) dfMicro freq)
          let nc := boolTo01 (CircularCursor.validateDs3dOrientationNonCollinear dfMicro)
          let sv := boolTo01 (CircularCursor.validateEax45SpeakerId spkId)
          let si := CircularCursor.clampEax45SpeakerIdx spkId
          let ps := CircularCursor.resolveEax45PrimarySlot fl
          let fp := boolTo01 (CircularCursor.validateEax45FxPropIndex prop)
          let ms := CircularCursor.clampEax45MaxSends fl
          let pi := CircularCursor.stepDmoProcessInput sIdx ((bm &&& 1) != 0) ((bm &&& 2) != 0) ((bm &&& 4) != 0) ((bm &&& 8) != 0)
          let sz := CircularCursor.computeDmoSizeInfo sIdx ((bm &&& 1) != 0) ((bm &&& 2) != 0) ((bm &&& 4) != 0) fl
          let ist := CircularCursor.computeDmoInputStatus sIdx ((bm &&& 1) != 0) ((bm &&& 8) != 0)
          let clat := CircularCursor.computeDmoCompressorLatencyHns pdUs
          let rd := CircularCursor.computeDmoRingDelayFrames dUs 48000 maxD 65536
          let fb := CircularCursor.clampDmoFeedbackMilli pdUs ((bm &&& 16) != 0)
          (sess, some s!"{cl} {cs} {am} {ast} {eg} {sos} {pr} {mt} {nc} {sv} {si} {ps} {fp} {ms} {pi} {sz.code} {sz.minSize} {sz.align} {ist.code} {ist.flags} {clat} {rd} {fb}")
        | _, _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "ds_b5_final" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some bm, some refs, some ep, some seq, some acc, some st, some now, some pKind, some pId =>
          let acq := CircularCursor.stepDsSessionAcquire refs ((bm &&& 1) != 0)
          let rel := CircularCursor.stepDsSessionRelease refs
          let pt := boolTo01 (CircularCursor.validateDsPoolTransition ((bm &&& 1) != 0) ((bm &&& 2) != 0))
          let ce := boolTo01 (CircularCursor.shouldAcceptCursorSlotState ep seq)
          let pa := CircularCursor.stepPrimaryClockAccum acc st now ((bm &&& 4) != 0)
          let pp := CircularCursor.resolvePrimaryClockOnPlay acc st now ((bm &&& 4) != 0)
          let si := boolTo01 (CircularCursor.validateDmoStreamIndex (refs % 3))
          let ti := CircularCursor.validateDmoSupportedTypeIndex (refs % 3) (ep % 4)
          let ct := CircularCursor.validateDmoCurrentTypeQuery (refs % 3) ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let lk := CircularCursor.stepDmoLock ((bm &&& 8) != 0) refs
          let em := EaxLowering.eaxPropMinPayloadBytes pKind pId
          let ev := boolTo01 (EaxLowering.validateEaxPropPayloadSize pKind pId now)
          (sess, some s!"{boolTo01 acq.ok} {acq.nextRefs} {boolTo01 acq.resetPools} {rel.nextRefs} {boolTo01 rel.callClose} {pt} {ce} {pa} {pp.nextAccumMs} {pp.nextStartMs} {si} {ti} {ct} {boolTo01 lk.shouldEnter} {boolTo01 lk.shouldLeave} {lk.nextDepth} {em} {ev}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "oal_b1_core" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseInt? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some bm, some id, some nVal, some w, some r, some cap, some bpf, some req, some chE =>
          let oid := boolTo01 (OpenAlAndDspBounds.validateOalObjectId id 1 64)
          let gc := OpenAlAndDspBounds.validateOalGenCount nVal 16 ((bm &&& 1) != 0)
          let ar := OpenAlAndDspBounds.stepOalAttachRef id ((bm &&& 2) != 0)
          let db := OpenAlAndDspBounds.validateOalDeleteBuffer id 1 64 (req % 4) ((bm &&& 1) != 0)
          let dr := OpenAlAndDspBounds.validateOalDeleteResource id 1 64 ((bm &&& 1) != 0) ((bm &&& 4) != 0)
          let le := OpenAlAndDspBounds.latchOalError (id % 3) (0xA001 + (req % 5))
          let dopen := OpenAlAndDspBounds.stepOalDeviceOpen ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let cop := boolTo01 (OpenAlAndDspBounds.validateOalCaptureOpen (nVal * 1000) (Int.ofNat req) ((bm &&& 1) != 0) ((bm &&& 2) != 0))
          let cav := OpenAlAndDspBounds.computeOalCaptureAvailableSamples w r cap bpf
          let crd := OpenAlAndDspBounds.stepOalCaptureSamples w r cap bpf req
          let lbOk := boolTo01 (OpenAlAndDspBounds.validateOalLoopbackFormat (nVal * 1000) chE (0x1400 + (id % 9)))
          let adp := OpenAlAndDspBounds.validateOalAdpcmBlockAlign ((bm &&& 8) != 0) (id % 4) req
          (sess, some s!"{oid} {gc} {ar} {db} {dr} {le} {boolTo01 dopen.ok} {boolTo01 dopen.callSessionOpen} {cop} {cav} {boolTo01 crd.ok} {crd.alignedReadOff} {crd.firstLen} {crd.secondLen} {crd.nextReadOff} {lbOk} {boolTo01 adp.valid} {adp.samplesPerBlock} {adp.blockAlign}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "oal_b2_state" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseInt? toks[8]!,
              parseInt? toks[9]! with
        | some bm, some st, some op, some fc, some qi, some ds, some ls, some v1, some v2 =>
          let bda := OpenAlAndDspBounds.validateOalBufferDataArgs v1 v2 ((bm &&& 1) != 0) ((bm &&& 2) != 0) (op % 8)
          let lp := OpenAlAndDspBounds.validateOalLoopPoints (ds % 3) v1 v2 fc
          let dm := OpenAlAndDspBounds.oalMapDistanceModel (if op == 0 then 0 else 0xD000 + op)
          let ss := OpenAlAndDspBounds.stepOalSourceState (0x1011 + (st % 4)) (op % 6) ((bm &&& 4) != 0)
          let sbb := OpenAlAndDspBounds.validateOalSourceBufferBind (0x1011 + (st % 4)) qi 1 64 ((bm &&& 1) != 0)
          let qb := OpenAlAndDspBounds.validateOalQueueBuffers ((bm &&& 8) != 0) (ds % 3) fc qi 128
          let pr := OpenAlAndDspBounds.computeOalProcessedCount ((bm &&& 16) != 0) qi fc ds ls (ds + qi) ((bm &&& 4) != 0) (ds + 2) ls
          let rs := OpenAlAndDspBounds.resolveOalSourceState ((bm &&& 16) != 0) (0x1011 + (st % 4)) ds ls (op % 5)
          let sp := OpenAlAndDspBounds.resolveOalLoopbackLoopSpan ((bm &&& 8) != 0) qi ds fc
          let rp := OpenAlAndDspBounds.stepOalLoopbackReadIndices qi fc
          let lb := OpenAlAndDspBounds.oalLoopbackStep fc qi ds ((bm &&& 1) != 0) (op % 6) ls
          (sess, some s!"{bda} {lp} {boolTo01 dm.valid} {dm.dxcaModel} {ss} {sbb} {qb} {pr} {rs} {sp.startPos} {sp.endPos} {sp.span} {rp.idx0} {rp.idx1} {lb.fifoCount} {lb.queueIdx} {lb.framePos} {boolTo01 lb.seekPending}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "oal_b3_efx" =>
      if toks.size == 7 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseNat? toks[4]!,
              parseInt? toks[5]!, parseInt? toks[6]! with
        | some kind, some effT, some param, some fltT, some valI, some valM =>
          let ss := boolTo01 (OpenAlAndDspBounds.validateOalSourceScalarMilli kind valM)
          let ls := boolTo01 (OpenAlAndDspBounds.validateOalListenerScalarMilli (kind % 3) valM)
          let et := boolTo01 (OpenAlAndDspBounds.validateOalEffectType effT)
          let ei := OpenAlAndDspBounds.validateOalEffectIntParam effT param valI
          let fp := OpenAlAndDspBounds.validateOalFilterParam fltT param valM
          let ag := boolTo01 (OpenAlAndDspBounds.validateOalAuxSlotGainMilli valM)
          (sess, some s!"{ss} {ls} {et} {ei.code} {ei.clampedVal} {fp} {ag}")
        | _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")
    | "oal_b4_residual" =>
      if toks.size == 10 then
        match parseNat? toks[1]!, parseNat? toks[2]!, parseNat? toks[3]!, parseInt? toks[4]!,
              parseNat? toks[5]!, parseNat? toks[6]!, parseNat? toks[7]!, parseNat? toks[8]!,
              parseNat? toks[9]! with
        | some bm, some effT, some param, some valMicro, some n1, some n2, some n3, some n4,
          some op =>
          let ft := boolTo01 (OpenAlAndDspBounds.validateOalFilterType (n1 % 6))
          let bi := boolTo01 (OpenAlAndDspBounds.validateOalBoolInt (Int.ofNat (n1 % 4) - 1))
          let ef := OpenAlAndDspBounds.validateOalEffectFloatParamMicro effT param valMicro
          let dg := OpenAlAndDspBounds.sanitizeOalDedicatedGainMilli valMicro
          let cr := OpenAlAndDspBounds.stepOalCaptureRunState ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let cf := OpenAlAndDspBounds.mapOalCaptureFormat n2
          let lr := boolTo01 (OpenAlAndDspBounds.validateOalLoopbackRenderArgs n3 (n1 % 10))
          let la := OpenAlAndDspBounds.stepOalLoopbackAdvance n1 n2 n3 (n3 + n4) ((bm &&& 4) != 0)
          let dp := OpenAlAndDspBounds.stepOalDevicePause ((bm &&& 1) != 0) ((bm &&& 2) != 0)
          let lc := boolTo01 (OpenAlAndDspBounds.validateOalLoopbackContextAttrs ((bm &&& 1) != 0) ((bm &&& 2) != 0) ((bm &&& 4) != 0) (Int.ofNat n2) (0x1500 + (n1 % 8)) (0x1400 + (n1 % 8)))
          let sb := OpenAlAndDspBounds.validateOalSourceBufferBindStream (0x1011 + (op % 4)) (n1 % 70) 1 64 ((bm &&& 1) != 0) ((bm &&& 8) != 0) (n4 % 4)
          let sk := OpenAlAndDspBounds.validateOalSeekTarget ((bm &&& 1) != 0) n1 n4
          let q32 := OpenAlAndDspBounds.packOalSoftLatencyQ32 n1 n2
          let mv := OpenAlAndDspBounds.validateOalMaxVoices n1 64
          let ab := boolTo01 (OpenAlAndDspBounds.validateOalAdpcmDecodedBytes (n3 * 100000))
          let qs := OpenAlAndDspBounds.stepOalQueueShadow (op % 7) (n1 % 32) n2 n3 ((bm &&& 1) != 0) n4 ((bm &&& 2) != 0) (n4 % 5)
          let es := OpenAlAndDspBounds.validateOalEax45SlotSubOp (op % 6) ((bm &&& 1) != 0) ((bm &&& 2) != 0) (Int.ofNat (n1 % 4) - 1)
          let fr := boolTo01 (OpenAlAndDspBounds.shouldForceReattachEaxSlot (n1 % 3) ((bm &&& 1) != 0))
          let sp := OpenAlAndDspBounds.computeOalEaxSendProductMilli n1 n2
          let gk := OpenAlAndDspBounds.resolveOalEffectGuidKind (n1 % 16)
          let eb := boolTo01 (OpenAlAndDspBounds.shouldEmitOalBatch ((bm &&& 1) != 0))
          let bc := OpenAlAndDspBounds.validateOalBatchCount (Int.ofNat (n1 % 5) - 1) ((bm &&& 2) != 0)
          (sess, some s!"{ft} {bi} {ef} {dg} {boolTo01 cr.shouldEmit} {boolTo01 cr.nextRunning} {cf} {lr} {boolTo01 la.wrapped} {boolTo01 la.reachedEnd} {la.nextPosMilli} {boolTo01 dp.shouldTransition} {boolTo01 dp.nextPaused} {lc} {sb} {sk} {q32} {mv} {ab} {qs.fifoCount} {qs.nextSeq} {qs.unqueuedTotal} {boolTo01 qs.optimisticStop} {qs.optimisticStopSeq} {boolTo01 qs.unixQueueCleared} {es} {fr} {sp} {gk} {eb} {bc}")
        | _, _, _, _, _, _, _, _, _ => (sess, some "error bad_args")
      else (sess, some "error bad_args")

    | _ => (sess, some unhandledSentinel)

end DxcaCore.Oracle
