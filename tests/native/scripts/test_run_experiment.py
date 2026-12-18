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
        midi_app = next(a for a in data["app"] if a["name"] == "harness-midi-winmm-x86")
        self.assertTrue(midi_app.get("virtual_midi_dest"))

        bad_data = json.loads(json.dumps(data))
        bad_data["app"][0]["virtual_midi_dest"] = "yes"
        self.assertTrue(any("virtual_midi_dest" in e for e in mod.validate_catalogue(bad_data)))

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

    def test_stage_mmdevapi_env_override_opt_in(self) -> None:
        env_default = mod.build_wine_env({}, "dxca", None, None, None, metrics=False)
        self.assertEqual(env_default["WINEDLLOVERRIDES"], "avrt,dxcaasio,openal32,dsound,dsdmo,winedxca=b")
        env_wasapi = mod.build_wine_env({"stage_mmdevapi": True}, "dxca", None, None, None, metrics=False)
        self.assertEqual(env_wasapi["WINEDLLOVERRIDES"], "avrt,dxcaasio,openal32,dsound,dsdmo,mmdevapi,winedxca=b")
        env_xa = mod.build_wine_env({"stage_xaudio2": True}, "dxca", None, None, None, metrics=False)
        self.assertEqual(
            env_xa["WINEDLLOVERRIDES"],
            "avrt,dxcaasio,openal32,dsound,dsdmo,xaudio2_0,xaudio2_1,xaudio2_2,xaudio2_3,xaudio2_4,"
            "xaudio2_5,xaudio2_6,xaudio2_7,xaudio2_8,xaudio2_9,xaudio2_9redist,"
            "x3daudio1_0,x3daudio1_1,x3daudio1_2,x3daudio1_3,x3daudio1_4,x3daudio1_5,x3daudio1_6,x3daudio1_7,"
            "xapofx1_0,xapofx1_1,xapofx1_2,xapofx1_3,xapofx1_4,xapofx1_5,winedxca=b",
        )
        env_dm = mod.build_wine_env({"stage_dmusic": True}, "dxca", None, None, None, metrics=False)
        self.assertEqual(
            env_dm["WINEDLLOVERRIDES"],
            "avrt,dxcaasio,openal32,dsound,dsdmo,dmusic,dmime,dmloader,dmsynth,dmband,dmstyle,dmcompos,dmscript,winedxca=b",
        )
        env_xact = mod.build_wine_env({"stage_xact": True}, "dxca", None, None, None, metrics=False)
        self.assertIn("xactengine3_7", env_xact["WINEDLLOVERRIDES"])
        self.assertIn("xactengine2_0", env_xact["WINEDLLOVERRIDES"])

    def test_stage_dxca_preserves_and_restores_wine_xaudio2(self) -> None:
        stage_script = REPO_ROOT / "scripts" / "wine" / "stage_dxca.py"
        xaudio2_dlls = ("xaudio2_7.dll", "xaudio2_9.dll", "xaudio2_9redist.dll", "x3daudio1_0.dll", "x3daudio1_7.dll", "xapofx1_0.dll", "xapofx1_5.dll")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            wine_root = root / "wine"
            unix_dst = wine_root / "lib" / "wine" / "aarch64-unix"
            pe_dst = wine_root / "lib" / "wine" / "i386-windows"
            unix_dst.mkdir(parents=True)
            pe_dst.mkdir(parents=True)
            for dll in xaudio2_dlls:
                (pe_dst / dll).write_bytes(f"ORIG-{dll}".encode("ascii"))

            unix_build = root / "ub"
            pe_build = root / "pb"
            (unix_build / "src" / "winedxca" / "unix").mkdir(parents=True)
            (pe_build / "src" / "winedxca" / "pe").mkdir(parents=True)
            (pe_build / "src" / "openal").mkdir(parents=True)
            (pe_build / "src" / "xaudio2").mkdir(parents=True)
            (unix_build / "src" / "winedxca" / "unix" / "winedxca.so").write_bytes(b"SO")
            (pe_build / "src" / "winedxca" / "pe" / "winedxca.dll").write_bytes(b"DXCA")
            (pe_build / "src" / "openal" / "openal32.dll").write_bytes(b"OAL")
            for dll in xaudio2_dlls:
                (pe_build / "src" / "xaudio2" / dll).write_bytes(f"DXCA-{dll}".encode("ascii"))

            p0 = subprocess.run(
                [sys.executable, str(stage_script), "--wine-root", str(wine_root), "--unstage"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p0.returncode, 0, msg=p0.stderr)
            for dll in xaudio2_dlls:
                self.assertEqual((pe_dst / dll).read_bytes(), f"ORIG-{dll}".encode("ascii"))

            p1 = subprocess.run(
                [
                    sys.executable,
                    str(stage_script),
                    "--wine-root",
                    str(wine_root),
                    "--unix-build-dir",
                    str(unix_build),
                    "--wow64-pe-build-dir",
                    str(pe_build),
                    "--include-xaudio2",
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p1.returncode, 0, msg=p1.stderr)
            for dll in xaudio2_dlls:
                self.assertEqual((pe_dst / dll).read_bytes(), f"DXCA-{dll}".encode("ascii"))
                self.assertTrue((pe_dst / f"{dll}.dxca_orig").is_file())
                self.assertTrue((pe_dst / f"{dll}.dxca_staged").is_file())

            p2 = subprocess.run(
                [sys.executable, str(stage_script), "--wine-root", str(wine_root), "--unstage"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p2.returncode, 0, msg=p2.stderr)
            for dll in xaudio2_dlls:
                self.assertEqual((pe_dst / dll).read_bytes(), f"ORIG-{dll}".encode("ascii"))
                self.assertFalse((pe_dst / f"{dll}.dxca_orig").exists())
                self.assertFalse((pe_dst / f"{dll}.dxca_staged").exists())

    def test_stage_dxca_preserves_and_restores_wine_mmdevapi(self) -> None:
        stage_script = REPO_ROOT / "scripts" / "wine" / "stage_dxca.py"
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            wine_root = root / "wine"
            unix_dst = wine_root / "lib" / "wine" / "aarch64-unix"
            pe_dst = wine_root / "lib" / "wine" / "i386-windows"
            unix_dst.mkdir(parents=True)
            pe_dst.mkdir(parents=True)
            orig_mm = pe_dst / "mmdevapi.dll"
            orig_mm.write_bytes(b"ORIG-WINE-MMDEVAPI")

            unix_build = root / "ub"
            pe_build = root / "pb"
            (unix_build / "src" / "winedxca" / "unix").mkdir(parents=True)
            (pe_build / "src" / "winedxca" / "pe").mkdir(parents=True)
            (pe_build / "src" / "openal").mkdir(parents=True)
            (pe_build / "src" / "wasapi").mkdir(parents=True)
            (unix_build / "src" / "winedxca" / "unix" / "winedxca.so").write_bytes(b"SO")
            (pe_build / "src" / "winedxca" / "pe" / "winedxca.dll").write_bytes(b"DXCA")
            (pe_build / "src" / "openal" / "openal32.dll").write_bytes(b"OAL")
            (pe_build / "src" / "wasapi" / "mmdevapi.dll").write_bytes(b"DXCA-MM")

            # Pre-run unstage must leave untouched Wine builtin mmdevapi.dll intact.
            p0 = subprocess.run(
                [sys.executable, str(stage_script), "--wine-root", str(wine_root), "--unstage"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p0.returncode, 0, msg=p0.stderr)
            self.assertEqual(orig_mm.read_bytes(), b"ORIG-WINE-MMDEVAPI")

            # Staging with --include-mmdevapi backs up and replaces mmdevapi.dll.
            p1 = subprocess.run(
                [
                    sys.executable,
                    str(stage_script),
                    "--wine-root",
                    str(wine_root),
                    "--unix-build-dir",
                    str(unix_build),
                    "--wow64-pe-build-dir",
                    str(pe_build),
                    "--include-mmdevapi",
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p1.returncode, 0, msg=p1.stderr)
            self.assertEqual(orig_mm.read_bytes(), b"DXCA-MM")
            self.assertTrue((pe_dst / "mmdevapi.dll.dxca_orig").is_file())
            self.assertTrue((pe_dst / "mmdevapi.dll.dxca_staged").is_file())

            # Unstaging restores original bytes and leaves no sidecar markers or winedxca files.
            p2 = subprocess.run(
                [sys.executable, str(stage_script), "--wine-root", str(wine_root), "--unstage"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p2.returncode, 0, msg=p2.stderr)
            self.assertEqual(orig_mm.read_bytes(), b"ORIG-WINE-MMDEVAPI")
            self.assertFalse((pe_dst / "mmdevapi.dll.dxca_orig").exists())
            self.assertFalse((pe_dst / "mmdevapi.dll.dxca_staged").exists())
            self.assertFalse((pe_dst / "winedxca.dll").exists())
            self.assertFalse((unix_dst / "winedxca.so").exists())

    def test_stage_dxca_preserves_and_restores_dmusic_and_xact(self) -> None:
        stage_script = REPO_ROOT / "scripts" / "wine" / "stage_dxca.py"
        dm_dlls = ("dmusic.dll", "dmime.dll", "dmloader.dll", "dmsynth.dll")
        xact_dlls = ("xactengine2_0.dll", "xactengine3_7.dll")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            wine_root = root / "wine"
            unix_dst = wine_root / "lib" / "wine" / "aarch64-unix"
            pe_dst = wine_root / "lib" / "wine" / "i386-windows"
            unix_dst.mkdir(parents=True)
            pe_dst.mkdir(parents=True)
            for dll in (*dm_dlls, *xact_dlls):
                (pe_dst / dll).write_bytes(f"ORIG-{dll}".encode("ascii"))

            unix_build = root / "ub"
            pe_build = root / "pb"
            (unix_build / "src" / "winedxca" / "unix").mkdir(parents=True)
            (pe_build / "src" / "winedxca" / "pe").mkdir(parents=True)
            (pe_build / "src" / "openal").mkdir(parents=True)
            (pe_build / "src" / "dmusic").mkdir(parents=True)
            (pe_build / "src" / "xact").mkdir(parents=True)
            (unix_build / "src" / "winedxca" / "unix" / "winedxca.so").write_bytes(b"SO")
            (pe_build / "src" / "winedxca" / "pe" / "winedxca.dll").write_bytes(b"DXCA")
            (pe_build / "src" / "openal" / "openal32.dll").write_bytes(b"OAL")
            for dll in dm_dlls:
                (pe_build / "src" / "dmusic" / dll).write_bytes(f"DXCA-{dll}".encode("ascii"))
            for dll in xact_dlls:
                (pe_build / "src" / "xact" / dll).write_bytes(f"DXCA-{dll}".encode("ascii"))

            p1 = subprocess.run(
                [
                    sys.executable,
                    str(stage_script),
                    "--wine-root",
                    str(wine_root),
                    "--unix-build-dir",
                    str(unix_build),
                    "--wow64-pe-build-dir",
                    str(pe_build),
                    "--include-dmusic",
                    "--include-xact",
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p1.returncode, 0, msg=p1.stderr)
            for dll in (*dm_dlls, *xact_dlls):
                self.assertEqual((pe_dst / dll).read_bytes(), f"DXCA-{dll}".encode("ascii"))
                self.assertTrue((pe_dst / f"{dll}.dxca_orig").is_file())
                self.assertTrue((pe_dst / f"{dll}.dxca_staged").is_file())

            p2 = subprocess.run(
                [sys.executable, str(stage_script), "--wine-root", str(wine_root), "--unstage"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p2.returncode, 0, msg=p2.stderr)
            for dll in (*dm_dlls, *xact_dlls):
                self.assertEqual((pe_dst / dll).read_bytes(), f"ORIG-{dll}".encode("ascii"))
                self.assertFalse((pe_dst / f"{dll}.dxca_orig").exists())
                self.assertFalse((pe_dst / f"{dll}.dxca_staged").exists())


if __name__ == "__main__":
    unittest.main()
