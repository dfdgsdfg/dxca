#!/usr/bin/env python3
"""Tests for scripts/tools/package_release.py and packaging/install.sh coexistence."""

from __future__ import annotations

import hashlib
import json
import os
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
PACKAGE_SCRIPT = REPO_ROOT / "scripts" / "tools" / "package_release.py"
STAMP_SCRIPT = REPO_ROOT / "scripts" / "tools" / "stamp_wine_builtin.py"
INSTALL_SH = REPO_ROOT / "packaging" / "install.sh"
WINE_BUILTIN_SIG = b"Wine builtin DLL" + b"\x00" * 16


def make_minimal_pe(e_lfanew: int = 0x80) -> bytearray:
    buf = bytearray(max(e_lfanew + 0x40, 0x100))
    buf[0:2] = b"MZ"
    struct.pack_into("<I", buf, 0x3C, e_lfanew)
    if e_lfanew + 4 <= len(buf):
        buf[e_lfanew : e_lfanew + 4] = b"PE\x00\x00"
    return buf


class TestPackaging(unittest.TestCase):
    def test_bundle_install_uninstall_and_dxmt9_coexistence(self) -> None:
        dlls = (
            "winedxca.dll",
            "openal32.dll",
            "dsound.dll",
            "mmdevapi.dll",
            "sapi.dll",
            "xaudio2_7.dll",
            "xaudio2_9.dll",
            "xaudio2_9redist.dll",
            "x3daudio1_7.dll",
        )
        rel_map = {
            "winedxca.dll": Path("src/winedxca/pe/winedxca.dll"),
            "openal32.dll": Path("src/openal/openal32.dll"),
            "dsound.dll": Path("src/dsound/dsound.dll"),
            "mmdevapi.dll": Path("src/wasapi/mmdevapi.dll"),
            "sapi.dll": Path("src/sapi/sapi.dll"),
            "xaudio2_7.dll": Path("src/xaudio2/xaudio2_7.dll"),
            "xaudio2_9.dll": Path("src/xaudio2/xaudio2_9.dll"),
            "xaudio2_9redist.dll": Path("src/xaudio2/xaudio2_9redist.dll"),
            "x3daudio1_7.dll": Path("src/xaudio2/x3daudio1_7.dll"),
        }

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            u_arm64 = root / "u-arm64"
            p_x86 = root / "p-x86"
            (u_arm64 / "src" / "winedxca" / "unix").mkdir(parents=True)
            (u_arm64 / "src" / "winedxca" / "unix" / "winedxca.so").write_bytes(b"FAKE-SO-ARM64")
            for dll in dlls:
                src = p_x86 / rel_map[dll]
                src.parent.mkdir(parents=True, exist_ok=True)
                src.write_bytes(f"DXCA-{dll}".encode("ascii"))

            bundle_dir = root / "release_bundle"
            p_pkg = subprocess.run(
                [
                    sys.executable,
                    str(PACKAGE_SCRIPT),
                    "--out",
                    str(bundle_dir),
                    "--unix-arm64",
                    str(u_arm64),
                    "--unix-x64",
                    str(root / "missing-u-x64"),
                    "--pe-x86",
                    str(p_x86),
                    "--pe-x64",
                    str(root / "missing-p-x64"),
                    "--pe-arm64ec",
                    str(root / "missing-p-arm64ec"),
                    "--pe-arm64",
                    str(root / "missing-p-arm64"),
                    "--pe-arm64x",
                    str(root / "missing-p-arm64x"),
                    "--skip-install-name-audit",
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_pkg.returncode, 0, msg=p_pkg.stderr)
            manifest = json.loads((bundle_dir / "manifest.json").read_text(encoding="utf-8"))
            self.assertEqual(manifest["arches"]["unix"], ["aarch64-unix"])
            self.assertEqual(manifest["arches"]["pe"], ["i386-windows"])
            self.assertIn("LICENSE", manifest["files"])
            self.assertIn("THIRD_PARTY_NOTICES.md", manifest["files"])
            for rel, meta in manifest["files"].items():
                digest = hashlib.sha256((bundle_dir / rel).read_bytes()).hexdigest()
                self.assertEqual(digest, meta["sha256"])

            # Fake Wine root + prefix with preexisting dxmt9 graphics translators and Wine builtins.
            wine_root = root / "wine"
            (wine_root / "lib" / "wine" / "aarch64-unix").mkdir(parents=True)
            (wine_root / "lib" / "wine" / "i386-windows").mkdir(parents=True)
            (wine_root / "lib" / "wine" / "aarch64-unix" / "winemetal_dxmt9.so").write_bytes(b"DXMT9-SO")
            (wine_root / "lib" / "wine" / "i386-windows" / "d3d9.dll").write_bytes(b"DXMT9-D3D9")
            (wine_root / "lib" / "wine" / "i386-windows" / "winemetal_dxmt9.dll").write_bytes(b"DXMT9-DLL")
            (wine_root / "lib" / "wine" / "i386-windows" / "dsound.dll").write_bytes(b"ORIG-WINE-DSOUND")
            (wine_root / "lib" / "wine" / "i386-windows" / "mmdevapi.dll").write_bytes(b"ORIG-WINE-MMDEV")
            (wine_root / "lib" / "wine" / "i386-windows" / "xaudio2_7.dll").write_bytes(b"ORIG-WINE-XA7")

            prefix = root / "pfx"
            (prefix / "drive_c" / "windows" / "syswow64").mkdir(parents=True)
            (prefix / "drive_c" / "windows" / "syswow64" / "d3d9.dll").write_bytes(b"DXMT9-PFX-D3D9")
            (prefix / "drive_c" / "windows" / "syswow64" / "dsound.dll").write_bytes(b"ORIG-PFX-DSOUND")

            install_sh = bundle_dir / "install.sh"
            p_inst = subprocess.run(
                [
                    "bash",
                    str(install_sh),
                    "--wine-root",
                    str(wine_root),
                    "--prefix",
                    str(prefix),
                    "--include-mmdevapi",
                    "--include-xaudio2",
                    "--include-sapi",
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_inst.returncode, 0, msg=p_inst.stderr)
            self.assertEqual((wine_root / "lib" / "wine" / "i386-windows" / "dsound.dll").read_bytes(), b"DXCA-dsound.dll")
            self.assertEqual((wine_root / "lib" / "wine" / "i386-windows" / "mmdevapi.dll").read_bytes(), b"DXCA-mmdevapi.dll")
            self.assertEqual((wine_root / "lib" / "wine" / "i386-windows" / "sapi.dll").read_bytes(), b"DXCA-sapi.dll")
            self.assertEqual((wine_root / "lib" / "wine" / "i386-windows" / "xaudio2_7.dll").read_bytes(), b"DXCA-xaudio2_7.dll")
            self.assertEqual((prefix / "drive_c" / "windows" / "syswow64" / "dsound.dll").read_bytes(), b"DXCA-dsound.dll")
            # Orthogonal dxmt9 coexistence check.
            self.assertEqual((wine_root / "lib" / "wine" / "i386-windows" / "d3d9.dll").read_bytes(), b"DXMT9-D3D9")
            self.assertEqual((wine_root / "lib" / "wine" / "aarch64-unix" / "winemetal_dxmt9.so").read_bytes(), b"DXMT9-SO")
            self.assertEqual((prefix / "drive_c" / "windows" / "syswow64" / "d3d9.dll").read_bytes(), b"DXMT9-PFX-D3D9")

            # Uninstall must restore all backed-up audio builtins while keeping dxmt9 intact.
            p_un = subprocess.run(
                ["bash", str(install_sh), "--wine-root", str(wine_root), "--prefix", str(prefix), "--uninstall"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_un.returncode, 0, msg=p_un.stderr)
            self.assertEqual((wine_root / "lib" / "wine" / "i386-windows" / "dsound.dll").read_bytes(), b"ORIG-WINE-DSOUND")
            self.assertEqual((wine_root / "lib" / "wine" / "i386-windows" / "mmdevapi.dll").read_bytes(), b"ORIG-WINE-MMDEV")
            self.assertEqual((wine_root / "lib" / "wine" / "i386-windows" / "xaudio2_7.dll").read_bytes(), b"ORIG-WINE-XA7")
            self.assertEqual((prefix / "drive_c" / "windows" / "syswow64" / "dsound.dll").read_bytes(), b"ORIG-PFX-DSOUND")
            self.assertFalse((wine_root / "lib" / "wine" / "i386-windows" / "winedxca.dll").exists())
            self.assertFalse((wine_root / "lib" / "wine" / "aarch64-unix" / "winedxca.so").exists())
            self.assertEqual((wine_root / "lib" / "wine" / "i386-windows" / "d3d9.dll").read_bytes(), b"DXMT9-D3D9")

    def test_legacy_staged_marker_wine_upgrade_preserves_newer_dll(self) -> None:
        dlls = ("winedxca.dll", "openal32.dll", "dsound.dll")
        rel_map = {
            "winedxca.dll": Path("src/winedxca/pe/winedxca.dll"),
            "openal32.dll": Path("src/openal/openal32.dll"),
            "dsound.dll": Path("src/dsound/dsound.dll"),
        }
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            u_arm64 = root / "u-arm64"
            p_x86 = root / "p-x86"
            (u_arm64 / "src" / "winedxca" / "unix").mkdir(parents=True)
            (u_arm64 / "src" / "winedxca" / "unix" / "winedxca.so").write_bytes(b"FAKE-SO-DXCA_BINARY_V1")
            for dll in dlls:
                src = p_x86 / rel_map[dll]
                src.parent.mkdir(parents=True, exist_ok=True)
                src.write_bytes(f"DXCA_BINARY_V1-{dll}".encode("ascii"))

            bundle_dir = root / "bundle"
            p_pkg = subprocess.run(
                [
                    sys.executable,
                    str(PACKAGE_SCRIPT),
                    "--out",
                    str(bundle_dir),
                    "--unix-arm64",
                    str(u_arm64),
                    "--unix-x64",
                    str(root / "missing-u-x64"),
                    "--pe-x86",
                    str(p_x86),
                    "--pe-x64",
                    str(root / "missing-p-x64"),
                    "--pe-arm64ec",
                    str(root / "missing-p-arm64ec"),
                    "--pe-arm64",
                    str(root / "missing-p-arm64"),
                    "--pe-arm64x",
                    str(root / "missing-p-arm64x"),
                    "--skip-install-name-audit",
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_pkg.returncode, 0, msg=p_pkg.stderr)

            wine_root = root / "wine"
            pe_dir = wine_root / "lib" / "wine" / "i386-windows"
            (wine_root / "lib" / "wine" / "aarch64-unix").mkdir(parents=True)
            pe_dir.mkdir(parents=True)
            # Simulate legacy v0.2.0 install ("staged" marker) followed by an in-place Wine upgrade.
            (pe_dir / "dsound.dll.dxca_orig").write_bytes(b"OLD-WINE-DSOUND")
            (pe_dir / "dsound.dll.dxca_staged").write_text("staged\n", encoding="utf-8")
            (pe_dir / "dsound.dll").write_bytes(b"NEW-WINE-DSOUND")

            install_sh = bundle_dir / "install.sh"
            p_inst = subprocess.run(
                ["bash", str(install_sh), "--wine-root", str(wine_root)],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_inst.returncode, 0, msg=p_inst.stderr)
            self.assertEqual((pe_dir / "dsound.dll").read_bytes(), b"DXCA_BINARY_V1-dsound.dll")
            self.assertEqual((pe_dir / "dsound.dll.dxca_orig").read_bytes(), b"NEW-WINE-DSOUND")
            self.assertEqual((pe_dir / "dsound.dll.dxca_orig.1").read_bytes(), b"OLD-WINE-DSOUND")

            p_un = subprocess.run(
                ["bash", str(install_sh), "--wine-root", str(wine_root), "--uninstall"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_un.returncode, 0, msg=p_un.stderr)
            self.assertEqual((pe_dir / "dsound.dll").read_bytes(), b"NEW-WINE-DSOUND")

    def test_arm64x_bundle_packaging_and_system32_install(self) -> None:
        dlls = ("winedxca.dll", "openal32.dll", "dsound.dll", "mmdevapi.dll", "xaudio2_9redist.dll")
        rel_map = {
            "winedxca.dll": Path("src/winedxca/pe/winedxca.dll"),
            "openal32.dll": Path("src/openal/openal32.dll"),
            "dsound.dll": Path("src/dsound/dsound.dll"),
            "mmdevapi.dll": Path("src/wasapi/mmdevapi.dll"),
            "xaudio2_9redist.dll": Path("src/xaudio2/xaudio2_9redist.dll"),
        }
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            u_arm64 = root / "u-arm64"
            p_x86 = root / "p-x86"
            p_arm64x = root / "p-arm64x"
            (u_arm64 / "src" / "winedxca" / "unix").mkdir(parents=True)
            (u_arm64 / "src" / "winedxca" / "unix" / "winedxca.so").write_bytes(b"FAKE-SO-ARM64")
            for p_dir, tag in ((p_x86, "X86"), (p_arm64x, "ARM64X")):
                for dll in dlls:
                    src = p_dir / rel_map[dll]
                    src.parent.mkdir(parents=True, exist_ok=True)
                    src.write_bytes(f"{tag}-{dll}".encode("ascii"))

            bundle_dir = root / "release_bundle_arm64x"
            p_pkg = subprocess.run(
                [
                    sys.executable,
                    str(PACKAGE_SCRIPT),
                    "--out",
                    str(bundle_dir),
                    "--unix-arm64",
                    str(u_arm64),
                    "--unix-x64",
                    str(root / "missing-u-x64"),
                    "--pe-x86",
                    str(p_x86),
                    "--pe-x64",
                    str(root / "missing-p-x64"),
                    "--pe-arm64ec",
                    str(root / "missing-p-arm64ec"),
                    "--pe-arm64",
                    str(root / "missing-p-arm64"),
                    "--pe-arm64x",
                    str(p_arm64x),
                    "--skip-install-name-audit",
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_pkg.returncode, 0, msg=p_pkg.stderr)
            manifest = json.loads((bundle_dir / "manifest.json").read_text(encoding="utf-8"))
            self.assertIn("aarch64-windows", manifest["arches"]["pe"])

            wine_root = root / "wine"
            (wine_root / "lib" / "wine" / "aarch64-unix").mkdir(parents=True)
            (wine_root / "lib" / "wine" / "i386-windows").mkdir(parents=True)
            (wine_root / "lib" / "wine" / "aarch64-windows").mkdir(parents=True)
            (wine_root / "lib" / "wine" / "aarch64-windows" / "dsound.dll").write_bytes(b"ORIG-A64X-DSOUND")

            prefix = root / "pfx"
            (prefix / "drive_c" / "windows" / "syswow64").mkdir(parents=True)
            (prefix / "drive_c" / "windows" / "system32").mkdir(parents=True)
            (prefix / "drive_c" / "windows" / "system32" / "dsound.dll").write_bytes(b"ORIG-SYS32-DSOUND")

            install_sh = bundle_dir / "install.sh"
            p_inst = subprocess.run(
                [
                    "bash",
                    str(install_sh),
                    "--wine-root",
                    str(wine_root),
                    "--prefix",
                    str(prefix),
                    "--unix-arch",
                    "aarch64",
                    "--include-mmdevapi",
                    "--include-xaudio2",
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_inst.returncode, 0, msg=p_inst.stderr)
            self.assertEqual(
                (wine_root / "lib" / "wine" / "aarch64-windows" / "dsound.dll").read_bytes(),
                b"ARM64X-dsound.dll",
            )
            self.assertEqual(
                (prefix / "drive_c" / "windows" / "system32" / "dsound.dll").read_bytes(),
                b"ARM64X-dsound.dll",
            )
            self.assertEqual(
                (prefix / "drive_c" / "windows" / "system32" / "xaudio2_9redist.dll").read_bytes(),
                b"ARM64X-xaudio2_9redist.dll",
            )

            p_un = subprocess.run(
                ["bash", str(install_sh), "--wine-root", str(wine_root), "--prefix", str(prefix), "--uninstall"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_un.returncode, 0, msg=p_un.stderr)
            self.assertEqual(
                (wine_root / "lib" / "wine" / "aarch64-windows" / "dsound.dll").read_bytes(),
                b"ORIG-A64X-DSOUND",
            )
            self.assertEqual(
                (prefix / "drive_c" / "windows" / "system32" / "dsound.dll").read_bytes(),
                b"ORIG-SYS32-DSOUND",
            )

    def test_stamp_wine_builtin_roundtrip_and_errors(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            pe_ok = root / "ok.dll"
            pe_ok.write_bytes(make_minimal_pe(0x80))
            stamp_out = root / "ok.dll.postproc"

            chk_before = subprocess.run(
                [sys.executable, str(STAMP_SCRIPT), "--check", str(pe_ok)],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertNotEqual(chk_before.returncode, 0)

            st = subprocess.run(
                [sys.executable, str(STAMP_SCRIPT), "--stamp", str(stamp_out), str(pe_ok)],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(st.returncode, 0, msg=st.stderr)
            self.assertTrue(stamp_out.is_file())
            self.assertEqual(pe_ok.read_bytes()[0x40:0x60], WINE_BUILTIN_SIG)

            chk_after = subprocess.run(
                [sys.executable, str(STAMP_SCRIPT), "--check", str(pe_ok)],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(chk_after.returncode, 0, msg=chk_after.stderr)

            # Reject cramped e_lfanew, non-MZ, and missing PE signature.
            cramped = root / "cramped.dll"
            cramped.write_bytes(make_minimal_pe(0x50))
            self.assertNotEqual(
                subprocess.run([sys.executable, str(STAMP_SCRIPT), str(cramped)], capture_output=True).returncode,
                0,
            )
            bad_mz = root / "bad_mz.dll"
            raw = make_minimal_pe(0x80)
            raw[0:2] = b"XX"
            bad_mz.write_bytes(raw)
            self.assertNotEqual(
                subprocess.run([sys.executable, str(STAMP_SCRIPT), str(bad_mz)], capture_output=True).returncode,
                0,
            )
            bad_pe = root / "bad_pe.dll"
            raw2 = make_minimal_pe(0x80)
            raw2[0x80:0x84] = b"NOPE"
            bad_pe.write_bytes(raw2)
            self.assertNotEqual(
                subprocess.run([sys.executable, str(STAMP_SCRIPT), str(bad_pe)], capture_output=True).returncode,
                0,
            )

    def _make_crossover_bundle(self, root: Path, tag: str = "DXCA") -> Path:
        bundle = root / "cx_bundle"
        for ua in ("aarch64-unix", "x86_64-unix"):
            d = bundle / "unix" / ua
            d.mkdir(parents=True, exist_ok=True)
            (d / "winedxca.so").write_bytes(f"{tag}-SO-{ua}".encode("ascii"))
        for pa in ("i386-windows", "x86_64-windows", "aarch64-windows"):
            d = bundle / "pe" / pa
            d.mkdir(parents=True, exist_ok=True)
            for dll in ("winedxca.dll", "openal32.dll", "dsound.dll", "xaudio2_9.dll", "mmdevapi.dll"):
                (d / dll).write_bytes(f"{tag}-{pa}-{dll}".encode("ascii"))
        inst = bundle / "install.sh"
        inst.write_bytes(INSTALL_SH.read_bytes())
        os.chmod(inst, 0o755)
        return bundle

    def test_crossover_overlay_install_dual_host_and_uninstall(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            bundle = self._make_crossover_bundle(root)

            # Simulate CrossOver Preview app bundle with symlinked bin -> CrossOver-Hosted Application.
            cx_app = root / "CrossOver Preview.app"
            cx_root = cx_app / "Contents" / "SharedSupport" / "CrossOver"
            hosted = cx_root / "CrossOver-Hosted Application"
            hosted.mkdir(parents=True)
            (hosted / "wineloader").write_bytes(b"FAKE-WINELOADER")
            os.symlink("CrossOver-Hosted Application", cx_root / "bin")
            for ua in ("aarch64-unix", "x86_64-unix"):
                ud = cx_root / "lib" / "wine" / ua
                ud.mkdir(parents=True)
                (ud / "ntdll.so").write_bytes(f"ORIG-NTDLL-{ua}".encode("ascii"))
                (ud / "wine.app" / "Contents" / "MacOS").mkdir(parents=True)
                (ud / "wine.app" / "Contents" / "MacOS" / "wine").write_bytes(b"FAKE-WINE")
                (ud / "other.so").write_bytes(b"OTHER-SO")
            for pa in ("i386-windows", "x86_64-windows", "aarch64-windows"):
                pd = cx_root / "lib" / "wine" / pa
                pd.mkdir(parents=True)
                (pd / "dsound.dll").write_bytes(f"ORIG-CX-{pa}-dsound.dll".encode("ascii"))
                (pd / "kernel32.dll").write_bytes(b"ORIG-K32")
            (cx_root / "lib" / "x86_64").mkdir(parents=True)

            # ARM64 bottle (no WineArch=win64 -> selects aarch64-unix / aarch64-windows).
            bottle = root / "MyBottle"
            (bottle / "drive_c" / "windows" / "syswow64").mkdir(parents=True)
            (bottle / "drive_c" / "windows" / "system32").mkdir(parents=True)
            (bottle / "drive_c" / "windows" / "syswow64" / "dsound.dll").write_bytes(b"ORIG-PFX-X86")
            (bottle / "drive_c" / "windows" / "system32" / "dsound.dll").write_bytes(b"ORIG-PFX-A64")
            (bottle / "cxbottle.conf").write_text("[Bottle]\n\"WineArch\" = \"arm64\"\n", encoding="utf-8")

            # Use a relative --overlay-root to verify canonicalization.
            rel_overlay_root = "rel_overlays"
            p_inst = subprocess.run(
                [
                    "bash",
                    str(bundle / "install.sh"),
                    "--crossover",
                    str(bottle),
                    "--crossover-app",
                    str(cx_app),
                    "--overlay-root",
                    rel_overlay_root,
                    "--include-xaudio2",
                ],
                cwd=str(root),
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_inst.returncode, 0, msg=p_inst.stderr)
            overlays = list((root / rel_overlay_root).iterdir())
            self.assertEqual(len(overlays), 1)
            ov = overlays[0]
            self.assertTrue((ov / ".dxca-overlay").is_file())
            self.assertTrue((ov / "bin").is_symlink())
            self.assertEqual(os.readlink(ov / "bin"), "CrossOver-Hosted Application")
            self.assertFalse((ov / "CrossOver-Hosted Application" / "wineloader").is_symlink())
            self.assertFalse((ov / "lib" / "wine" / "aarch64-unix" / "ntdll.so").is_symlink())
            self.assertFalse((ov / "lib" / "wine" / "aarch64-unix" / "wine.app").is_symlink())
            self.assertEqual(
                (ov / "lib" / "wine" / "aarch64-unix" / "winedxca.so").read_bytes(),
                b"DXCA-SO-aarch64-unix",
            )
            self.assertEqual(
                (ov / "lib" / "wine" / "aarch64-windows" / "dsound.dll").read_bytes(),
                b"DXCA-aarch64-windows-dsound.dll",
            )
            self.assertEqual(
                (ov / "lib" / "wine" / "i386-windows" / "xaudio2_9.dll").read_bytes(),
                b"DXCA-i386-windows-xaudio2_9.dll",
            )
            # Original CrossOver.app must remain untouched (no symlink write-through).
            self.assertEqual(
                (cx_root / "lib" / "wine" / "aarch64-windows" / "dsound.dll").read_bytes(),
                b"ORIG-CX-aarch64-windows-dsound.dll",
            )
            self.assertFalse((cx_root / "lib" / "wine" / "aarch64-unix" / "winedxca.so").exists())
            conf_text = (bottle / "cxbottle.conf").read_text(encoding="utf-8")
            self.assertIn(f'"CX_ROOT" = "{ov.resolve()}"', conf_text)
            self.assertEqual(
                (bottle / "drive_c" / "windows" / "syswow64" / "dsound.dll").read_bytes(),
                b"DXCA-i386-windows-dsound.dll",
            )
            self.assertEqual(
                (bottle / "drive_c" / "windows" / "system32" / "dsound.dll").read_bytes(),
                b"DXCA-aarch64-windows-dsound.dll",
            )

            # Uninstall restores cxbottle.conf and bottle DLLs, removes overlay.
            p_un = subprocess.run(
                [
                    "bash",
                    str(bundle / "install.sh"),
                    "--crossover",
                    str(bottle),
                    "--overlay-root",
                    rel_overlay_root,
                    "--uninstall",
                ],
                cwd=str(root),
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_un.returncode, 0, msg=p_un.stderr)
            self.assertFalse(ov.exists())
            self.assertNotIn("CX_ROOT", (bottle / "cxbottle.conf").read_text(encoding="utf-8"))
            self.assertEqual(
                (bottle / "drive_c" / "windows" / "syswow64" / "dsound.dll").read_bytes(),
                b"ORIG-PFX-X86",
            )
            self.assertEqual(
                (bottle / "drive_c" / "windows" / "system32" / "dsound.dll").read_bytes(),
                b"ORIG-PFX-A64",
            )

            # Refuse to uninstall/overwrite an unmarked directory.
            ov.mkdir(parents=True)
            (ov / "keep.txt").write_text("user", encoding="utf-8")
            self.assertNotEqual(
                subprocess.run(
                    [
                        "bash",
                        str(bundle / "install.sh"),
                        "--crossover",
                        str(bottle),
                        "--crossover-app",
                        str(cx_app),
                        "--overlay-root",
                        rel_overlay_root,
                    ],
                    cwd=str(root),
                    capture_output=True,
                ).returncode,
                0,
            )
            self.assertTrue((ov / "keep.txt").is_file())

    def test_crossover_overlay_chains_onto_existing_cx_root(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            bundle = self._make_crossover_bundle(root)

            # Simulate an existing overlay already referenced by cxbottle.conf CX_ROOT.
            existing_ov = root / "existing_overlay"
            (existing_ov / "bin").mkdir(parents=True)
            (existing_ov / "bin" / "wineloader").write_bytes(b"EXISTING-WINELOADER")
            (existing_ov / "lib" / "wine" / "x86_64-unix").mkdir(parents=True)
            (existing_ov / "lib" / "wine" / "x86_64-unix" / "ntdll.so").write_bytes(b"EXISTING-NTDLL")
            (existing_ov / "lib" / "wine" / "x86_64-unix" / "winemetal_other.so").write_bytes(b"OTHER-SO")
            for pa in ("i386-windows", "x86_64-windows"):
                pd = existing_ov / "lib" / "wine" / pa
                pd.mkdir(parents=True)
                (pd / "d3d9.dll").write_bytes(f"OTHER-D3D9-{pa}".encode("ascii"))
                (pd / "dsound.dll").write_bytes(f"ORIG-DSOUND-{pa}".encode("ascii"))

            bottle = root / "ChainBottle"
            (bottle / "drive_c" / "windows" / "syswow64").mkdir(parents=True)
            (bottle / "drive_c" / "windows" / "system32").mkdir(parents=True)
            (bottle / "cxbottle.conf").write_text(
                f'[Bottle]\n"WineArch" = "win64"\n\n[EnvironmentVariables]\n"CX_ROOT" = "{existing_ov}"\n',
                encoding="utf-8",
            )
            ov_root = root / "dxca_overlays"

            # First install chains onto existing_ov.
            p1 = subprocess.run(
                ["bash", str(bundle / "install.sh"), "--crossover", str(bottle), "--overlay-root", str(ov_root)],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p1.returncode, 0, msg=p1.stderr)
            ov = next(ov_root.iterdir())
            self.assertEqual((ov / "lib" / "wine" / "x86_64-windows" / "d3d9.dll").read_bytes(), b"OTHER-D3D9-x86_64-windows")
            self.assertEqual((ov / "lib" / "wine" / "x86_64-windows" / "dsound.dll").read_bytes(), b"DXCA-x86_64-windows-dsound.dll")
            self.assertEqual((existing_ov / "lib" / "wine" / "x86_64-windows" / "dsound.dll").read_bytes(), b"ORIG-DSOUND-x86_64-windows")
            self.assertIn(f'"CX_ROOT" = "{ov.resolve()}"', (bottle / "cxbottle.conf").read_text(encoding="utf-8"))

            # Re-install with --include-xaudio2 must keep base cx_root=existing_ov (no self-chaining).
            p2 = subprocess.run(
                [
                    "bash",
                    str(bundle / "install.sh"),
                    "--crossover",
                    str(bottle),
                    "--overlay-root",
                    str(ov_root),
                    "--include-xaudio2",
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p2.returncode, 0, msg=p2.stderr)
            marker_text = (ov / ".dxca-overlay").read_text(encoding="utf-8")
            self.assertIn(f"cx_root={existing_ov.resolve()}", marker_text)
            self.assertEqual((ov / "lib" / "wine" / "i386-windows" / "xaudio2_9.dll").read_bytes(), b"DXCA-i386-windows-xaudio2_9.dll")

            # Uninstall restores CX_ROOT back to existing_ov.
            p_un = subprocess.run(
                ["bash", str(bundle / "install.sh"), "--crossover", str(bottle), "--overlay-root", str(ov_root), "--uninstall"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_un.returncode, 0, msg=p_un.stderr)
            self.assertFalse(ov.exists())
            self.assertIn(f'"CX_ROOT" = "{existing_ov}"', (bottle / "cxbottle.conf").read_text(encoding="utf-8"))

    def test_standalone_prefix_isolated_install_wrapper_and_uninstall(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            bundle = self._make_crossover_bundle(root, tag="DXCA_BINARY_V1")

            # Prefix path with spaces to exercise POSIX shell quoting in env.sh / dxca-wine.
            pfx = root / "My Game Prefix"
            (pfx / "drive_c" / "windows" / "syswow64").mkdir(parents=True)
            (pfx / "drive_c" / "windows" / "system32").mkdir(parents=True)
            (pfx / "drive_c" / "windows" / "syswow64" / "dsound.dll").write_bytes(b"ORIG-PFX-X86")
            (pfx / "drive_c" / "windows" / "system32" / "dsound.dll").write_bytes(b"ORIG-PFX-A64")
            (pfx / "drive_c" / "windows" / "syswow64" / "d3d9.dll").write_bytes(b"DXMT-D3D9")

            # 1. Install with --include-xaudio2 (no --wine-root).
            p_inst = subprocess.run(
                [
                    "bash",
                    str(bundle / "install.sh"),
                    "--prefix",
                    str(pfx),
                    "--include-xaudio2",
                ],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_inst.returncode, 0, msg=p_inst.stderr)
            ov = pfx / ".dxca"
            dllpath = ov / "lib" / "wine"
            self.assertTrue((ov / ".dxca-prefix-overlay").is_file())
            self.assertEqual(
                (dllpath / "aarch64-unix" / "winedxca.so").read_bytes(),
                b"DXCA_BINARY_V1-SO-aarch64-unix",
            )
            self.assertEqual(
                (dllpath / "x86_64-unix" / "winedxca.so").read_bytes(),
                b"DXCA_BINARY_V1-SO-x86_64-unix",
            )
            self.assertEqual(
                (dllpath / "i386-windows" / "xaudio2_9.dll").read_bytes(),
                b"DXCA_BINARY_V1-i386-windows-xaudio2_9.dll",
            )
            self.assertFalse((dllpath / "i386-windows" / "mmdevapi.dll").exists())
            self.assertEqual(
                (pfx / "drive_c" / "windows" / "syswow64" / "dsound.dll").read_bytes(),
                b"DXCA_BINARY_V1-i386-windows-dsound.dll",
            )
            self.assertEqual(
                (pfx / "drive_c" / "windows" / "syswow64" / "xaudio2_9.dll").read_bytes(),
                b"DXCA_BINARY_V1-i386-windows-xaudio2_9.dll",
            )
            self.assertEqual(
                (pfx / "drive_c" / "windows" / "system32" / "dsound.dll").read_bytes(),
                b"DXCA_BINARY_V1-aarch64-windows-dsound.dll",
            )
            self.assertEqual(
                (pfx / "drive_c" / "windows" / "syswow64" / "d3d9.dll").read_bytes(),
                b"DXMT-D3D9",
            )

            # 2. Wrapper & env.sh prepend WINEDLLPATH while preserving existing entries (e.g. DXMT)
            #    and avoid duplicating on repeated sourcing.
            env_probe = os.environ.copy()
            env_probe["WINEDLLPATH"] = "/opt/dxmt/lib/wine"
            p_wrap = subprocess.run(
                [
                    str(ov / "dxca-wine"),
                    "sh",
                    "-c",
                    '. "$1"; printf "%s|%s" "$WINEPREFIX" "$WINEDLLPATH"',
                    "_",
                    str(ov / "env.sh"),
                ],
                env=env_probe,
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_wrap.returncode, 0, msg=p_wrap.stderr)
            self.assertEqual(
                p_wrap.stdout,
                f"{pfx.resolve()}|{dllpath.resolve()}:/opt/dxmt/lib/wine",
            )

            # 3. Re-install without --include-xaudio2 prunes xaudio2_9.dll cleanly.
            p_re = subprocess.run(
                ["bash", str(bundle / "install.sh"), "--prefix", str(pfx)],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_re.returncode, 0, msg=p_re.stderr)
            self.assertFalse((dllpath / "i386-windows" / "xaudio2_9.dll").exists())
            self.assertFalse((pfx / "drive_c" / "windows" / "syswow64" / "xaudio2_9.dll").exists())
            self.assertEqual(
                (pfx / "drive_c" / "windows" / "syswow64" / "dsound.dll").read_bytes(),
                b"DXCA_BINARY_V1-i386-windows-dsound.dll",
            )

            # 4. Uninstall removes .dxca and restores original prefix DLLs.
            p_un = subprocess.run(
                ["bash", str(bundle / "install.sh"), "--prefix", str(pfx), "--uninstall"],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(p_un.returncode, 0, msg=p_un.stderr)
            self.assertFalse(ov.exists())
            self.assertEqual(
                (pfx / "drive_c" / "windows" / "syswow64" / "dsound.dll").read_bytes(),
                b"ORIG-PFX-X86",
            )
            self.assertEqual(
                (pfx / "drive_c" / "windows" / "system32" / "dsound.dll").read_bytes(),
                b"ORIG-PFX-A64",
            )
            self.assertEqual(
                (pfx / "drive_c" / "windows" / "syswow64" / "d3d9.dll").read_bytes(),
                b"DXMT-D3D9",
            )

            # 5. Refuse to overwrite or uninstall an unmarked .dxca directory.
            ov.mkdir(parents=True)
            (ov / "keep.txt").write_text("user", encoding="utf-8")
            self.assertNotEqual(
                subprocess.run(
                    ["bash", str(bundle / "install.sh"), "--prefix", str(pfx)],
                    capture_output=True,
                ).returncode,
                0,
            )
            self.assertNotEqual(
                subprocess.run(
                    ["bash", str(bundle / "install.sh"), "--prefix", str(pfx), "--uninstall"],
                    capture_output=True,
                ).returncode,
                0,
            )
            self.assertTrue((ov / "keep.txt").is_file())


if __name__ == "__main__":
    unittest.main()
