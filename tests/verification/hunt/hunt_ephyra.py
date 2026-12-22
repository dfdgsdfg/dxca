#!/usr/bin/env python3
"""Bounded paired cost-and-divergence hunter over libdxca_ephyra_protocol (offline)."""

from __future__ import annotations

import argparse
import ctypes as ct
from datetime import datetime, timezone
from fractions import Fraction
from hashlib import sha256
import json
from pathlib import Path
import random
import subprocess
import sys
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[3]
DEFAULT_LIB = (
    REPO_ROOT / "build-ephyra" / "tests" / "verification" / "fuzz" / "libdxca_ephyra_protocol.dylib"
)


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


TARGETS: dict[str, dict[str, Any]] = {
    "control_ring": {
        "actions": (0, 1, 2, 3, 4, 5, 6),
        "min_len": 4,
        "max_len": 48,
        "objectives": ("doorbell_wakes", "unsafe_divergence"),
        "expected_violation": 2,
        "seeds": (
            # Control 1: multiple sleep -> wake bursts driving doorbell wakes.
            (3, 4, 5, 0, 1, 6, 2, 3, 4, 5, 0, 1, 6, 2),
            # Control 2: classic lost-wakeup interleaving Caught only by unsafe mutant.
            (3, 0, 1, 4),
        ),
    },
    "epoch_lifetime": {
        "actions": (0, 1, 2, 3),
        "min_len": 3,
        "max_len": 48,
        "objectives": ("pending_slabs", "unsafe_divergence"),
        "expected_violation": 3,
        "seeds": (
            # Control 1: complete render -> retire -> render -> reclaim cycle.
            (2, 0, 1, 0, 1, 3),
            # Control 2: retire mid-render then attempt immediate reclaim (unsafe mutant fails).
            (0, 2, 3),
        ),
    },
    "circular_cursor": {
        "actions": (0, 1, 2, 3),
        "min_len": 2,
        "max_len": 48,
        "objectives": ("lock_churn", "unsafe_divergence"),
        "expected_violation": 4,
        "seeds": (
            # Control 1: lock -> advance -> unlock churn cycle.
            (1, 0, 3, 0, 1, 0, 3, 0),
            # Control 2: overlap lock while playing (unsafe mutant triggers overlap fault).
            (0, 2),
        ),
    },
    "capture_ring": {
        "actions": (0, 1),
        "min_len": 2,
        "max_len": 48,
        "objectives": ("overrun_churn", "unsafe_divergence"),
        "expected_violation": 5,
        "seeds": (
            (0, 0, 0, 0, 1, 0),
            (0, 0, 0),
        ),
    },
    "hot_switch": {
        "actions": (0, 1, 2, 3, 4, 5, 6),
        "min_len": 3,
        "max_len": 48,
        "objectives": ("reconfig_churn", "unsafe_divergence"),
        "expected_violation": 6,
        "seeds": (
            (2, 5, 6, 3, 5, 6, 0, 1),
            (0, 2, 1),
        ),
    },
    "wasapi_ring": {
        "actions": (0, 1, 2, 3, 4, 5),
        "min_len": 3,
        "max_len": 48,
        "objectives": ("event_signals", "unsafe_divergence"),
        "expected_violation": 7,
        "seeds": (
            (0, 3, 4, 5, 3, 4, 5),
            (3, 3, 3),
        ),
    },
    "asio_pump": {
        "actions": (0, 1, 2, 3, 4, 5, 6),
        "min_len": 4,
        "max_len": 48,
        "objectives": ("buffer_switches", "unsafe_divergence"),
        "expected_violation": 8,
        "seeds": (
            (0, 1, 2, 3, 2, 3, 4, 5, 6),
            (0, 1, 2, 5),
        ),
    },
    "midi_in_fifo": {
        "actions": (0, 1, 2, 3, 4, 5, 6),
        "min_len": 4,
        "max_len": 48,
        "objectives": ("midi_drops", "unsafe_divergence"),
        "expected_violation": 9,
        "seeds": (
            (0, 3, 3, 3, 3, 6, 2),
            (0, 3, 3, 3),
        ),
    },
    "xaudio2_graph": {
        "actions": (0, 1, 2, 3, 4, 5, 6),
        "min_len": 2,
        "max_len": 48,
        "objectives": ("xa2_buffers", "unsafe_divergence"),
        "expected_violation": 10,
        "seeds": (
            (0, 4, 0, 4, 2, 3, 5),
            (2, 5),
        ),
    },
}


def result_to_dict(res: DxcaEphyraRunResult) -> dict[str, int]:
    return {name: int(getattr(res, name)) for name, _ in DxcaEphyraRunResult._fields_}


def trace_bytes(trace: tuple[int, ...] | list[int]) -> bytes:
    return bytes(int(x) & 0xFF for x in trace)


def trace_digest(trace: tuple[int, ...] | list[int]) -> str:
    return sha256(trace_bytes(trace)).hexdigest()


def load_ephyra_lib(lib_path: Path) -> ct.CDLL:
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


def make_evaluator(lib: ct.CDLL, target: str):
    if target not in TARGETS:
        raise ValueError(f"unknown target '{target}'")

    def evaluate(trace: tuple[int, ...] | list[int]) -> dict[str, dict[str, int]]:
        n = len(trace)
        buf = (ct.c_uint8 * n)(*trace)
        safe_res = DxcaEphyraRunResult()
        mut_res = DxcaEphyraRunResult()
        if target == "control_ring":
            rc0 = lib.dxca_ephyra_ring_run_trace(4, 0, buf, n, ct.byref(safe_res))
            rc1 = lib.dxca_ephyra_ring_run_trace(4, 1, buf, n, ct.byref(mut_res))
        elif target == "epoch_lifetime":
            rc0 = lib.dxca_ephyra_epoch_run_trace(6, 0, 0, buf, n, ct.byref(safe_res))
            rc1 = lib.dxca_ephyra_epoch_run_trace(6, 1, 0, buf, n, ct.byref(mut_res))
        elif target == "circular_cursor":
            args = (ct.c_uint32 * n)(*([1] * n))
            rc0 = lib.dxca_ephyra_cursor_run_trace(8, 2, 0, buf, args, n, ct.byref(safe_res))
            rc1 = lib.dxca_ephyra_cursor_run_trace(8, 2, 1, buf, args, n, ct.byref(mut_res))
        elif target == "capture_ring":
            args = (ct.c_uint32 * n)(*([2] * n))
            rc0 = lib.dxca_ephyra_capture_run_trace(4, 128, 0, buf, args, n, ct.byref(safe_res))
            rc1 = lib.dxca_ephyra_capture_run_trace(4, 128, 1, buf, args, n, ct.byref(mut_res))
        elif target == "hot_switch":
            rc0 = lib.dxca_ephyra_hotswitch_run_trace(64, 0, buf, n, ct.byref(safe_res))
            rc1 = lib.dxca_ephyra_hotswitch_run_trace(64, 1, buf, n, ct.byref(mut_res))
        elif target == "wasapi_ring":
            rc0 = lib.dxca_ephyra_wasapi_run_trace(2, 64, 0, buf, n, ct.byref(safe_res))
            rc1 = lib.dxca_ephyra_wasapi_run_trace(2, 64, 1, buf, n, ct.byref(mut_res))
        elif target == "asio_pump":
            rc0 = lib.dxca_ephyra_asio_run_trace(64, 0, buf, n, ct.byref(safe_res))
            rc1 = lib.dxca_ephyra_asio_run_trace(64, 1, buf, n, ct.byref(mut_res))
        elif target == "midi_in_fifo":
            rc0 = lib.dxca_ephyra_midi_in_run_trace(2, 64, 0, buf, n, ct.byref(safe_res))
            rc1 = lib.dxca_ephyra_midi_in_run_trace(2, 64, 1, buf, n, ct.byref(mut_res))
        else:
            rc0 = lib.dxca_ephyra_xaudio2_run_trace(4, 64, 0, buf, n, ct.byref(safe_res))
            rc1 = lib.dxca_ephyra_xaudio2_run_trace(4, 64, 1, buf, n, ct.byref(mut_res))
        if rc0 != 0 or rc1 != 0:
            raise RuntimeError(f"ephyra ABI returned error rc0={rc0} rc1={rc1}")
        return {"safe": result_to_dict(safe_res), "mutant": result_to_dict(mut_res)}

    return evaluate


def check_pair(target: str, pair: dict[str, dict[str, int]]) -> str | None:
    safe = pair.get("safe")
    if not safe:
        return "harness/missing-safe"
    if safe["ok"] != 1 or safe["violationCode"] != 0:
        return f"semantic/safe-violation-{safe['violationCode']}"
    return None


def score_pair(target: str, metric: str, trace_len: int, pair: dict[str, dict[str, int]]) -> Fraction:
    safe = pair["safe"]
    mut = pair["mutant"]
    exp_viol = TARGETS[target]["expected_violation"]
    if metric == "unsafe_divergence":
        if mut["ok"] == 0 and mut["violationCode"] == exp_viol:
            return Fraction(1, max(1, trace_len))
        return Fraction(0, 1)
    if metric == "doorbell_wakes":
        return Fraction(safe["doorbellWakes"], max(1, safe["packetsSent"] + trace_len))
    if metric == "pending_slabs":
        return Fraction(safe["peakPendingSlabs"] + safe["completedEpoch"], max(1, trace_len))
    if metric == "lock_churn":
        churn = (
            safe["cursorWraps"]
            + safe["safeLockCommits"]
            + safe["rejectedOverlapLocks"]
            + safe["stepsExecuted"]
        )
        return Fraction(churn, max(1, trace_len))
    if metric == "overrun_churn":
        return Fraction(safe["captureOverruns"], max(1, trace_len))
    if metric == "reconfig_churn":
        return Fraction(safe["hotSwitchReconfigs"], max(1, trace_len))
    if metric == "event_signals":
        return Fraction(safe["wasapiEventsSignaled"], max(1, trace_len))
    if metric == "buffer_switches":
        return Fraction(safe["asioBufferSwitches"], max(1, trace_len))
    if metric == "midi_drops":
        return Fraction(safe["midiEventsDropped"], max(1, trace_len))
    if metric == "xa2_buffers":
        return Fraction(safe["xa2BuffersProcessed"], max(1, trace_len))
    raise ValueError(f"unknown metric '{metric}'")


def mutate_trace(parent: tuple[int, ...], actions: tuple[int, ...], min_len: int, max_len: int, rng: random.Random) -> tuple[int, ...]:
    seq = list(parent)
    idx = rng.randrange(len(seq))
    choice = rng.randrange(3)
    if choice == 0 and len(seq) > min_len:
        seq.pop(idx)
    elif choice == 1 and len(seq) < max_len:
        seq.insert(idx, rng.choice(actions))
    else:
        alts = [a for a in actions if a != seq[idx]]
        seq[idx] = rng.choice(alts) if alts else seq[idx]
    return tuple(seq)


def reduce_trace(trace: tuple[int, ...], min_len: int, accepts) -> tuple[int, ...]:
    """Greedy deletion/head-tail shrink to a fixed point preserving score threshold."""
    cur = tuple(trace)
    while len(cur) > min_len:
        reduced = False
        for i in range(len(cur)):
            cand = cur[:i] + cur[i + 1 :]
            if len(cand) >= min_len and accepts(cand):
                cur = cand
                reduced = True
                break
        if not reduced:
            return cur
    return cur


def search_target(
    target: str,
    seed: int,
    cases: int,
    evaluate,
) -> dict[str, Any]:
    if cases < 4:
        raise ValueError("need at least 4 cases per target")
    spec = TARGETS[target]
    actions: tuple[int, ...] = spec["actions"]
    min_len: int = spec["min_len"]
    max_len: int = spec["max_len"]
    objectives: tuple[str, ...] = spec["objectives"]

    rng = random.Random(seed)
    elite: dict[str, dict[str, Any]] = {}
    hits = dict(safe_runs=0, mutant_caught=0, feedback=0, positive_cost=0)

    def run_checked(seq: tuple[int, ...]) -> dict[str, dict[str, int]]:
        pair = evaluate(seq)
        err = check_pair(target, pair)
        if err:
            replay = evaluate(seq)
            raise RuntimeError(
                json.dumps(
                    {
                        "target": target,
                        "property": err,
                        "trace": list(seq),
                        "sha256": trace_digest(seq),
                        "pair": pair,
                        "reproduced": check_pair(target, replay) == err,
                    }
                )
            )
        return pair

    for case in range(cases):
        if case < len(spec["seeds"]):
            seq = tuple(spec["seeds"][case])
        elif case % 3 == 1:
            seq = tuple(rng.choices(actions, k=rng.randint(min_len, max_len)))
        else:
            metric = objectives[case % len(objectives)]
            seq = mutate_trace(tuple(elite[metric]["trace"]), actions, min_len, max_len, rng)
            hits["feedback"] += 1

        pair = run_checked(seq)
        hits["safe_runs"] += 1
        if pair["mutant"]["ok"] == 0 and pair["mutant"]["violationCode"] == spec["expected_violation"]:
            hits["mutant_caught"] += 1

        for metric in objectives:
            val = score_pair(target, metric, len(seq), pair)
            if metric != "unsafe_divergence" and val > 0:
                hits["positive_cost"] += 1
            if metric not in elite or val > Fraction(elite[metric]["score"]):
                elite[metric] = {
                    "case": case,
                    "trace": list(seq),
                    "sha256": trace_digest(seq),
                    "pair": pair,
                    "score": str(val),
                }

    if not all(hits.values()):
        raise RuntimeError(f"{target}: required scenario coverage missing: {hits}")

    for metric, best in elite.items():
        floor = Fraction(best["score"])
        if floor <= 0:
            raise RuntimeError(f"{target}/{metric}: best score remained non-positive ({floor})")
        reduced_seq = reduce_trace(
            tuple(best["trace"]),
            min_len,
            lambda cand: score_pair(target, metric, len(cand), run_checked(cand)) >= floor,
        )
        r_pair = run_checked(reduced_seq)
        r_score = score_pair(target, metric, len(reduced_seq), r_pair)
        if r_score < floor:
            raise RuntimeError(f"{target}/{metric}: reduced trace fell below floor {floor}")
        best["reduced"] = {
            "trace": list(reduced_seq),
            "sha256": trace_digest(reduced_seq),
            "pair": r_pair,
            "floor": str(floor),
            "score": str(r_score),
        }

    return {"target": target, "hits": hits, "winners": elite}


def write_manifest(out_dir: Path, report: dict[str, Any]) -> None:
    blocks: list[str] = []
    seen: set[str] = set()
    for target, trep in report["results"].items():
        for metric, best in trep["winners"].items():
            red = best["reduced"]
            digest = red["sha256"]
            filename = f"{target}_{metric}.bin"
            (out_dir / filename).write_bytes(trace_bytes(red["trace"]))
            seed_id = f"{target}_{metric}"
            if digest in seen:
                continue
            seen.add(digest)
            blocks.append(
                "\n".join(
                    [
                        "[[seed]]",
                        f'seed_id = "{seed_id}"',
                        f'target = "{target}"',
                        f'file = "{filename}"',
                        f'sha256 = "{digest}"',
                        f'campaign_id = "{report["campaign_id"]}"',
                        f'steps = {len(red["trace"])}',
                    ]
                )
            )
    (out_dir / "MANIFEST.toml").write_text("\n\n".join(blocks) + "\n", encoding="utf-8")


def replay_report(report_path: Path, lib: ct.CDLL) -> int:
    report = json.loads(report_path.read_text(encoding="utf-8"))
    if report.get("schema") != 1 or report.get("status") != "passed":
        raise ValueError(f"{report_path}: unsupported or incomplete report")

    for target, trep in report["results"].items():
        evaluate = make_evaluator(lib, target)
        for metric, best in trep["winners"].items():
            for tag, item, expected_bin in (
                ("winner", best, None),
                ("reduced", best["reduced"], report_path.parent / f"{target}_{metric}.bin"),
            ):
                seq = item["trace"]
                if trace_digest(seq) != item["sha256"]:
                    raise ValueError(f"{target}/{metric} ({tag}): sha256 mismatch")
                if expected_bin is not None:
                    raw = expected_bin.read_bytes()
                    if raw != trace_bytes(seq):
                        raise ValueError(f"{target}/{metric}: {expected_bin.name} byte mismatch")
                pair = evaluate(seq)
                err = check_pair(target, pair)
                if err or pair != item["pair"]:
                    raise ValueError(f"{target}/{metric} ({tag}): replay pair mismatch ({err})")
                actual_score = str(score_pair(target, metric, len(seq), pair))
                if actual_score != item["score"]:
                    raise ValueError(f"{target}/{metric} ({tag}): score {actual_score} != {item['score']}")
            print(f"[hunt-ephyra] replay ok: {target}/{metric} len={len(best['reduced']['trace'])} score={best['reduced']['score']}")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=(*TARGETS.keys(), "all"), default="all")
    parser.add_argument("--seed", type=int, default=12345)
    parser.add_argument("--cases", type=int, default=256)
    parser.add_argument("--lib", type=Path, default=DEFAULT_LIB)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--out", type=Path)
    mode.add_argument("--replay", type=Path)
    args = parser.parse_args(argv)

    if not args.lib.is_file():
        print(f"hunt_ephyra: missing Ephyra protocol library {args.lib}", file=sys.stderr)
        return 2

    lib = load_ephyra_lib(args.lib)
    if args.replay:
        return replay_report(args.replay, lib)

    out_dir = args.out
    assert out_dir is not None
    out_dir.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    rev = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=REPO_ROOT, text=True).strip()
    dirty = bool(subprocess.check_output(["git", "status", "--porcelain"], cwd=REPO_ROOT, text=True).strip())

    selected = list(TARGETS.keys()) if args.target == "all" else [args.target]
    report: dict[str, Any] = {
        "schema": 1,
        "campaign_id": f"dxca-ephyra-{stamp}",
        "target": args.target,
        "seed": args.seed,
        "cases": args.cases,
        "revision": rev,
        "dirty": dirty,
        "generator_sha256": sha256(Path(__file__).read_bytes()).hexdigest(),
        "library_sha256": sha256(args.lib.read_bytes()).hexdigest(),
        "status": "incomplete",
        "results": {},
    }

    try:
        for idx, target in enumerate(selected):
            evaluate = make_evaluator(lib, target)
            trep = search_target(target, args.seed + idx * 1009, args.cases, evaluate)
            report["results"][target] = trep
            for metric, best in trep["winners"].items():
                red = best["reduced"]
                print(
                    f"[hunt-ephyra] {target}/{metric}: {len(best['trace'])}->{len(red['trace'])} steps, "
                    f"score={best['score']}->{red['score']}, trace={red['trace']}"
                )
        write_manifest(out_dir, report)
        report["status"] = "passed"
    except Exception as exc:
        report["status"] = "failed"
        report["diagnostic"] = str(exc)
        (out_dir / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        raise

    (out_dir / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
