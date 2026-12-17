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
TLA_DIR = REPO_ROOT / "specs" / "verification" / "tla"

ACTION_RE = re.compile(r"^State \d+:\s*<([A-Za-z0-9_]+)\b")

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
    ]


def parse_tlc_actions(lines: list[str], mapping: dict[str, int]) -> list[int]:
    actions: list[int] = []
    for line in lines:
        match = ACTION_RE.match(line.strip())
        if not match:
            continue
        name = match.group(1)
        if name in mapping:
            actions.append(mapping[name])
    return actions


def capture_tlc_trace(model: str, cfg: str, jar_path: Path | None) -> list[str]:
    if shutil.which("tlc"):
        cmd = ["tlc"]
    elif jar_path is not None and jar_path.is_file():
        cmd = ["java", "-cp", str(jar_path), "tlc2.TLC"]
    else:
        raise RuntimeError("neither tlc nor tla2tools.jar available")

    with tempfile.TemporaryDirectory(prefix="dxca-tla-bind-") as meta:
        proc = subprocess.run(
            [*cmd, "-cleanup", "-workers", "2", "-metadir", meta, "-config", cfg, f"{model}.tla"],
            cwd=TLA_DIR,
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


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lib", type=Path, help="Path to libdxca_ephyra_protocol.dylib")
    parser.add_argument("--offline-traces", action="store_true", help="Use embedded canonical TLC traces")
    parser.add_argument("--allow-missing-lib", action="store_true")
    args = parser.parse_args(argv)

    # Always validate trace parser against embedded canonical traces.
    assert parse_tlc_actions(EMBEDDED_TRACES["ring_lost_wakeup"], RING_ACTIONS) == [3, 0, 1, 4]
    assert parse_tlc_actions(EMBEDDED_TRACES["epoch_early_reclaim"], EPOCH_ACTIONS) == [0, 2, 3]
    assert parse_tlc_actions(EMBEDDED_TRACES["cursor_overlap"], CURSOR_ACTIONS) == [2]

    if args.lib is None or not args.lib.is_file():
        if args.allow_missing_lib:
            print("TLA<->C++ binding self-test ok (ephyra dylib not built in default dir)")
            return 0
        print(f"verify_tla_prop_binding: missing dylib {args.lib}", file=sys.stderr)
        return 1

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
            }

    lib = load_protocol_lib(args.lib)
    replay_and_verify(lib, traces)
    print("TLA<->C++ counterexample replay ok: 3/3 models matched safe vs mutant")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
