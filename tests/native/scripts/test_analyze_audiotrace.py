#!/usr/bin/env python3
"""Unit tests for agents/skills/audiotrace/scripts/analyze_audiotrace.py."""

from __future__ import annotations

import json
import math
import struct
import subprocess
import sys
import tempfile
import unittest
import wave
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
SCRIPT_DIR = REPO_ROOT / "agents" / "skills" / "audiotrace" / "scripts"
sys.path.insert(0, str(SCRIPT_DIR))

import analyze_audiotrace as mod  # noqa: E402


class AnalyzeAudiotraceTest(unittest.TestCase):
    def test_wav_analysis_detects_tail_and_glitch(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            wav_path = Path(tmp) / "test.wav"
            sr = 48000
            frames = 48000
            pcm: list[int] = []
            for i in range(frames):
                t = i / sr
                env = 0.4 if t < 0.5 else 0.08 * math.exp(-(t - 0.5) * 4.0)
                val = int(env * math.sin(2.0 * math.pi * 440.0 * t) * 16000)
                if i == 12000:
                    val = 28000  # deliberate discontinuity click
                pcm.extend((val, val))
            with wave.open(str(wav_path), "wb") as wf:
                wf.setnchannels(2)
                wf.setsampwidth(2)
                wf.setframerate(sr)
                wf.writeframes(struct.pack(f"<{len(pcm)}h", *pcm))

            res = mod.analyze_wav(wav_path, tail_sec=0.5, glitch_threshold=0.25)
            self.assertEqual(res["sample_rate"], 48000)
            self.assertEqual(res["channels"], 2)
            self.assertEqual(res["clipped_samples"], 0)
            self.assertFalse(res["silent"])
            self.assertGreater(res["tail_rms"], 0.0)
            self.assertGreaterEqual(res["glitch_count"], 2)

    def test_perfetto_analysis_tracks_spans_budget_and_drops(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            trace_path = Path(tmp) / "dxca_trace.json"
            payload = {
                "traceEvents": [
                    {"name": "ev_1", "cat": "auhal", "ph": "B", "ts": 1000.0, "pid": 1, "tid": 1, "args": {"arg0": 256, "arg1": 1200}},
                    {"name": "ev_1", "cat": "auhal", "ph": "E", "ts": 1500.0, "pid": 1, "tid": 1, "args": {"arg0": 256, "arg1": 1200}},
                    {"name": "ev_1", "cat": "auhal", "ph": "B", "ts": 5000.0, "pid": 1, "tid": 1, "args": {"arg0": 256, "arg1": 6000000}},
                    {"name": "ev_1", "cat": "auhal", "ph": "E", "ts": 11000.0, "pid": 1, "tid": 1, "args": {"arg0": 256, "arg1": 6000000}},
                    {"name": "ev_2", "cat": "epoch", "ph": "i", "ts": 12000.0, "pid": 1, "tid": 2, "args": {"arg0": 3, "arg1": 0}},
                    {"name": "ev_1", "cat": "auhal", "ph": "B", "ts": 13000.0, "pid": 1, "tid": 1},
                    {"name": "ev_99", "cat": "ring", "ph": "i", "ts": 15000.0, "pid": 1, "tid": 2, "args": {"arg0": 2, "arg1": 3}},
                ]
            }
            trace_path.write_text(json.dumps(payload), encoding="utf-8")

            res = mod.analyze_perfetto(trace_path, budget_us=5333.3)
            self.assertEqual(res["total_events"], 7)
            self.assertEqual(res["span_count"], 2)
            self.assertEqual(res["unpaired_begins"], 1)
            self.assertEqual(res["dropped_events"], 2)
            self.assertEqual(res["reclaimed_total"], 3)
            self.assertEqual(res["auhal_spans"]["over_budget_count"], 1)
            self.assertAlmostEqual(res["auhal_spans"]["max_us"], 6000.0)

    def test_xctrace_xml_id_ref_and_zero_rows(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            xml_path = Path(tmp) / "time-profile.xml"
            xml_path.write_text(
                """<?xml version="1.0"?>
<trace-query-result><node><schema name="time-profile">
  <row>
    <weight id="1" fmt="4.50 ms">4500000</weight>
    <process id="2" fmt="wine64-preloader"/>
    <thread id="3" fmt="HALB_IOThread"/>
    <backtrace id="4">
      <frame id="5" name="dxca::dsp::MixerRt::renderBlock"/>
      <frame id="6" name="AURemoteIO::IOThread"/>
    </backtrace>
  </row>
  <row>
    <weight fmt="1500 us">1500000</weight>
    <process ref="2"/>
    <thread ref="3"/>
    <backtrace ref="4"/>
  </row>
</schema></node></trace-query-result>
""",
                encoding="utf-8",
            )
            res = mod.analyze_xctrace(xml_path, process_filter="wine")
            self.assertEqual(res["rows_total"], 2)
            self.assertEqual(res["rows_matched"], 2)
            self.assertFalse(res["coverage"]["zero_rows"])
            self.assertAlmostEqual(res["total_weight_ms"], 6.0)
            kw_map = {k["keyword"]: k["weight_ms"] for k in res["keyword_hits"]}
            self.assertAlmostEqual(kw_map["MixerRt"], 6.0)
            self.assertAlmostEqual(kw_map["AURemoteIO"], 6.0)

            empty_xml = Path(tmp) / "empty-time-profile.xml"
            empty_xml.write_text("<trace-query-result><node/></trace-query-result>", encoding="utf-8")
            empty_res = mod.analyze_xctrace(empty_xml)
            self.assertTrue(empty_res["coverage"]["zero_rows"])

    def test_bundle_cli_end_to_end(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            wav_path = root / "dxca_tap.wav"
            with wave.open(str(wav_path), "wb") as wf:
                wf.setnchannels(2)
                wf.setsampwidth(2)
                wf.setframerate(48000)
                wf.writeframes(struct.pack("<4h", 1000, -1000, 1200, -1200))
            (root / "dxca_trace.json").write_text(
                json.dumps({"traceEvents": [{"name": "ev_99", "cat": "ring", "ph": "i", "ts": 1.0, "tid": 2, "args": {"arg0": 0, "arg1": 1}}]}),
                encoding="utf-8",
            )
            (root / "dxca.stderr.log").write_text(
                "[dxca-metrics] rt_underruns=0 control_ring_stalls=0 ring_packets_sent=42\n",
                encoding="utf-8",
            )
            proc = subprocess.run(
                [sys.executable, str(SCRIPT_DIR / "analyze_audiotrace.py"), "bundle", str(root), "--json"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, msg=proc.stderr)
            out = json.loads(proc.stdout)
            self.assertEqual(len(out["wavs"]), 1)
            self.assertEqual(len(out["perfetto"]), 1)
            self.assertEqual(len(out["metrics"]), 1)

    def test_clock_snapshot_trace_and_retention_guards(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            trace_path = Path(tmp) / "dxca_trace.json"
            payload = {
                "traceEvents": [
                    {
                        "name": "dxca_clock_snapshot",
                        "cat": "clock",
                        "ph": "i",
                        "ts": 100.0,
                        "pid": 1,
                        "tid": 0,
                        "args": {"host_uptime_ns": 100000, "host_continuous_ns": 200000},
                    },
                    {"name": "ev_1", "cat": "auhal", "ph": "B", "ts": 1000.0, "pid": 1, "tid": 1},
                    {"name": "ev_1", "cat": "auhal", "ph": "E", "ts": 1200.0, "pid": 1, "tid": 1},
                ]
            }
            trace_path.write_text(json.dumps(payload), encoding="utf-8")
            res = mod.analyze_perfetto(trace_path, budget_us=5333.3)
            self.assertEqual(res["categories"]["clock"], 1)
            self.assertEqual(res["span_count"], 1)
            self.assertEqual(res["auhal_spans"]["over_budget_count"], 0)

        gitignore_lines = (REPO_ROOT / ".gitignore").read_text(encoding="utf-8").splitlines()
        self.assertIn("traces/", gitignore_lines)
        self.assertIn("experiments/output/*", gitignore_lines)
        meson_text = (REPO_ROOT / "meson.build").read_text(encoding="utf-8")
        self.assertIn("host_machine.system() == 'windows' and get_option('dxca_perfetto')", meson_text)


if __name__ == "__main__":
    unittest.main()
