#!/usr/bin/env python3
"""Tests for scripts/tools/package_release.py and packaging/install.sh coexistence."""

from __future__ import annotations

import hashlib
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
PACKAGE_SCRIPT = REPO_ROOT / "scripts" / "tools" / "package_release.py"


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


if __name__ == "__main__":
    unittest.main()
