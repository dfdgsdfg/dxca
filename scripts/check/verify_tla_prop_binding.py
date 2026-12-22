#!/usr/bin/env python3
"""Replay TLC counterexample traces against C++ protocol models via libdxca_ephyra_protocol."""

from __future__ import annotations

import argparse
import ctypes as ct
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
TLA_DIR = REPO_ROOT / "formal" / "tla"
DEFAULT_LIB = (
    REPO_ROOT / "build-ephyra" / "tests" / "verification" / "fuzz" / "libdxca_ephyra_protocol.dylib"
)
DEFAULT_LEAN_ORACLE = (
    REPO_ROOT / "formal" / "lean" / ".lake" / "build" / "bin" / "dxca-core-lean-oracle"
)

ACTION_RE = re.compile(r"^State \d+:\s*<([A-Za-z0-9_]+)\b(?:\((\d+)\))?")

RING_ACTIONS = {
    "ProdWrite": 0,
    "ProdCheckDoorbell": 1,
    "ConsConsume": 2,
    "ConsTrySleep": 3,
    "ConsSetSleep": 4,
    "ConsRecheck": 5,
    "ConsWake": 6,
}

EPOCH_ACTIONS = {
    "StartRender": 0,
    "FinishRender": 1,
    "RetireSlab": 2,
    "ReclaimSlab": 3,
}

CURSOR_ACTIONS = {
    "AdvancePlay": 0,
    "BeginSafeLock": 1,
    "BeginUnsafeOverlapLock": 2,
    "EndLock": 3,
}

CAPTURE_ACTIONS = {
    "ProduceChunk": 0,
    "ConsumeChunk": 1,
}

WASAPI_ACTIONS = {
    "StartStream": 0,
    "StopStream": 1,
    "RewindStream": 2,
    "WriteFrames": 3,
    "AdvancePlay": 4,
    "ConsumeEvent": 5,
}

ASIO_ACTIONS = {
    "CreateBuffers": 0,
    "StartPump": 1,
    "BeginBufferSwitch": 2,
    "EndBufferSwitch": 3,
    "StopPump": 4,
    "DisposeBuffers": 5,
    "FinishDispose": 6,
}

MIDI_ACTIONS = {
    "StartMidi": 0,
    "StopMidi": 1,
    "ResetMidi": 2,
    "IngestShort": 3,
    "IngestSysExStart": 4,
    "IngestSysExEnd": 5,
    "PollEvent": 6,
}

XA2_ACTIONS = {
    "SubmitBuffer": 0,
    "FlushBuffers": 1,
    "RouteToSubmix": 2,
    "RouteToMaster": 3,
    "ProcessTick": 4,
    "DestroySubmix": 5,
    "DestroySource": 6,
}

EMBEDDED_TRACES = {
    "ring_lost_wakeup": [
        "State 1: <Initial predicate>",
        "State 2: <ConsTrySleep line 45>",
        "State 3: <ProdWrite line 25>",
        "State 4: <ProdCheckDoorbell line 33>",
        "State 5: <ConsSetSleep line 51>",
    ],
    "epoch_early_reclaim": [
        "State 1: <Initial predicate>",
        "State 2: <StartRender line 26>",
        "State 3: <RetireSlab line 40>",
        "State 4: <ReclaimSlab line 48>",
    ],
    "cursor_overlap": [
        "State 1: <Initial predicate>",
        "State 2: <BeginUnsafeOverlapLock line 44>",
    ],
    "capture_overrun": [
        "State 1: <Initial predicate>",
        "State 2: <ProduceChunk(4) line 24>",
        "State 3: <ProduceChunk(1) line 24>",
    ],
    "hotswitch_stale_rate": [
        "State 1: <Initial predicate>",
        "State 2: <EnterCallback line 26>",
        "State 3: <RequestSwitch(44100) line 38>",
    ],
    "wasapi_padding_overflow": [
        "State 1: <Initial predicate>",
        "State 2: <WriteFrames line 35>",
        "State 3: <WriteFrames line 35>",
        "State 4: <WriteFrames line 35>",
    ],
    "asio_switch_race": [
        "State 1: <Initial predicate>",
        "State 2: <CreateBuffers line 25>",
        "State 3: <StartPump line 32>",
        "State 4: <BeginBufferSwitch line 39>",
        "State 5: <DisposeBuffers line 60>",
    ],
    "midi_fifo_overflow": [
        "State 1: <Initial predicate>",
        "State 2: <StartMidi line 24>",
        "State 3: <IngestShort line 38>",
        "State 4: <IngestShort line 38>",
        "State 5: <IngestShort line 38>",
    ],
    "xa2_dag_violation": [
        "State 1: <Initial predicate>",
        "State 2: <RouteToSubmix line 37>",
        "State 3: <DestroySubmix line 55>",
    ],
}


class DxcaEphyraRunResult(ct.Structure):
    _fields_ = [
        ("ok", ct.c_uint32),
        ("violationCode", ct.c_uint32),
        ("failStep", ct.c_uint32),
        ("stepsExecuted", ct.c_uint32),
        ("doorbellWakes", ct.c_uint32),
        ("packetsSent", ct.c_uint32),
        ("peakPendingSlabs", ct.c_uint32),
        ("completedEpoch", ct.c_uint32),
        ("cursorWraps", ct.c_uint32),
        ("safeLockCommits", ct.c_uint32),
        ("rejectedOverlapLocks", ct.c_uint32),
        ("playCursorBytes", ct.c_uint32),
        ("captureOverruns", ct.c_uint32),
        ("hotSwitchReconfigs", ct.c_uint32),
        ("wasapiEventsSignaled", ct.c_uint32),
        ("asioBufferSwitches", ct.c_uint32),
        ("midiEventsDropped", ct.c_uint32),
        ("xa2BuffersProcessed", ct.c_uint32),
        ("captureWriteOffset", ct.c_uint32),
        ("captureReadOffset", ct.c_uint32),
    ]


def parse_tlc_actions_with_args(lines: list[str], mapping: dict[str, int]) -> list[tuple[int, int | None]]:
    actions: list[tuple[int, int | None]] = []
    for line in lines:
        match = ACTION_RE.match(line.strip())
        if not match:
            continue
        name = match.group(1)
        if name in mapping:
            arg = int(match.group(2)) if match.group(2) is not None else None
            actions.append((mapping[name], arg))
    return actions


def parse_tlc_actions(lines: list[str], mapping: dict[str, int]) -> list[int]:
    return [op for op, _ in parse_tlc_actions_with_args(lines, mapping)]


def parse_hotswitch_actions(lines: list[str]) -> list[int]:
    actions: list[int] = []
    for line in lines:
        match = ACTION_RE.match(line.strip())
        if not match:
            continue
        name = match.group(1)
        arg = int(match.group(2)) if match.group(2) is not None else None
        if name == "EnterCallback":
            actions.append(0)
        elif name == "ExitCallback":
            actions.append(1)
        elif name == "RequestSwitch":
            if arg == 96000:
                actions.append(3)
            elif arg == 48000:
                actions.append(4)
            else:
                actions.append(2)
        elif name == "PauseForSwitch":
            actions.append(5)
        elif name == "CompleteSwitchBarrier":
            actions.append(6)
    return actions


def capture_tlc_trace(model: str, cfg: str, jar_path: Path | None) -> list[str]:
    tla_gen_dir = TLA_DIR / "generated"
    env = os.environ.copy()
    env["TLA_LIBRARY"] = str(tla_gen_dir)
    if shutil.which("tlc"):
        cmd = ["tlc"]
    elif jar_path is not None and jar_path.is_file():
        cmd = ["java", f"-DTLA-Library={tla_gen_dir}", "-cp", str(jar_path), "tlc2.TLC"]
    else:
        raise RuntimeError("neither tlc nor tla2tools.jar available")

    with tempfile.TemporaryDirectory(prefix="dxca-tla-bind-") as meta:
        proc = subprocess.run(
            [*cmd, "-cleanup", "-workers", "2", "-metadir", meta, "-config", cfg, f"{model}.tla"],
            cwd=TLA_DIR,
            env=env,
            text=True,
            capture_output=True,
            check=False,
        )
        if proc.returncode == 0:
            raise RuntimeError(f"expected counterexample for {cfg}, but TLC succeeded")
        return proc.stdout.splitlines() + proc.stderr.splitlines()


def ensure_tla_jar(temp_dir: Path) -> Path | None:
    if shutil.which("tlc"):
        return None
    env_jar = os.environ.get("TLA2TOOLS_JAR")
    if env_jar and Path(env_jar).is_file():
        return Path(env_jar)
    toolbox_jar = Path("/Applications/TLA+ Toolbox.app/Contents/Eclipse/tla2tools.jar")
    if toolbox_jar.is_file():
        return toolbox_jar
    jar_path = temp_dir / "tla2tools.jar"
    url = "https://github.com/tlaplus/tlaplus/releases/latest/download/tla2tools.jar"
    urllib.request.urlretrieve(url, jar_path)
    return jar_path


def load_protocol_lib(lib_path: Path) -> ct.CDLL:
    lib = ct.CDLL(str(lib_path))
    lib.dxca_ephyra_ring_run_trace.argtypes = [
        ct.c_uint32,
        ct.c_uint8,
        ct.POINTER(ct.c_uint8),
        ct.c_uint32,
        ct.POINTER(DxcaEphyraRunResult),
    ]
    lib.dxca_ephyra_ring_run_trace.restype = ct.c_int32

    lib.dxca_ephyra_epoch_run_trace.argtypes = [
        ct.c_uint32,
        ct.c_uint8,
        ct.c_uint8,
        ct.POINTER(ct.c_uint8),
        ct.c_uint32,
        ct.POINTER(DxcaEphyraRunResult),
    ]
    lib.dxca_ephyra_epoch_run_trace.restype = ct.c_int32

    lib.dxca_ephyra_cursor_run_trace.argtypes = [
        ct.c_uint32,
        ct.c_uint32,
        ct.c_uint8,
        ct.POINTER(ct.c_uint8),
        ct.POINTER(ct.c_uint32),
        ct.c_uint32,
        ct.POINTER(DxcaEphyraRunResult),
    ]
    lib.dxca_ephyra_cursor_run_trace.restype = ct.c_int32

    lib.dxca_ephyra_capture_run_trace.argtypes = [
        ct.c_uint32,
        ct.c_uint32,
        ct.c_uint8,
        ct.POINTER(ct.c_uint8),
        ct.POINTER(ct.c_uint32),
        ct.c_uint32,
        ct.POINTER(DxcaEphyraRunResult),
    ]
    lib.dxca_ephyra_capture_run_trace.restype = ct.c_int32

    lib.dxca_ephyra_hotswitch_run_trace.argtypes = [
        ct.c_uint32,
        ct.c_uint8,
        ct.POINTER(ct.c_uint8),
        ct.c_uint32,
        ct.POINTER(DxcaEphyraRunResult),
    ]
    lib.dxca_ephyra_hotswitch_run_trace.restype = ct.c_int32

    lib.dxca_ephyra_wasapi_run_trace.argtypes = [
        ct.c_uint32,
        ct.c_uint32,
        ct.c_uint8,
        ct.POINTER(ct.c_uint8),
        ct.c_uint32,
        ct.POINTER(DxcaEphyraRunResult),
    ]
    lib.dxca_ephyra_wasapi_run_trace.restype = ct.c_int32

    lib.dxca_ephyra_asio_run_trace.argtypes = [
        ct.c_uint32,
        ct.c_uint8,
        ct.POINTER(ct.c_uint8),
        ct.c_uint32,
        ct.POINTER(DxcaEphyraRunResult),
    ]
    lib.dxca_ephyra_asio_run_trace.restype = ct.c_int32

    lib.dxca_ephyra_midi_in_run_trace.argtypes = [
        ct.c_uint32,
        ct.c_uint32,
        ct.c_uint8,
        ct.POINTER(ct.c_uint8),
        ct.c_uint32,
        ct.POINTER(DxcaEphyraRunResult),
    ]
    lib.dxca_ephyra_midi_in_run_trace.restype = ct.c_int32

    lib.dxca_ephyra_xaudio2_run_trace.argtypes = [
        ct.c_uint32,
        ct.c_uint32,
        ct.c_uint8,
        ct.POINTER(ct.c_uint8),
        ct.c_uint32,
        ct.POINTER(DxcaEphyraRunResult),
    ]
    lib.dxca_ephyra_xaudio2_run_trace.restype = ct.c_int32
    return lib


def replay_and_verify(lib: ct.CDLL, traces: dict[str, list[str]]) -> None:
    ring_seq = parse_tlc_actions(traces["ring_lost_wakeup"], RING_ACTIONS)
    assert ring_seq, "parsed empty ring counterexample sequence"
    ring_buf = (ct.c_uint8 * len(ring_seq))(*ring_seq)
    safe_res = DxcaEphyraRunResult()
    mut_res = DxcaEphyraRunResult()
    assert lib.dxca_ephyra_ring_run_trace(2, 0, ring_buf, len(ring_seq), ct.byref(safe_res)) == 0
    assert safe_res.ok == 1, f"safe ControlRingModel failed on trace: {ring_seq}"
    assert lib.dxca_ephyra_ring_run_trace(2, 1, ring_buf, len(ring_seq), ct.byref(mut_res)) == 0
    assert mut_res.ok == 0 and mut_res.violationCode == 2, (
        f"mutant ControlRingModel did not report VIOL_LOST_WAKEUP: {mut_res.violationCode}"
    )

    epoch_seq = parse_tlc_actions(traces["epoch_early_reclaim"], EPOCH_ACTIONS)
    assert epoch_seq, "parsed empty epoch counterexample sequence"
    epoch_buf = (ct.c_uint8 * len(epoch_seq))(*epoch_seq)
    assert lib.dxca_ephyra_epoch_run_trace(4, 0, 0, epoch_buf, len(epoch_seq), ct.byref(safe_res)) == 0
    assert safe_res.ok == 1, f"safe EpochLifetimeModel failed on trace: {epoch_seq}"
    assert lib.dxca_ephyra_epoch_run_trace(4, 1, 0, epoch_buf, len(epoch_seq), ct.byref(mut_res)) == 0
    assert mut_res.ok == 0 and mut_res.violationCode == 3, (
        f"mutant EpochLifetimeModel did not report VIOL_USE_AFTER_FREE: {mut_res.violationCode}"
    )

    cursor_seq = parse_tlc_actions(traces["cursor_overlap"], CURSOR_ACTIONS)
    assert cursor_seq, "parsed empty cursor counterexample sequence"
    cursor_buf = (ct.c_uint8 * len(cursor_seq))(*cursor_seq)
    cursor_args = (ct.c_uint32 * len(cursor_seq))(*([1] * len(cursor_seq)))
    assert lib.dxca_ephyra_cursor_run_trace(4, 1, 0, cursor_buf, cursor_args, len(cursor_seq), ct.byref(safe_res)) == 0
    assert safe_res.ok == 1, f"safe CircularCursorModel failed on trace: {cursor_seq}"
    assert lib.dxca_ephyra_cursor_run_trace(4, 1, 1, cursor_buf, cursor_args, len(cursor_seq), ct.byref(mut_res)) == 0
    assert mut_res.ok == 0 and mut_res.violationCode == 4, (
        f"mutant CircularCursorModel did not report VIOL_CURSOR_OVERLAP: {mut_res.violationCode}"
    )

    cap_pairs = parse_tlc_actions_with_args(traces["capture_overrun"], CAPTURE_ACTIONS)
    assert cap_pairs, "parsed empty capture counterexample sequence"
    cap_ops = (ct.c_uint8 * len(cap_pairs))(*[op for op, _ in cap_pairs])
    cap_args = (ct.c_uint32 * len(cap_pairs))(*[arg if arg is not None else 4 for _, arg in cap_pairs])
    assert lib.dxca_ephyra_capture_run_trace(4, 8, 0, cap_ops, cap_args, len(cap_pairs), ct.byref(safe_res)) == 0
    assert safe_res.ok == 1, f"safe CaptureRingModel failed on trace: {cap_pairs}"
    assert safe_res.captureWriteOffset == 4 and safe_res.captureReadOffset == 0 and safe_res.captureOverruns == 1, (
        f"safe CaptureRingModel did not enforce exact drop-newest end state w=4,r=0,ov=1 "
        f"(got w={safe_res.captureWriteOffset}, r={safe_res.captureReadOffset}, ov={safe_res.captureOverruns})"
    )
    assert lib.dxca_ephyra_capture_run_trace(4, 8, 1, cap_ops, cap_args, len(cap_pairs), ct.byref(mut_res)) == 0
    assert mut_res.ok == 0 and mut_res.violationCode == 5, (
        f"mutant CaptureRingModel did not report VIOL_CAPTURE_OVERFLOW: {mut_res.violationCode}"
    )

    hs_seq = parse_hotswitch_actions(traces["hotswitch_stale_rate"])
    assert hs_seq, "parsed empty hot-switch counterexample sequence"
    hs_buf = (ct.c_uint8 * len(hs_seq))(*hs_seq)
    assert lib.dxca_ephyra_hotswitch_run_trace(2, 0, hs_buf, len(hs_seq), ct.byref(safe_res)) == 0
    assert safe_res.ok == 1, f"safe HotSwitchModel failed on trace: {hs_seq}"
    assert lib.dxca_ephyra_hotswitch_run_trace(2, 1, hs_buf, len(hs_seq), ct.byref(mut_res)) == 0
    assert mut_res.ok == 0 and mut_res.violationCode == 6, (
        f"mutant HotSwitchModel did not report VIOL_STALE_RATE_MIX: {mut_res.violationCode}"
    )

    wasapi_seq = parse_tlc_actions(traces["wasapi_padding_overflow"], WASAPI_ACTIONS)
    assert wasapi_seq, "parsed empty wasapi counterexample sequence"
    wasapi_buf = (ct.c_uint8 * len(wasapi_seq))(*wasapi_seq)
    assert lib.dxca_ephyra_wasapi_run_trace(2, 4, 0, wasapi_buf, len(wasapi_seq), ct.byref(safe_res)) == 0
    assert safe_res.ok == 1, f"safe WasapiEventRingModel failed on trace: {wasapi_seq}"
    assert lib.dxca_ephyra_wasapi_run_trace(2, 4, 1, wasapi_buf, len(wasapi_seq), ct.byref(mut_res)) == 0
    assert mut_res.ok == 0 and mut_res.violationCode == 7, (
        f"mutant WasapiEventRingModel did not report VIOL_WASAPI_PADDING: {mut_res.violationCode}"
    )

    asio_seq = parse_tlc_actions(traces["asio_switch_race"], ASIO_ACTIONS)
    assert asio_seq, "parsed empty asio counterexample sequence"
    asio_buf = (ct.c_uint8 * len(asio_seq))(*asio_seq)
    assert lib.dxca_ephyra_asio_run_trace(2, 0, asio_buf, len(asio_seq), ct.byref(safe_res)) == 0
    assert safe_res.ok == 1, f"safe AsioPumpModel failed on trace: {asio_seq}"
    assert lib.dxca_ephyra_asio_run_trace(2, 1, asio_buf, len(asio_seq), ct.byref(mut_res)) == 0
    assert mut_res.ok == 0 and mut_res.violationCode == 8, (
        f"mutant AsioPumpModel did not report VIOL_ASIO_DISPOSE_RACE: {mut_res.violationCode}"
    )

    midi_seq = parse_tlc_actions(traces["midi_fifo_overflow"], MIDI_ACTIONS)
    assert midi_seq, "parsed empty midi counterexample sequence"
    midi_buf = (ct.c_uint8 * len(midi_seq))(*midi_seq)
    assert lib.dxca_ephyra_midi_in_run_trace(2, 4, 0, midi_buf, len(midi_seq), ct.byref(safe_res)) == 0
    assert safe_res.ok == 1, f"safe MidiInFifoModel failed on trace: {midi_seq}"
    assert lib.dxca_ephyra_midi_in_run_trace(2, 4, 1, midi_buf, len(midi_seq), ct.byref(mut_res)) == 0
    assert mut_res.ok == 0 and mut_res.violationCode == 9, (
        f"mutant MidiInFifoModel did not report VIOL_MIDI_FIFO_OVERFLOW: {mut_res.violationCode}"
    )

    xa2_seq = parse_tlc_actions(traces["xa2_dag_violation"], XA2_ACTIONS)
    assert xa2_seq, "parsed empty xaudio2 counterexample sequence"
    xa2_buf = (ct.c_uint8 * len(xa2_seq))(*xa2_seq)
    assert lib.dxca_ephyra_xaudio2_run_trace(2, 2, 0, xa2_buf, len(xa2_seq), ct.byref(safe_res)) == 0
    assert safe_res.ok == 1, f"safe XAudio2GraphModel failed on trace: {xa2_seq}"
    assert lib.dxca_ephyra_xaudio2_run_trace(2, 2, 1, xa2_buf, len(xa2_seq), ct.byref(mut_res)) == 0
    assert mut_res.ok == 0 and mut_res.violationCode == 10, (
        f"mutant XAudio2GraphModel did not report VIOL_XA2_DANGLING_SEND: {mut_res.violationCode}"
    )


class LeanOracleProcess:
    def __init__(self, oracle_path: Path) -> None:
        self._proc = subprocess.Popen(
            [str(oracle_path)],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,
        )
        assert self.query("ping") == "pong", "Lean oracle failed ping handshake"

    def query(self, cmd: str) -> str:
        assert self._proc.stdin is not None and self._proc.stdout is not None
        self._proc.stdin.write(cmd + "\n")
        self._proc.stdin.flush()
        line = self._proc.stdout.readline()
        if not line:
            raise RuntimeError(f"Lean oracle EOF on command: {cmd}")
        return line.strip()

    def close(self) -> None:
        try:
            if self._proc.stdin is not None:
                self._proc.stdin.write("quit\n")
                self._proc.stdin.flush()
                self._proc.stdin.close()
        finally:
            self._proc.wait(timeout=5)


def replay_and_verify_lean(oracle_path: Path, traces: dict[str, list[str]]) -> None:
    """Replay all 9 TLA+ counterexample traces against dxca-core-lean-oracle (R-VERIF-4.1)."""
    oracle = LeanOracleProcess(oracle_path)
    try:
        # 1. SharedControlRing: safe Lean model transitions to recheck (2), never sleeping (3) on lost-wakeup trace.
        ring_cmds = {
            0: "ctrl_prod_write",
            1: "ctrl_prod_check",
            2: "ctrl_cons_consume",
            3: "ctrl_cons_trysleep",
            4: "ctrl_cons_setsleep",
            5: "ctrl_cons_recheck",
            6: "ctrl_cons_wake",
        }
        ring_seq = parse_tlc_actions(traces["ring_lost_wakeup"], RING_ACTIONS)
        assert oracle.query("ctrl_init 2").startswith("ok ")
        last = ""
        for op in ring_seq:
            last = oracle.query(ring_cmds[op])
            assert last.startswith("ok "), f"Lean ControlRing rejected valid step {op}: {last}"
        toks = last.split()
        # fmtCtrl: tag writePos readPos doorbell prodPc consPc doorbellWakes packetsSent
        assert int(toks[5]) != 3, f"Lean ControlRing entered asleep with pending write: {last}"
        recheck = oracle.query("ctrl_cons_recheck")
        assert recheck.startswith("ok ") and int(recheck.split()[5]) == 0, (
            f"Lean ControlRing recheck did not abort sleep back to running: {recheck}"
        )

        # 2. AudioEpochLifetime: safe Lean model refuses early reclaim while slab retiredEpoch >= completedEpoch.
        ep_cmds = {0: "ep_start", 1: "ep_finish", 2: "ep_retire", 3: "ep_reclaim"}
        epoch_seq = parse_tlc_actions(traces["epoch_early_reclaim"], EPOCH_ACTIONS)
        assert oracle.query("ep_init 4").startswith("ok ")
        rejected = False
        for op in epoch_seq:
            resp = oracle.query(ep_cmds[op])
            if op == 3 and resp.startswith("err "):
                rejected = True
        assert rejected, f"Lean EpochLifetime did not reject early reclaim on trace {epoch_seq}"

        # 3. AudioCircularCursor: safe Lean model rejects forced overlap lock on playPos.
        cursor_seq = parse_tlc_actions(traces["cursor_overlap"], CURSOR_ACTIONS)
        assert oracle.query("cur_init 4 1").startswith("ok ")
        rejected = False
        for op in cursor_seq:
            if op == 0:
                resp = oracle.query("cur_advance")
            elif op == 1:
                resp = oracle.query("cur_lock 1 0")
            elif op == 2:
                resp = oracle.query("cur_lock 1 1")
                if resp.startswith("err "):
                    rejected = True
            else:
                resp = oracle.query("cur_unlock")
        assert rejected, f"Lean CircularCursor did not reject overlap lock on trace {cursor_seq}"

        # 4. SharedCaptureRing: safe Lean model uses drop-newest to preserve unread bytes
        # (readOffset stays 0, writeOffset <= cap, overrunCount >= 1).
        cap_pairs = parse_tlc_actions_with_args(traces["capture_overrun"], CAPTURE_ACTIONS)
        assert oracle.query("cap_init 4 8").startswith("ok ")
        last = ""
        for op, arg in cap_pairs:
            sz = arg if arg is not None else 4
            last = oracle.query(f"cap_prod {sz}" if op == 0 else f"cap_cons {sz}")
            assert last.startswith("ok "), f"Lean CaptureRing unexpected err on {op}({sz}): {last}"
        # fmtCap: tag writeOffset readOffset overrunCount producedBytes
        c_toks = last.split()
        w_off, r_off, overruns = int(c_toks[1]), int(c_toks[2]), int(c_toks[3])
        assert w_off == 4 and r_off == 0 and overruns == 1, (
            f"Lean CaptureRing did not enforce exact drop-newest end state w=4,r=0,ov=1: {last}"
        )

        # 5. AudioHotSwitch: safe Lean model keeps configuredRate unchanged while inCallback == 1.
        hs_seq = parse_hotswitch_actions(traces["hotswitch_stale_rate"])
        assert oracle.query("hs_init 2 48000").startswith("ok ")
        last = ""
        for op in hs_seq:
            cmd = {
                0: "hs_enter",
                1: "hs_exit",
                2: "hs_req 44100",
                3: "hs_req 96000",
                4: "hs_req 48000",
                5: "hs_pause",
                6: "hs_complete",
            }[op]
            last = oracle.query(cmd)
        # fmtHs: tag unitRunning configuredRate pendingRate reconfigCount lastMixedRate inCallback
        hs_toks = last.split()
        assert int(hs_toks[6]) == 1 and int(hs_toks[2]) == 48000, (
            f"Lean HotSwitch mutated configuredRate while inCallback: {last}"
        )

        # 6. WasapiEventRing: safe Lean model refuses write once padding reaches buffer capacity.
        wasapi_cmds = {
            0: "wasapi_start",
            1: "wasapi_stop",
            2: "wasapi_rewind",
            3: "wasapi_write",
            4: "wasapi_play",
            5: "wasapi_consume",
        }
        wasapi_seq = parse_tlc_actions(traces["wasapi_padding_overflow"], WASAPI_ACTIONS)
        assert oracle.query("wasapi_init 2 4").startswith("ok ")
        rejected = False
        for op in wasapi_seq:
            resp = oracle.query(wasapi_cmds[op])
            if resp.startswith("err "):
                rejected = True
        assert rejected, f"Lean WasapiEventRing did not reject padding overflow on trace {wasapi_seq}"

        # 7. AsioDoubleBufferPump: safe Lean model refuses dispose while host is in bufferSwitch.
        asio_cmds = {
            0: "asio_create",
            1: "asio_start",
            2: "asio_begin",
            3: "asio_end",
            4: "asio_stop",
            5: "asio_dispose",
            6: "asio_finish",
        }
        asio_seq = parse_tlc_actions(traces["asio_switch_race"], ASIO_ACTIONS)
        assert oracle.query("asio_init 2").startswith("ok ")
        rejected = False
        for op in asio_seq:
            resp = oracle.query(asio_cmds[op])
            if op == 5 and resp.startswith("err "):
                rejected = True
        assert rejected, f"Lean AsioPump did not reject dispose during bufferSwitch: {asio_seq}"

        # 8. MidiInFifo: safe Lean model bounds queueLen <= maxQueue and accounts droppedCount >= 1.
        midi_cmds = {
            0: "midi_start",
            1: "midi_stop",
            2: "midi_reset",
            3: "midi_short",
            4: "midi_sysex_start",
            5: "midi_sysex_end",
            6: "midi_poll",
        }
        midi_seq = parse_tlc_actions(traces["midi_fifo_overflow"], MIDI_ACTIONS)
        assert oracle.query("midi_init 2 4").startswith("ok ")
        last = ""
        for op in midi_seq:
            last = oracle.query(midi_cmds[op])
            assert last.startswith("ok "), f"Lean MidiInFifo unexpected err on step {op}: {last}"
        # fmtMidi: tag started queueLen inSysEx droppedCount totalIngested
        m_toks = last.split()
        assert int(m_toks[2]) <= 2 and int(m_toks[4]) >= 1, (
            f"Lean MidiInFifo did not enforce QueueBounded + drop accounting: {last}"
        )

        # 9. XAudio2VoiceGraph: safe Lean model refuses destroying submix while source routes to it.
        xa2_cmds = {
            0: "xa2_submit",
            1: "xa2_flush",
            2: "xa2_to_submix",
            3: "xa2_to_master",
            4: "xa2_tick",
            5: "xa2_destroy_submix",
            6: "xa2_destroy_source",
        }
        xa2_seq = parse_tlc_actions(traces["xa2_dag_violation"], XA2_ACTIONS)
        assert oracle.query("xa2_init 2 2").startswith("ok ")
        rejected = False
        for op in xa2_seq:
            resp = oracle.query(xa2_cmds[op])
            if op == 5 and resp.startswith("err "):
                rejected = True
        assert rejected, f"Lean XAudio2Graph did not reject dangling submix destroy: {xa2_seq}"
    finally:
        oracle.close()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lib", type=Path, help="Path to libdxca_ephyra_protocol.dylib (auto-discovered if omitted)")
    parser.add_argument(
        "--lean-oracle",
        type=Path,
        help="Path to dxca-core-lean-oracle binary (auto-discovered if omitted)",
    )
    parser.add_argument("--offline-traces", action="store_true", help="Use embedded canonical TLC traces")
    parser.add_argument("--allow-missing-lib", action="store_true")
    parser.add_argument("--allow-missing-lean", action="store_true")
    parser.add_argument(
        "--strict",
        action="store_true",
        help="CI strict mode (R-VERIF-5.6): fail if either libdxca_ephyra_protocol or dxca-core-lean-oracle is missing",
    )
    args = parser.parse_args(argv)

    if args.strict:
        args.allow_missing_lib = False
        args.allow_missing_lean = False

    # Always validate trace parser against embedded canonical traces.
    assert parse_tlc_actions(EMBEDDED_TRACES["ring_lost_wakeup"], RING_ACTIONS) == [3, 0, 1, 4]
    assert parse_tlc_actions(EMBEDDED_TRACES["epoch_early_reclaim"], EPOCH_ACTIONS) == [0, 2, 3]
    assert parse_tlc_actions(EMBEDDED_TRACES["cursor_overlap"], CURSOR_ACTIONS) == [2]
    assert parse_tlc_actions_with_args(EMBEDDED_TRACES["capture_overrun"], CAPTURE_ACTIONS) == [(0, 4), (0, 1)]
    assert parse_hotswitch_actions(EMBEDDED_TRACES["hotswitch_stale_rate"]) == [0, 2]
    assert parse_tlc_actions(EMBEDDED_TRACES["wasapi_padding_overflow"], WASAPI_ACTIONS) == [3, 3, 3]
    assert parse_tlc_actions(EMBEDDED_TRACES["asio_switch_race"], ASIO_ACTIONS) == [0, 1, 2, 5]
    assert parse_tlc_actions(EMBEDDED_TRACES["midi_fifo_overflow"], MIDI_ACTIONS) == [0, 3, 3, 3]
    assert parse_tlc_actions(EMBEDDED_TRACES["xa2_dag_violation"], XA2_ACTIONS) == [2, 5]

    if args.strict and args.lib is None and (REPO_ROOT / "build-ephyra" / "build.ninja").is_file():
        rebuild = subprocess.run(
            ["meson", "compile", "-C", str(REPO_ROOT / "build-ephyra")],
            cwd=REPO_ROOT,
            text=True,
            capture_output=True,
            check=False,
        )
        if rebuild.returncode != 0:
            print(
                f"verify_tla_prop_binding: failed to refresh build-ephyra:\n{rebuild.stdout}\n{rebuild.stderr}",
                file=sys.stderr,
            )
            return 1

    lib_path = args.lib if args.lib is not None else (DEFAULT_LIB if DEFAULT_LIB.is_file() else None)
    lean_path = (
        args.lean_oracle
        if args.lean_oracle is not None
        else (DEFAULT_LEAN_ORACLE if DEFAULT_LEAN_ORACLE.is_file() else None)
    )

    have_lib = lib_path is not None and lib_path.is_file()
    have_lean = lean_path is not None and lean_path.is_file()
    if not have_lib and not args.allow_missing_lib:
        print(f"verify_tla_prop_binding: missing dylib {lib_path or DEFAULT_LIB}", file=sys.stderr)
        return 1
    if not have_lean and not args.allow_missing_lean:
        print(f"verify_tla_prop_binding: missing Lean oracle {lean_path or DEFAULT_LEAN_ORACLE}", file=sys.stderr)
        return 1
    if not have_lib and not have_lean:
        print("TLA<->C++<->Lean binding self-test ok (neither ephyra dylib nor Lean oracle built)")
        return 0

    if args.offline_traces:
        traces = EMBEDDED_TRACES
    else:
        with tempfile.TemporaryDirectory(prefix="dxca-tla-jar-") as tmp:
            jar = ensure_tla_jar(Path(tmp))
            traces = {
                "ring_lost_wakeup": capture_tlc_trace(
                    "SharedControlRing", "SharedControlRing.lost-wakeup.counterexample.cfg", jar
                ),
                "epoch_early_reclaim": capture_tlc_trace(
                    "AudioEpochLifetime", "AudioEpochLifetime.early-reclaim.counterexample.cfg", jar
                ),
                "cursor_overlap": capture_tlc_trace(
                    "AudioCircularCursor", "AudioCircularCursor.overlap.counterexample.cfg", jar
                ),
                "capture_overrun": capture_tlc_trace(
                    "SharedCaptureRing", "SharedCaptureRing.overrun-corruption.counterexample.cfg", jar
                ),
                "hotswitch_stale_rate": capture_tlc_trace(
                    "AudioHotSwitch", "AudioHotSwitch.stale-rate.counterexample.cfg", jar
                ),
                "wasapi_padding_overflow": capture_tlc_trace(
                    "WasapiEventRing", "WasapiEventRing.padding-overflow.counterexample.cfg", jar
                ),
                "asio_switch_race": capture_tlc_trace(
                    "AsioDoubleBufferPump", "AsioDoubleBufferPump.switch-race.counterexample.cfg", jar
                ),
                "midi_fifo_overflow": capture_tlc_trace(
                    "MidiInFifo", "MidiInFifo.fifo-overflow.counterexample.cfg", jar
                ),
                "xa2_dag_violation": capture_tlc_trace(
                    "XAudio2VoiceGraph", "XAudio2VoiceGraph.dag-violation.counterexample.cfg", jar
                ),
            }

    parts: list[str] = []
    if have_lib:
        assert lib_path is not None
        lib = load_protocol_lib(lib_path)
        replay_and_verify(lib, traces)
        parts.append("C++ safe-vs-mutant 9/9")
    if have_lean:
        assert lean_path is not None
        replay_and_verify_lean(lean_path, traces)
        parts.append("Lean 4 safe-oracle 9/9")
    print(f"TLA<->C++<->Lean tri-oracle replay ok: {', '.join(parts)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
