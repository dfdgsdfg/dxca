#!/usr/bin/env python3
"""Tests for tests/verification/hunt/hunt_ephyra.py."""

from __future__ import annotations

import json
import os
import random
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
SCRIPT_DIR = REPO_ROOT / "tests" / "verification" / "hunt"
sys.path.insert(0, str(SCRIPT_DIR))

import hunt_ephyra as mod  # noqa: E402


class HuntEphyraTest(unittest.TestCase):
    def test_pure_mutation_reduction_and_digest(self) -> None:
        rng = random.Random(42)
        seq = (3, 0, 1, 4, 2, 6)
        mut = mod.mutate_trace(seq, (0, 1, 2, 3, 4, 5, 6), 4, 16, rng)
        self.assertGreaterEqual(len(mut), 4)
        self.assertLessEqual(len(mut), 16)
        self.assertEqual(len(mod.trace_digest(seq)), 64)

        # Reduce (3, 0, 1, 4, 2, 6) down to the minimal prefix containing [3, 0, 1, 4].
        reduced = mod.reduce_trace(seq, 4, lambda cand: cand[:4] == (3, 0, 1, 4))
        self.assertEqual(reduced, (3, 0, 1, 4))

    def test_live_ephyra_campaign_and_replay_if_built(self) -> None:
        lib_path = mod.DEFAULT_LIB
        strict = os.environ.get("DXCA_VERIFY_STRICT", "").strip() not in ("", "0")
        if not lib_path.is_file():
            if strict:
                self.fail(f"DXCA_VERIFY_STRICT=1 but {lib_path} is not built")
            self.skipTest(f"{lib_path} not built in default tree")

        with tempfile.TemporaryDirectory() as tmp:
            out_dir = Path(tmp) / "campaign"
            run_proc = subprocess.run(
                [
                    sys.executable,
                    str(SCRIPT_DIR / "hunt_ephyra.py"),
                    "--target",
                    "all",
                    "--cases",
                    "48",
                    "--out",
                    str(out_dir),
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(run_proc.returncode, 0, msg=run_proc.stderr)
            self.assertTrue((out_dir / "MANIFEST.toml").is_file())
            report_path = out_dir / "report.json"
            self.assertTrue(report_path.is_file())
            report = json.loads(report_path.read_text(encoding="utf-8"))
            self.assertEqual(report["status"], "passed")
            self.assertEqual(
                set(report["results"].keys()),
                {
                    "control_ring",
                    "epoch_lifetime",
                    "circular_cursor",
                    "capture_ring",
                    "hot_switch",
                    "wasapi_ring",
                    "asio_pump",
                    "midi_in_fifo",
                    "xaudio2_graph",
                },
            )

            replay_proc = subprocess.run(
                [
                    sys.executable,
                    str(SCRIPT_DIR / "hunt_ephyra.py"),
                    "--replay",
                    str(report_path),
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(replay_proc.returncode, 0, msg=replay_proc.stderr)
            self.assertIn("replay ok: circular_cursor/unsafe_divergence", replay_proc.stdout)
            self.assertIn("replay ok: capture_ring/overrun_churn", replay_proc.stdout)
            self.assertIn("replay ok: hot_switch/reconfig_churn", replay_proc.stdout)
            self.assertIn("replay ok: wasapi_ring/event_signals", replay_proc.stdout)
            self.assertIn("replay ok: asio_pump/buffer_switches", replay_proc.stdout)
            self.assertIn("replay ok: midi_in_fifo/midi_drops", replay_proc.stdout)
            self.assertIn("replay ok: xaudio2_graph/xa2_buffers", replay_proc.stdout)


if __name__ == "__main__":
    unittest.main()
