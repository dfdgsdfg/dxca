#!/usr/bin/env python3
"""Analyze dxca WAV taps, RtTraceRing Chrome/Perfetto JSON, and Instruments xctrace XML."""

from __future__ import annotations

import argparse
import json
import math
import re
import struct
import sys
import wave
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict
from pathlib import Path
from typing import Any

DEFAULT_XCTRACE_KEYWORDS = (
    "MixerRt",
    "AuhalOutput",
    "AudioSession",
    "winedxca",
    "AURemoteIO",
    "HALB_IOThread",
    "CoreAudio",
    "AudioToolbox",
    "openal",
    "kevent",
    "pthread_mutex",
    "__psynch_mutexwait",
)

METRICS_KV_RE = re.compile(r"([A-Za-z0-9_]+)=([^\s]+)")


def _percentile(sorted_vals: list[float], q: float) -> float:
    if not sorted_vals:
        return 0.0
    idx = min(len(sorted_vals) - 1, max(0, math.ceil(len(sorted_vals) * q) - 1))
    return sorted_vals[idx]


def _dbfs(linear: float) -> float | None:
    if linear <= 0.0:
        return None
    return 20.0 * math.log10(linear)


def _parse_duration_ms(value: str, fallback_text: str = "") -> float:
    text = (value or "").strip().replace(",", "")
    if text:
        parts = text.split()
        try:
            amount = float(parts[0])
        except (ValueError, IndexError):
            amount = 0.0
        unit = parts[1] if len(parts) > 1 else "ms"
        if unit.startswith("ns"):
            return amount / 1_000_000.0
        if unit.startswith("us") or unit.startswith("\u00b5s"):
            return amount / 1_000.0
        if unit.startswith("ms"):
            return amount
        if unit.startswith("s"):
            return amount * 1_000.0
        if amount:
            return amount
    try:
        return float((fallback_text or "").strip() or 0.0) / 1_000_000.0
    except ValueError:
        return 0.0


def analyze_wav(path: Path, tail_sec: float = 0.5, glitch_threshold: float = 0.25) -> dict[str, Any]:
    """Analyze a PCM16 WAV file for level, clipping, DC offset, glitches, and reverb tail."""
    if not path.is_file():
        raise FileNotFoundError(f"missing WAV file: {path}")
    with wave.open(str(path), "rb") as wf:
        channels = wf.getnchannels()
        sampwidth = wf.getsampwidth()
        sample_rate = wf.getframerate()
        frames = wf.getnframes()
        raw = wf.readframes(frames)

    if channels <= 0 or sample_rate <= 0:
        raise ValueError(f"{path}: invalid channels={channels} sample_rate={sample_rate}")
    if sampwidth != 2:
        raise ValueError(f"{path}: unsupported sample width {sampwidth} bytes (expected PCM16)")

    total_samples = frames * channels
    expected_bytes = total_samples * 2
    if len(raw) < expected_bytes:
        raise ValueError(f"{path}: truncated PCM payload ({len(raw)} < {expected_bytes} bytes)")

    samples = struct.unpack(f"<{total_samples}h", raw[:expected_bytes]) if total_samples else ()

    sum_sq = 0.0
    peak_int = 0
    clipped = 0
    ch_sum = [0.0] * channels
    max_delta = 0.0
    glitches = 0
    prev = [0.0] * channels

    tail_frames = min(frames, max(0, int(round(tail_sec * sample_rate))))
    tail_start_frame = frames - tail_frames
    tail_sum_sq = 0.0
    tail_peak_int = 0

    for frame_idx in range(frames):
        base = frame_idx * channels
        in_tail = frame_idx >= tail_start_frame
        for ch in range(channels):
            val_int = samples[base + ch]
            abs_int = abs(val_int)
            if abs_int >= 32767:
                clipped += 1
            if abs_int > peak_int:
                peak_int = abs_int
            norm = val_int / 32768.0
            ch_sum[ch] += norm
            sum_sq += norm * norm
            if frame_idx > 0:
                delta = abs(norm - prev[ch])
                if delta > max_delta:
                    max_delta = delta
                if delta > glitch_threshold:
                    glitches += 1
            prev[ch] = norm
            if in_tail:
                tail_sum_sq += norm * norm
                if abs_int > tail_peak_int:
                    tail_peak_int = abs_int

    rms = math.sqrt(sum_sq / total_samples) if total_samples else 0.0
    peak = peak_int / 32768.0
    tail_samples = tail_frames * channels
    tail_rms = math.sqrt(tail_sum_sq / tail_samples) if tail_samples else 0.0
    tail_peak = tail_peak_int / 32768.0
    dc_offsets = [round(s / frames, 6) if frames else 0.0 for s in ch_sum]

    return {
        "path": str(path),
        "sample_rate": sample_rate,
        "channels": channels,
        "frames": frames,
        "duration_s": round(frames / sample_rate, 6),
        "rms": round(rms, 6),
        "rms_dbfs": round(_dbfs(rms), 3) if _dbfs(rms) is not None else None,
        "peak": round(peak, 6),
        "peak_dbfs": round(_dbfs(peak), 3) if _dbfs(peak) is not None else None,
        "clipped_samples": clipped,
        "dc_offset_per_channel": dc_offsets,
        "max_delta": round(max_delta, 6),
        "glitch_count": glitches,
        "glitch_threshold": glitch_threshold,
        "tail_sec": tail_sec,
        "tail_rms": round(tail_rms, 6),
        "tail_peak": round(tail_peak, 6),
        "silent": peak_int == 0,
    }


def analyze_perfetto(path: Path, budget_us: float = 5333.3) -> dict[str, Any]:
    """Analyze dxca RtTraceRing Chrome/Perfetto JSON events and compute span distributions."""
    if not path.is_file():
        raise FileNotFoundError(f"missing trace JSON file: {path}")
    data = json.loads(path.read_text(encoding="utf-8"))
    events = data.get("traceEvents") if isinstance(data, dict) else None
    if not isinstance(events, list):
        raise ValueError(f"{path}: expected JSON object with 'traceEvents' array")

    categories: Counter[str] = Counter()
    stacks: dict[tuple[int, str, str], list[float]] = defaultdict(list)
    spans_by_cat: dict[str, list[float]] = defaultdict(list)
    unpaired_ends = 0
    dropped_events: int | None = None
    reclaimed_total: int | None = None

    for ev in events:
        if not isinstance(ev, dict):
            continue
        cat = str(ev.get("cat", "dxca"))
        name = str(ev.get("name", ""))
        ph = str(ev.get("ph", ""))
        tid = int(ev.get("tid", 0))
        ts = float(ev.get("ts", 0.0))
        categories[cat] += 1

        if name == "ev_99" and ph == "i":
            args = ev.get("args") or {}
            if isinstance(args, dict):
                if "arg0" in args:
                    dropped_events = int(args["arg0"])
                if "arg1" in args:
                    reclaimed_total = int(args["arg1"])

        key = (tid, cat, name)
        if ph == "B":
            stacks[key].append(ts)
        elif ph == "E":
            if stacks[key]:
                t0 = stacks[key].pop()
                dur = max(0.0, ts - t0)
                spans_by_cat[cat].append(dur)
            else:
                unpaired_ends += 1

    unpaired_begins = sum(len(s) for s in stacks.values())
    auhal = sorted(spans_by_cat.get("auhal", []))
    auhal_summary: dict[str, Any] = {
        "count": len(auhal),
        "budget_us": budget_us,
        "over_budget_count": sum(1 for v in auhal if v > budget_us),
    }
    if auhal:
        auhal_summary.update(
            {
                "min_us": round(auhal[0], 3),
                "mean_us": round(math.fsum(auhal) / len(auhal), 3),
                "p50_us": round(_percentile(auhal, 0.50), 3),
                "p95_us": round(_percentile(auhal, 0.95), 3),
                "p99_us": round(_percentile(auhal, 0.99), 3),
                "max_us": round(auhal[-1], 3),
            }
        )

    return {
        "path": str(path),
        "total_events": len(events),
        "categories": dict(sorted(categories.items())),
        "span_count": sum(len(v) for v in spans_by_cat.values()),
        "unpaired_begins": unpaired_begins,
        "unpaired_ends": unpaired_ends,
        "dropped_events": dropped_events,
        "reclaimed_total": reclaimed_total,
        "auhal_spans": auhal_summary,
    }


def _resolve_elem(elem: ET.Element | None, id_map: dict[str, ET.Element]) -> ET.Element | None:
    seen: set[str] = set()
    cur = elem
    while cur is not None:
        ref = cur.get("ref")
        if ref and ref not in seen and ref in id_map:
            seen.add(ref)
            cur = id_map[ref]
            continue
        return cur
    return None


def analyze_xctrace(
    xml_path: Path,
    process_filter: str = "",
    keywords: tuple[str, ...] = DEFAULT_XCTRACE_KEYWORDS,
) -> dict[str, Any]:
    """Summarize exported Instruments Time Profiler XML resolving id/ref backreferences."""
    if not xml_path.is_file():
        raise FileNotFoundError(f"missing xctrace XML file: {xml_path}")
    root = ET.parse(xml_path).getroot()
    id_map: dict[str, ET.Element] = {}
    for elem in root.iter():
        elem_id = elem.get("id")
        if elem_id:
            id_map[elem_id] = elem

    process_ms: Counter[str] = Counter()
    thread_ms: Counter[str] = Counter()
    frame_ms: Counter[str] = Counter()
    keyword_ms: Counter[str] = Counter()
    rows_total = 0
    rows_matched = 0
    total_ms = 0.0
    unsymbolicated_ms = 0.0

    for row in root.findall(".//row"):
        rows_total += 1
        weight_elem = _resolve_elem(row.find("weight"), id_map)
        weight_ms = (
            _parse_duration_ms(
                weight_elem.get("fmt", "") if weight_elem is not None else "",
                (weight_elem.text or "") if weight_elem is not None else "",
            )
            if weight_elem is not None
            else 1.0
        )
        if weight_ms <= 0.0:
            weight_ms = 1.0

        proc_elem = _resolve_elem(row.find("process"), id_map)
        proc_name = (
            proc_elem.get("fmt") or (proc_elem.text or "").strip()
            if proc_elem is not None
            else "unknown"
        )
        if process_filter and process_filter.lower() not in proc_name.lower():
            continue

        rows_matched += 1
        total_ms += weight_ms
        process_ms[proc_name] += weight_ms

        thr_elem = _resolve_elem(row.find("thread"), id_map)
        thr_name = (
            thr_elem.get("fmt") or (thr_elem.text or "").strip()
            if thr_elem is not None
            else "unknown-thread"
        )
        thread_ms[f"{proc_name} :: {thr_name}"] += weight_ms

        bt_elem = _resolve_elem(row.find("backtrace"), id_map)
        matched_kw: set[str] = set()
        if bt_elem is not None:
            frames = bt_elem.findall("frame")
            for idx, frame_ref in enumerate(frames):
                frame = _resolve_elem(frame_ref, id_map)
                if frame is None:
                    continue
                fname = frame.get("name") or frame.get("fmt") or (frame.text or "").strip()
                if not fname:
                    continue
                if idx == 0:
                    frame_ms[fname] += weight_ms
                    if fname.startswith("0x") or "<unknown" in fname.lower():
                        unsymbolicated_ms += weight_ms
                for kw in keywords:
                    if kw.lower() in fname.lower():
                        matched_kw.add(kw)
        for kw in matched_kw:
            keyword_ms[kw] += weight_ms

    return {
        "path": str(xml_path),
        "process_filter": process_filter,
        "rows_total": rows_total,
        "rows_matched": rows_matched,
        "total_weight_ms": round(total_ms, 3),
        "coverage": {
            "zero_rows": rows_matched == 0,
            "unsymbolicated_weight_ms": round(unsymbolicated_ms, 3),
        },
        "top_processes": [
            {"name": name, "weight_ms": round(w, 3)} for name, w in process_ms.most_common(10)
        ],
        "top_threads": [
            {"name": name, "weight_ms": round(w, 3)} for name, w in thread_ms.most_common(10)
        ],
        "top_frames": [
            {"name": name, "weight_ms": round(w, 3)} for name, w in frame_ms.most_common(15)
        ],
        "keyword_hits": [
            {"keyword": kw, "weight_ms": round(w, 3)} for kw, w in keyword_ms.most_common()
        ],
    }


def parse_dxca_metrics_text(text: str) -> dict[str, int]:
    """Extract key=value integers from `[dxca-metrics]` log lines (keeps latest line)."""
    latest: dict[str, int] = {}
    for line in text.splitlines():
        if "[dxca-metrics]" not in line:
            continue
        parsed: dict[str, int] = {}
        for key, raw in METRICS_KV_RE.findall(line):
            try:
                parsed[key] = int(raw)
            except ValueError:
                continue
        if parsed:
            latest = parsed
    return latest


def analyze_bundle(
    bundle_dir: Path,
    budget_us: float = 5333.3,
    tail_sec: float = 0.5,
    glitch_threshold: float = 0.25,
    process_filter: str = "",
) -> dict[str, Any]:
    """Auto-discover and summarize WAV, Perfetto JSON, xctrace XML, and metrics logs under a directory."""
    if not bundle_dir.is_dir():
        raise FileNotFoundError(f"missing bundle directory: {bundle_dir}")

    wavs = sorted(bundle_dir.rglob("*.wav"))
    traces = sorted(
        p for p in bundle_dir.rglob("*trace*.json")
        if p.name != "ab_summary.json"
    )
    xmls = sorted(
        p for p in bundle_dir.rglob("*.xml")
        if "time-profile" in p.name or "xctrace" in p.name
    )
    logs = sorted(bundle_dir.rglob("*.stderr.log"))

    metrics_by_file: dict[str, dict[str, int]] = {}
    for log_path in logs:
        parsed = parse_dxca_metrics_text(log_path.read_text(encoding="utf-8", errors="replace"))
        if parsed:
            metrics_by_file[str(log_path)] = parsed

    return {
        "dir": str(bundle_dir),
        "wavs": [analyze_wav(p, tail_sec=tail_sec, glitch_threshold=glitch_threshold) for p in wavs],
        "perfetto": [analyze_perfetto(p, budget_us=budget_us) for p in traces],
        "xctrace": [analyze_xctrace(p, process_filter=process_filter) for p in xmls],
        "metrics": metrics_by_file,
    }


def _print_human(kind: str, payload: dict[str, Any]) -> None:
    if kind == "wav":
        print(
            f"[wav] {payload['path']}: {payload['sample_rate']}Hz ch={payload['channels']} "
            f"dur={payload['duration_s']:.3f}s rms={payload['rms']:.6f} peak={payload['peak']:.6f} "
            f"clipped={payload['clipped_samples']} glitches={payload['glitch_count']} "
            f"tail_rms={payload['tail_rms']:.6f} silent={payload['silent']}"
        )
    elif kind == "perfetto":
        spans = payload["auhal_spans"]
        print(
            f"[perfetto] {payload['path']}: events={payload['total_events']} "
            f"auhal_spans={spans['count']} p95={spans.get('p95_us', 0.0)}us "
            f"max={spans.get('max_us', 0.0)}us over_budget={spans['over_budget_count']} "
            f"dropped={payload['dropped_events']}"
        )
    elif kind == "xctrace":
        cov = "ZERO_ROWS" if payload["coverage"]["zero_rows"] else f"{payload['total_weight_ms']}ms"
        print(f"[xctrace] {payload['path']}: rows={payload['rows_matched']}/{payload['rows_total']} ({cov})")
        for hit in payload["keyword_hits"][:8]:
            print(f"  kw {hit['keyword']}: {hit['weight_ms']} ms")
    else:
        print(f"[bundle] {payload['dir']}")
        for item in payload["wavs"]:
            _print_human("wav", item)
        for item in payload["perfetto"]:
            _print_human("perfetto", item)
        for item in payload["xctrace"]:
            _print_human("xctrace", item)
        for log_path, m in payload["metrics"].items():
            print(f"[metrics] {log_path}: {m}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_wav = sub.add_parser("wav", help="Analyze a post-mix PCM16 WAV tap")
    p_wav.add_argument("path", type=Path)
    p_wav.add_argument("--tail-sec", type=float, default=0.5)
    p_wav.add_argument("--glitch-threshold", type=float, default=0.25)
    p_wav.add_argument("--json", action="store_true")

    p_pf = sub.add_parser("perfetto", help="Analyze RtTraceRing Chrome/Perfetto JSON")
    p_pf.add_argument("path", type=Path)
    p_pf.add_argument("--budget-us", type=float, default=5333.3)
    p_pf.add_argument("--json", action="store_true")

    p_xc = sub.add_parser("xctrace", help="Analyze exported xctrace Time Profiler XML")
    p_xc.add_argument("path", type=Path)
    p_xc.add_argument("--process", default="")
    p_xc.add_argument("--keywords", default="")
    p_xc.add_argument("--json", action="store_true")

    p_bn = sub.add_parser("bundle", help="Summarize all artifacts in an experiment run dir")
    p_bn.add_argument("dir", type=Path)
    p_bn.add_argument("--budget-us", type=float, default=5333.3)
    p_bn.add_argument("--tail-sec", type=float, default=0.5)
    p_bn.add_argument("--glitch-threshold", type=float, default=0.25)
    p_bn.add_argument("--process", default="")
    p_bn.add_argument("--json", action="store_true")

    args = parser.parse_args(argv)
    try:
        if args.cmd == "wav":
            result = analyze_wav(args.path, tail_sec=args.tail_sec, glitch_threshold=args.glitch_threshold)
        elif args.cmd == "perfetto":
            result = analyze_perfetto(args.path, budget_us=args.budget_us)
        elif args.cmd == "xctrace":
            kws = tuple(k.strip() for k in args.keywords.split(",") if k.strip()) if args.keywords else DEFAULT_XCTRACE_KEYWORDS
            result = analyze_xctrace(args.path, process_filter=args.process, keywords=kws)
        else:
            result = analyze_bundle(
                args.dir,
                budget_us=args.budget_us,
                tail_sec=args.tail_sec,
                glitch_threshold=args.glitch_threshold,
                process_filter=args.process,
            )
    except (OSError, ValueError, wave.Error, ET.ParseError, json.JSONDecodeError) as err:
        print(f"analyze_audiotrace error: {err}", file=sys.stderr)
        return 1

    if args.json:
        print(json.dumps(result, indent=2, allow_nan=False))
    else:
        _print_human(args.cmd, result)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
