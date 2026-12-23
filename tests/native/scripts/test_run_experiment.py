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
TOOLS_DIR = REPO_ROOT / "scripts" / "tools"
sys.path.insert(0, str(SCRIPT_DIR))
sys.path.insert(0, str(TOOLS_DIR))

import cleanup_dxca_temp_prefixes as cleanup_mod  # noqa: E402
import run_experiment as mod  # noqa: E402
import sfiv_config as sfiv_mod  # noqa: E402
import wild_conditions as wild_mod  # noqa: E402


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

        bad_wt = json.loads(json.dumps(data))
        bad_wt["app"][0]["expected_wav_tap"] = {"min_rms": -0.1, "unknown_key": 1}
        wt_errs = mod.validate_catalogue(bad_wt)
        self.assertTrue(any("min_rms" in e for e in wt_errs))
        self.assertTrue(any("unknown_key" in e for e in wt_errs))

    def test_check_expected_wav_tap(self) -> None:
        good = {
            "frames": 8192,
            "rms": 0.18,
            "peak": 0.5,
            "clipped_samples": 0,
            "silent": False,
            "dc_offset_per_channel": [0.001, -0.002],
        }
        spec = {"min_frames": 1024, "min_rms": 0.005, "max_peak": 0.99, "max_clipped": 4, "max_dc": 0.05}
        self.assertEqual(mod.check_expected_wav_tap(good, None, spec), [])
        self.assertTrue(mod.check_expected_wav_tap(None, None, spec))
        self.assertTrue(mod.check_expected_wav_tap(good, "corrupt wav", spec))
        dead = dict(good, rms=0.0, peak=0.0, silent=True)
        dead_fails = mod.check_expected_wav_tap(dead, None, spec)
        self.assertTrue(any("silent" in f for f in dead_fails))
        self.assertTrue(any("rms" in f for f in dead_fails))
        clipped = dict(good, peak=1.0, clipped_samples=50, dc_offset_per_channel=[0.2, 0.0])
        clip_fails = mod.check_expected_wav_tap(clipped, None, spec)
        self.assertTrue(any("peak" in f for f in clip_fails))
        self.assertTrue(any("clipped_samples" in f for f in clip_fails))
        self.assertTrue(any("max_abs_dc" in f for f in clip_fails))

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

    def test_stage_dxca_prefix_backups_and_legacy_recovery(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            wine = root / "wine"
            pe = wine / "lib/wine/i386-windows"
            prefix = root / "prefix"
            wow = prefix / "drive_c/windows/syswow64"
            build = root / "build"
            for directory in (pe, wine / "lib/wine/aarch64-unix", wow):
                directory.mkdir(parents=True)
            for rel in ("winedxca/unix/winedxca.so", "winedxca/pe/winedxca.dll",
                        "openal/openal32.dll", "dsound/dsound.dll", "avrt/avrt.dll"):
                src = build / "src" / rel
                src.parent.mkdir(parents=True)
                src.write_bytes(b"DXCA_BINARY_V1-new")
            cmd = [sys.executable, str(mod.STAGE_SCRIPT), "--wine-root", str(wine),
                   "--prefix", str(prefix)]
            stage = [*cmd, "--unix-build-dir", str(build), "--wow64-pe-build-dir", str(build)]
            unstage = [*cmd, "--unstage"]
            ds = pe / "dsound.dll"
            link = wow / ds.name
            ds.write_bytes(b"wine-dsound")
            link.symlink_to(ds)
            (pe / "avrt.dll").write_bytes(b"wine-avrt")
            # A prefix created from a staged Wine root can inherit a previous build.
            (wow / "avrt.dll").write_bytes(b"old-winedxca.dll")
            (wow / "openal32.dll").write_bytes(b"DXCA_BINARY_V1-new")
            for _ in range(2):
                subprocess.run(stage, check=True, capture_output=True)
                self.assertFalse(link.is_symlink())
                self.assertEqual((wow / "dsound.dll.dxca_orig").readlink(), ds)
                self.assertEqual((wow / "avrt.dll.dxca_orig").read_bytes(), b"wine-avrt")
                self.assertFalse((wow / "openal32.dll.dxca_orig").exists())
            # An in-place Wine update supersedes the previous install.
            (pe / "avrt.dll").write_bytes(b"wine-upgrade")
            subprocess.run(stage, check=True, capture_output=True)
            self.assertEqual((pe / "avrt.dll.dxca_orig.1").read_bytes(), b"wine-avrt")
            subprocess.run(unstage, check=True, capture_output=True)
            self.assertEqual(link.readlink(), ds)
            self.assertEqual(link.read_bytes(), b"wine-dsound")
            self.assertEqual((pe / "avrt.dll").read_bytes(), b"wine-upgrade")
            self.assertFalse((wow / "openal32.dll").exists())

            # Legacy markers and poisoned backups must fail before any unstage writes.
            link.unlink()
            for directory in (pe, wow):
                (directory / "dsound.dll").write_bytes(b"old-winedxca.dll")
                (directory / "dsound.dll.dxca_staged").write_text("staged\n")
            (wow / "dsound.dll.dxca_orig").write_bytes(b"old-winedxca.dll")
            subprocess.run(stage, check=True, capture_output=True)
            failed = subprocess.run(unstage, capture_output=True, text=True)
            self.assertNotEqual(failed.returncode, 0)
            self.assertIn("dsound.dll", failed.stderr)
            self.assertTrue((pe / "winedxca.dll").exists())
            self.assertEqual(ds.read_bytes(), b"DXCA_BINARY_V1-new")
            self.assertEqual(link.read_bytes(), ds.read_bytes())
            # Seed the missing Wine original and recover both locations.
            (pe / "dsound.dll.dxca_orig").write_bytes(b"recovered-wine")
            (pe / "avrt.dll").write_bytes(b"another-wine-upgrade")
            subprocess.run(unstage, check=True, capture_output=True)
            self.assertEqual(ds.read_bytes(), b"recovered-wine")
            self.assertEqual(link.read_bytes(), b"recovered-wine")
            self.assertEqual((pe / "avrt.dll").read_bytes(), b"another-wine-upgrade")
            self.assertFalse((wow / "dsound.dll.dxca_orig").exists())

            # Older dsdmo has no bridge import and a stale backup in both places.
            clean = root / "clean"
            stock = clean / "lib/wine/i386-windows"
            stock.mkdir(parents=True)
            for directory in (pe, wow):
                (directory / "dsdmo.dll").write_bytes(b"DXCA_BINARY_V1-new")
                (directory / "dsdmo.dll.dxca_orig").write_bytes(b"old-DxcaDmoBase")
                (directory / "dsdmo.dll.dxca_staged").write_text("staged\n")
            recover = [*unstage, "--original-wine-root", str(clean)]
            (stock / "dsdmo.dll").write_bytes(b"DXCA_BINARY_V1-bad")
            self.assertEqual(subprocess.run(recover, capture_output=True).returncode, 2)
            (stock / "dsdmo.dll").write_bytes(b"wine-dsdmo")
            subprocess.run(recover, check=True, capture_output=True)
            for directory in (pe, wow):
                self.assertEqual((directory / "dsdmo.dll").read_bytes(), b"wine-dsdmo")
                self.assertEqual((directory / "dsdmo.dll.dxca_orig.1").read_bytes(), b"old-DxcaDmoBase")
            self.assertEqual((stock / "dsdmo.dll").read_bytes(), b"wine-dsdmo")

            # Distinguish an explicitly empty slot from a lost backup even
            # after successive installs have written checksum markers.
            link.unlink()
            for _ in range(2):
                subprocess.run(stage, check=True, capture_output=True)
            (pe / "dsound.dll.dxca_orig").unlink()
            self.assertEqual(subprocess.run(unstage, capture_output=True).returncode, 2)
            (stock / "dsound.dll").write_bytes(b"wine-dsound")
            subprocess.run(recover, check=True, capture_output=True)
            self.assertEqual(ds.read_bytes(), b"wine-dsound")
            self.assertFalse(link.exists())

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
        xact_dlls = ("xactengine2_0.dll", "xactengine2_9.dll", "xactengine3_7.dll")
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

            command = [
                sys.executable, str(stage_script), "--wine-root", str(wine_root),
                "--unix-build-dir", str(unix_build), "--wow64-pe-build-dir", str(pe_build),
            ]
            for invalid in ("xactengine3_6.dll", "../other.dll"):
                result = subprocess.run([*command, "--include-xact", invalid], capture_output=True)
                self.assertEqual(result.returncode, 2)
                self.assertFalse((pe_dst / "winedxca.dll").exists())
            selected = "xactengine2_9.dll"
            subprocess.run([*command, "--include-xact", selected], capture_output=True, check=True)
            for dll in xact_dlls:
                expected = "DXCA" if dll == selected else "ORIG"
                self.assertEqual((pe_dst / dll).read_bytes(), f"{expected}-{dll}".encode("ascii"))
                self.assertEqual((pe_dst / f"{dll}.dxca_orig").exists(), dll == selected)

            p1 = subprocess.run(
                [*command, "--include-dmusic", "--include-xact"],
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

    def test_wild_catalogue_entries_dry_run_and_launchers(self) -> None:
        data = mod.load_catalogue()
        wild_apps = [a for a in data["app"] if a.get("source_kind") == "external-application"]
        self.assertGreaterEqual(len(wild_apps), 10)

        # Validate rejection of invalid new wild fields.
        bad = json.loads(json.dumps(data))
        bad["app"][0]["launcher"] = "experiments/launchers/nonexistent.sh"
        bad["app"][0]["launcher_env"] = {"A": 123}
        bad["app"][0]["allow_timeout"] = "yes"
        bad["app"][0]["install_drive_letter"] = "dd"
        bad_errs = mod.validate_catalogue(bad)
        self.assertTrue(any("missing launcher script" in e for e in bad_errs))
        self.assertTrue(any("launcher_env" in e for e in bad_errs))
        self.assertTrue(any("allow_timeout" in e for e in bad_errs))
        self.assertTrue(any("install_drive_letter" in e for e in bad_errs))

        # Verify --list --wild-only shows wild entries only.
        lst = subprocess.run(
            [sys.executable, str(SCRIPT_DIR / "run_experiment.py"), "--list", "--wild-only"],
            text=True,
            capture_output=True,
            check=False,
        )
        self.assertEqual(lst.returncode, 0, msg=lst.stderr)
        self.assertIn("app-xaudio2-heaven-bench", lst.stdout)
        self.assertIn("app-dsound-ffxi-bench3", lst.stdout)
        self.assertNotIn("probe-openal-x86", lst.stdout)

        # Dry-run every wild app and assert zero prefixes or output directories are created.
        with tempfile.TemporaryDirectory() as tmp:
            out_root = Path(tmp) / "dry_outputs"
            for app in wild_apps:
                out_dir = out_root / app["name"]
                proc = subprocess.run(
                    [
                        sys.executable,
                        str(SCRIPT_DIR / "run_experiment.py"),
                        "--app",
                        app["name"],
                        "--mode",
                        "ab",
                        "--tap-wav",
                        "--dry-run",
                        "--out",
                        str(out_dir),
                    ],
                    text=True,
                    capture_output=True,
                    check=False,
                )
                self.assertEqual(proc.returncode, 0, msg=f"{app['name']}: {proc.stderr}")
                plan = json.loads(proc.stdout)
                self.assertEqual(plan["app"], app["name"])
                self.assertEqual(plan["legs"], ["baseline", "dxca"])
                self.assertTrue(plan["launcher"] and Path(plan["launcher"]).is_file())
                self.assertTrue(plan["auto_temp_prefix"])
                self.assertFalse(out_dir.exists())
                self.assertFalse(Path(plan["prefix"]).exists())

        # Verify syntax of every committed launcher shell script.
        launchers = sorted((REPO_ROOT / "experiments" / "launchers").glob("*.sh"))
        self.assertGreaterEqual(len(launchers), 10)
        for sh in launchers:
            chk = subprocess.run(["bash", "-n", str(sh)], text=True, capture_output=True, check=False)
            self.assertEqual(chk.returncode, 0, msg=f"{sh.name}: {chk.stderr}")

    def test_wild_conditions_sfiv_config_and_prefix_cleanup(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            leg_dir = Path(tmp) / "dxca"
            leg_dir.mkdir()
            (leg_dir / "xray_engine.log").write_text(
                "SOUND: Selected device is dxca CoreAudio\n* sound: EAX 2.0 extension: present\n",
                encoding="utf-8",
            )
            c_cop = wild_mod.evaluate_wild_conditions(
                "app-openal-stkcop-bench",
                "dxca",
                "[stkcop] config: lane=day preset=high renderer=renderer_r2.5 vid_mode=1280x720 snd_efx=on snd_targets=32\n",
                "",
                leg_dir,
                {"ring_packets_sent": 1000, "rt_underruns": 0, "control_ring_stalls": 0},
            )
            assert c_cop is not None
            self.assertTrue(c_cop["selected_dxca_device"])
            self.assertTrue(c_cop["eax2_present"])
            self.assertEqual(c_cop["errors"], [])

            (leg_dir / "heaven_log.html").write_text(
                "XAudio2 initialized\nPhoronix running\n", encoding="utf-8"
            )
            c_hv = wild_mod.evaluate_wild_conditions(
                "app-xaudio2-heaven-bench",
                "dxca",
                "[heaven] launch=auto sound_app=xaudio2 quality=high resolution=1280x720\n[heaven] phoronix=running\n",
                "",
                leg_dir,
                {"ring_packets_sent": 500, "rt_underruns": 0, "control_ring_stalls": 0},
            )
            assert c_hv is not None
            self.assertEqual(c_hv["sound_app"], "xaudio2")
            self.assertTrue(c_hv["sound_init_xaudio2"])
            self.assertTrue(c_hv["phoronix_running"])

            c_3d = wild_mod.evaluate_wild_conditions(
                "app-dsound-3dmark03",
                "dxca",
                "[3dmark-lane] product=03 lane=sound source=preset\n[3dmark03] fmod-dialog=dismissed\n",
                "",
                leg_dir,
                {},
            )
            assert c_3d is not None
            self.assertTrue(c_3d["fmod_dialog_dismissed"])
            self.assertTrue(c_3d["errors"])

            (leg_dir / "sanctuary_log.html").write_text(
                "OpenAL vendor: dxca\nFound ALC_EXT_EFX\nFound EFX Reverb\nPhoronix running\n",
                encoding="utf-8",
            )
            c_san = wild_mod.evaluate_wild_conditions(
                "app-openal-sanctuary-bench",
                "dxca",
                "[sanctuary] launch=auto sound_app=openal resolution=1280x720\n[sanctuary] phoronix=running\n",
                "",
                leg_dir,
                {"ring_packets_sent": 420, "rt_underruns": 0, "control_ring_stalls": 0},
            )
            assert c_san is not None
            self.assertEqual(c_san["sound_app"], "openal")
            self.assertTrue(c_san["sound_init_openal"])
            self.assertTrue(c_san["efx_found"])
            self.assertTrue(c_san["phoronix_running"])

            c_dmc4 = wild_mod.evaluate_wild_conditions(
                "app-dsound-dmc4-bench",
                "dxca",
                "[dmc4] launch=auto resolution=1280x720\n[dmc4] menu-enter=sent\n",
                "",
                leg_dir,
                {"ring_packets_sent": 100, "rt_underruns": 0, "control_ring_stalls": 0},
            )
            assert c_dmc4 is not None
            self.assertEqual(c_dmc4["launch"], "auto")
            self.assertTrue(c_dmc4["menu_enter_sent"])

            c_2001 = wild_mod.evaluate_wild_conditions(
                "app-dsound-3dmark2001se",
                "dxca",
                "[3dmark2001se] mode=benchmark\n",
                "",
                leg_dir,
                {"ring_packets_sent": 80, "rt_underruns": 0, "control_ring_stalls": 0},
            )
            assert c_2001 is not None
            self.assertEqual(c_2001["mode"], "benchmark")

            # Pure in-memory SFIV INI update check
            ini = sfiv_mod.update_display_config(b"[SOUND]\r\nVolume=10\r\n", "1280x800", True)
            self.assertIn(b"[DISPLAY]", ini)
            self.assertIn(b"Resolution=1280x800", ini)
            self.assertIn(b"VSync=OFF", ini)

            # Isolated temp prefix cleanup check
            fake_root = Path(tmp) / "fake_prefixes"
            (fake_root / "dxca-exp-20261220-test-1").mkdir(parents=True)
            (fake_root / "dxca-exp-20261220-test-1" / "dummy.bin").write_bytes(b"0123456789")
            (fake_root / "unrelated-dir").mkdir()
            found = cleanup_mod.find_prefixes(fake_root, older_than_minutes=0.0)
            self.assertEqual(len(found), 1)
            d_dry, f_dry = cleanup_mod.cleanup_prefixes(found, dry_run=True)
            self.assertEqual((d_dry, f_dry), (1, 10))
            self.assertTrue((fake_root / "dxca-exp-20261220-test-1").exists())
            d_real, f_real = cleanup_mod.cleanup_prefixes(found, dry_run=False)
            self.assertEqual((d_real, f_real), (1, 10))
            self.assertFalse((fake_root / "dxca-exp-20261220-test-1").exists())
            self.assertTrue((fake_root / "unrelated-dir").exists())


if __name__ == "__main__":
    unittest.main()
