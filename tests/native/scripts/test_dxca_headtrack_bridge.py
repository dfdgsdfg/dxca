#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Unit and round-trip tests for scripts/tools/dxca_headtrack_bridge.py."""

from __future__ import annotations

import math
import os
import shutil
import socket
import struct
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "scripts" / "tools"))

import dxca_headtrack_bridge as bridge  # noqa: E402


def assert_close(a: float, b: float, eps: float = 1.0e-4, msg: str = "") -> None:
    if abs(a - b) > eps:
        raise AssertionError(f"{msg}: expected {b:.6f}, got {a:.6f}")


def test_euler_to_quat() -> None:
    w, x, y, z = bridge.euler_deg_to_quat(0.0, 0.0, 0.0)
    assert_close(w, 1.0, msg="identity w")
    assert_close(x, 0.0, msg="identity x")
    assert_close(y, 0.0, msg="identity y")
    assert_close(z, 0.0, msg="identity z")

    w, x, y, z = bridge.euler_deg_to_quat(90.0, 0.0, 0.0)
    s = math.sqrt(0.5)
    assert_close(w, s, msg="+90 yaw w")
    assert_close(x, 0.0, msg="+90 yaw x")
    assert_close(y, s, msg="+90 yaw y")
    assert_close(z, 0.0, msg="+90 yaw z")


def test_udp_to_unix_roundtrip() -> None:
    tmp = Path(tempfile.mkdtemp(prefix="dxca_ht_bridge_"))
    sock_path = str(tmp / "ht.sock")
    try:
        rx = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
        rx.bind(sock_path)
        rx.settimeout(2.0)

        # Pick an ephemeral UDP port first, close, then hand it to run_udp_bridge.
        probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        probe.bind(("127.0.0.1", 0))
        udp_port = probe.getsockname()[1]
        probe.close()

        err_box: list[BaseException] = []
        ready = threading.Event()

        def worker() -> None:
            try:
                bridge.run_udp_bridge(
                    sock_path=sock_path,
                    udp_host="127.0.0.1",
                    udp_port=udp_port,
                    stop_after=1,
                    ready_event=ready,
                )
            except BaseException as exc:  # pragma: no cover
                err_box.append(exc)
                ready.set()

        t = threading.Thread(target=worker, daemon=True)
        t.start()
        assert ready.wait(timeout=2.0), "bridge thread failed to bind UDP socket in time"
        if err_box:
            raise err_box[0]

        ot_pkt = struct.pack("<6d", 0.0, 0.0, 0.0, -90.0, 0.0, 0.0)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as tx:
            tx.sendto(ot_pkt, ("127.0.0.1", udp_port))

        pkt = rx.recv(64)
        t.join(timeout=2.0)
        if err_box:
            raise err_box[0]

        magic, ver, flags, w, x, y, z = struct.unpack("<4sHHffff", pkt)
        assert magic == b"DHTR"
        assert ver == 1
        assert flags == 0
        s = math.sqrt(0.5)
        assert_close(w, s, msg="udp -90 yaw w")
        assert_close(x, 0.0, msg="udp -90 yaw x")
        assert_close(y, -s, msg="udp -90 yaw y")
        assert_close(z, 0.0, msg="udp -90 yaw z")

        # Verify CLI --set-euler and --recenter
        assert bridge.main(["--socket", sock_path, "--set-euler", "90", "0", "0"]) == 0
        pkt2 = rx.recv(64)
        magic2, ver2, flags2, w2, _x2, y2, _z2 = struct.unpack("<4sHHffff", pkt2)
        assert magic2 == b"DHTR" and ver2 == 1 and flags2 == 0
        assert_close(w2, s, msg="cli +90 yaw w")
        assert_close(y2, s, msg="cli +90 yaw y")

        assert bridge.main(["--socket", sock_path, "--recenter"]) == 0
        pkt3 = rx.recv(64)
        magic3, ver3, flags3, w3, x3, y3, z3 = struct.unpack("<4sHHffff", pkt3)
        assert magic3 == b"DHTR" and ver3 == 1 and flags3 == 1
        assert_close(w3, 1.0, msg="recenter w")
        assert_close(x3, 0.0, msg="recenter x")
        assert_close(y3, 0.0, msg="recenter y")
        assert_close(z3, 0.0, msg="recenter z")

        rx.close()
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main() -> int:
    test_euler_to_quat()
    test_udp_to_unix_roundtrip()
    print("[test-dxca-headtrack-bridge] PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
