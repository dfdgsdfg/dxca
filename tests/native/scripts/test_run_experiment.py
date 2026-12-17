#!/usr/bin/env python3
"""Tests for experiments/CATALOGUE.toml and scripts/run_apps/run_experiment.py."""

from __future__ import annotations

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
SCRIPT_DIR = REPO_ROOT / "scripts" / "run_apps"
sys.path.insert(0, str(SCRIPT_DIR))

import run_experiment as mod  # noqa: E402


class RunExperimentTest(unittest.TestCase):
    def test_catalogue_valid_and_list(self) -> None:
        data = mod.load_catalogue()
        errors = mod.validate_catalogue(data)
        self.assertEqual(errors, [], msg=f"unexpected errors: {errors}")

        proc = subprocess.run(
            [sys.executable, str(SCRIPT_DIR / "run_experiment.py"), "--check-catalogue", "--list"],
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, msg=proc.stderr)
        self.assertIn("probe-openal-x86", proc.stdout)
        self.assertIn("bench-openal-efx-32", proc.stdout)
        self.assertIn("app-openal-stkcop-bench", proc.stdout)

    def test_parsers_thresholds_and_ab_summary(self) -> None:
        metrics = mod.parse_dxca_metrics(
            "noise\n[dxca-metrics] bridge_unix_calls=4 rt_underruns=0 control_ring_stalls=0 ring_packets_sent=99\n"
        )
        self.assertEqual(metrics["ring_packets_sent"], 99)
        self.assertEqual(metrics["rt_underruns"], 0)
        self.assertEqual(
            mod.check_expected_metrics(metrics, {"rt_underruns": {"max": 0}, "ring_packets_sent": {"min": 10}}),
            [],
        )
        fails = mod.check_expected_metrics(
            {"rt_underruns": 2},
            {"rt_underruns": {"max": 0}, "control_ring_stalls": {"max": 0}},
        )
        self.assertEqual(len(fails), 2)

        bench = mod.parse_efx_bench(
            '[efx-bench] vendor="dxca" renderer="CoreAudio" voices=32 efx=1 ticks=240 '
            "api_mean_us=180.2 p50_us=165.0 p95_us=250.0 p99_us=310.0 max_us=420.0 playing=32\n"
        )
        self.assertIsNotNone(bench)
        assert bench is not None
        self.assertEqual(bench["voices"], 32)
        self.assertAlmostEqual(bench["p99_us"], 310.0)

        ab = mod.summarize_ab_pair(
            {"cpu_total_s": 3.0, "wall_s": 8.2, "efx_bench": {"p99_us": 4500.0}},
            {"cpu_total_s": 0.9, "wall_s": 8.0, "efx_bench": {"p99_us": 600.0}},
        )
        self.assertAlmostEqual(ab["cpu_speedup_x"], 3.333)
        self.assertAlmostEqual(ab["p99_speedup_x"], 7.5)

    def test_dry_run_ab_plan_and_live_native_bench(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            proc = subprocess.run(
                [
                    sys.executable,
                    str(SCRIPT_DIR / "run_experiment.py"),
                    "--app",
                    "bench-openal-efx-32",
                    "--mode",
                    "ab",
                    "--tap-wav",
                    "--trace-json",
                    "--dry-run",
                    "--out",
                    str(tmp_path / "ab_dry"),
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(proc.returncode, 0, msg=proc.stderr)
            plan = json.loads(proc.stdout)
            self.assertEqual(plan["legs"], ["baseline", "dxca"])
            self.assertTrue(plan["tap_wav"])
            self.assertTrue(plan["trace_json"])

            native_bin = REPO_ROOT / "build" / "tests" / "native" / "dxca-bench"
            if native_bin.is_file():
                out_dir = tmp_path / "native_run"
                live = subprocess.run(
                    [
                        sys.executable,
                        str(SCRIPT_DIR / "run_experiment.py"),
                        "--app",
                        "bench-dsp-native",
                        "--mode",
                        "dxca",
                        "--out",
                        str(out_dir),
                    ],
                    text=True,
                    capture_output=True,
                    check=False,
                )
                self.assertEqual(live.returncode, 0, msg=live.stderr)
                summary = json.loads((out_dir / "ab_summary.json").read_text(encoding="utf-8"))
                self.assertEqual(summary["legs"]["dxca"]["exit_code"], 0)


if __name__ == "__main__":
    unittest.main()
