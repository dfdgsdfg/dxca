#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Stdlib-only external head-tracking companion bridge for dxca (DHTR v1 AF_UNIX SOCK_DGRAM).

Bridges OpenTrack 6-DOF UDP telemetry (6x little-endian float64: x, y, z, yaw, pitch, roll)
or manual CLI orientation commands into dxca's HeadTracker IPC datagram boundary.
"""

from __future__ import annotations

import argparse
import math
import signal
import socket
import struct
import sys
import threading

DHTR_MAGIC = b"DHTR"
DHTR_VERSION = 1
DHTR_FLAG_QUAT = 0
DHTR_FLAG_RECENTER = 1
DEFAULT_SOCKET = "/tmp/dxca-headtrack.sock"
DEFAULT_UDP_HOST = "127.0.0.1"
DEFAULT_UDP_PORT = 4242


def euler_deg_to_quat(
    yaw_deg: float, pitch_deg: float, roll_deg: float
) -> tuple[float, float, float, float]:
    """Converts yaw/pitch/roll in degrees to an OpenAL right-handed unit quaternion (w, x, y, z).

    Axes follow OpenAL listener convention: +Y up (yaw), +X right (pitch), -Z forward (+Z roll).
    """
    hy = math.radians(yaw_deg) * 0.5
    hp = math.radians(pitch_deg) * 0.5
    hr = math.radians(roll_deg) * 0.5

    cy, sy = math.cos(hy), math.sin(hy)
    cp, sp = math.cos(hp), math.sin(hp)
    cr, sr = math.cos(hr), math.sin(hr)

    # Quaternion product q = q_yaw(Y) * q_pitch(X) * q_roll(Z)
    w = cy * cp * cr + sy * sp * sr
    x = cy * sp * cr + sy * cp * sr
    y = sy * cp * cr - cy * sp * sr
    z = cy * cp * sr - sy * sp * cr

    norm = math.sqrt(w * w + x * x + y * y + z * z)
    if norm <= 1.0e-12:
        return (1.0, 0.0, 0.0, 0.0)
    inv = 1.0 / norm
    return (w * inv, x * inv, y * inv, z * inv)


def pack_dthr_quat(w: float, x: float, y: float, z: float, flags: int = DHTR_FLAG_QUAT) -> bytes:
    """Packs a 24-byte little-endian DHTR v1 datagram."""
    return struct.pack("<4sHHffff", DHTR_MAGIC, DHTR_VERSION, flags, w, x, y, z)


def pack_dthr_recenter() -> bytes:
    """Packs a 24-byte DHTR v1 recenter datagram."""
    return pack_dthr_quat(1.0, 0.0, 0.0, 0.0, flags=DHTR_FLAG_RECENTER)


def unpack_opentrack_udp(packet: bytes) -> tuple[float, float, float] | None:
    """Extracts (yaw_deg, pitch_deg, roll_deg) from an OpenTrack 48-byte 6-double UDP packet."""
    if len(packet) < 48:
        return None
    _x, _y, _z, yaw, pitch, roll = struct.unpack("<6d", packet[:48])
    if not (math.isfinite(yaw) and math.isfinite(pitch) and math.isfinite(roll)):
        return None
    return (yaw, pitch, roll)


def send_datagram(sock_path: str, payload: bytes) -> None:
    with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as s:
        s.sendto(payload, sock_path)


def run_udp_bridge(
    sock_path: str,
    udp_host: str,
    udp_port: int,
    invert_yaw: bool = False,
    invert_pitch: bool = False,
    invert_roll: bool = False,
    stop_after: int = 0,
    verbose: bool = False,
    ready_event: threading.Event | None = None,
) -> int:
    stop = False

    def _on_sig(_signum: int, _frame: object) -> None:
        nonlocal stop
        stop = True

    if threading.current_thread() is threading.main_thread():
        signal.signal(signal.SIGINT, _on_sig)
        signal.signal(signal.SIGTERM, _on_sig)

    udp_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    unix_sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    forwarded = 0
    try:
        udp_sock.bind((udp_host, udp_port))
        udp_sock.settimeout(0.1)
        if ready_event is not None:
            ready_event.set()
        if verbose:
            print(
                f"[dxca-headtrack-bridge] listening udp://{udp_host}:{udp_port} -> unix://{sock_path}",
                file=sys.stderr,
                flush=True,
            )
        while not stop:
            if stop_after > 0 and forwarded >= stop_after:
                break
            try:
                data, _addr = udp_sock.recvfrom(256)
            except TimeoutError:
                continue
            parsed = unpack_opentrack_udp(data)
            if parsed is None:
                continue
            yaw, pitch, roll = parsed
            if invert_yaw:
                yaw = -yaw
            if invert_pitch:
                pitch = -pitch
            if invert_roll:
                roll = -roll
            w, x, y, z = euler_deg_to_quat(yaw, pitch, roll)
            pkt = pack_dthr_quat(w, x, y, z)
            try:
                unix_sock.sendto(pkt, sock_path)
            except OSError as exc:
                if verbose:
                    print(f"[dxca-headtrack-bridge] unix send deferred: {exc}", file=sys.stderr)
            forwarded += 1
    finally:
        udp_sock.close()
        unix_sock.close()
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="External head-tracking DHTR v1 AF_UNIX bridge for dxca."
    )
    parser.add_argument("--socket", default=DEFAULT_SOCKET, help="Target dxca AF_UNIX DGRAM socket")
    parser.add_argument("--udp-host", default=DEFAULT_UDP_HOST, help="OpenTrack UDP listen address")
    parser.add_argument("--udp-port", type=int, default=DEFAULT_UDP_PORT, help="OpenTrack UDP port")
    parser.add_argument("--invert-yaw", action="store_true", help="Invert incoming yaw sign")
    parser.add_argument("--invert-pitch", action="store_true", help="Invert incoming pitch sign")
    parser.add_argument("--invert-roll", action="store_true", help="Invert incoming roll sign")
    parser.add_argument(
        "--set-euler",
        nargs=3,
        type=float,
        metavar=("YAW_DEG", "PITCH_DEG", "ROLL_DEG"),
        help="Send a single Euler orientation (degrees) and exit",
    )
    parser.add_argument(
        "--recenter",
        action="store_true",
        help="Send a single DHTR recenter command and exit",
    )
    parser.add_argument("--verbose", action="store_true", help="Log forwarding diagnostics")
    args = parser.parse_args(argv)

    if args.recenter:
        send_datagram(args.socket, pack_dthr_recenter())
        return 0
    if args.set_euler is not None:
        yaw, pitch, roll = args.set_euler
        w, x, y, z = euler_deg_to_quat(yaw, pitch, roll)
        send_datagram(args.socket, pack_dthr_quat(w, x, y, z))
        return 0

    return run_udp_bridge(
        sock_path=args.socket,
        udp_host=args.udp_host,
        udp_port=args.udp_port,
        invert_yaw=args.invert_yaw,
        invert_pitch=args.invert_pitch,
        invert_roll=args.invert_roll,
        verbose=args.verbose,
    )


if __name__ == "__main__":
    raise SystemExit(main())
