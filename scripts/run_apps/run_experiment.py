#!/usr/bin/env python3
"""One-command experiment and baseline-vs-dxca A/B runner for experiments/CATALOGUE.toml."""

from __future__ import annotations

import argparse
import atexit
import ctypes
from datetime import datetime, timezone
import json
import os
import platform
import re
import resource
import shutil
import signal
import struct
import subprocess
import sys
import threading
import time
import tomllib
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import wild_conditions as wild_cond  # noqa: E402

CATALOGUE_PATH = REPO_ROOT / "experiments" / "CATALOGUE.toml"
STAGE_SCRIPT = REPO_ROOT / "scripts" / "wine" / "stage_dxca.py"
AUDIOTRACE_DIR = REPO_ROOT / "agents" / "skills" / "audiotrace" / "scripts"
DEFAULT_TEMP_PREFIX_ROOT = REPO_ROOT / "tmp" / "prefixes"

VALID_SOURCE_KINDS = {
    "project-authored",
    "third-party-fixture",
    "external-application",
}
VALID_LICENSE_SCOPES = {
    "project-lgpl",
    "third-party-fixture",
    "external-not-vendored",
}
VALID_STATUSES = {"passing", "exploratory", "skipped"}

METRICS_KV_RE = re.compile(r"([A-Za-z0-9_]+)=([^\s]+)")
EFX_BENCH_RE = re.compile(
    r'\[efx-bench\]\s+vendor="([^"]*)"\s+renderer="([^"]*)"\s+voices=(\d+)\s+efx=(\d+)\s+'
    r"ticks=(\d+)\s+api_mean_us=([0-9.]+)\s+p50_us=([0-9.]+)\s+p95_us=([0-9.]+)\s+"
    r"p99_us=([0-9.]+)\s+max_us=([0-9.]+)\s+playing=(\d+)"
)


def load_catalogue(path: Path = CATALOGUE_PATH) -> dict[str, Any]:
    if not path.is_file():
        raise FileNotFoundError(f"missing catalogue: {path}")
    return tomllib.loads(path.read_text(encoding="utf-8"))


def validate_catalogue(data: dict[str, Any]) -> list[str]:
    errors: list[str] = []
    if data.get("schema") != 1:
        errors.append(f"schema must be 1, got {data.get('schema')!r}")
    runtime = data.get("runtime")
    if not isinstance(runtime, dict) or not runtime.get("wine_id"):
        errors.append("[runtime].wine_id is required")

    apps = data.get("app", [])
    if not isinstance(apps, list) or not apps:
        errors.append("catalogue must define at least one [[app]]")
        return errors

    seen: set[str] = set()
    for idx, app in enumerate(apps, 1):
        name = app.get("name", f"<app#{idx}>")
        if not isinstance(app.get("name"), str) or not app["name"]:
            errors.append(f"app #{idx}: missing non-empty name")
        elif name in seen:
            errors.append(f"duplicate app name '{name}'")
        seen.add(name)

        for key in ("source", "source_kind", "license", "license_scope", "status"):
            if not app.get(key):
                errors.append(f"{name}: missing required key '{key}'")

        if app.get("source_kind") not in VALID_SOURCE_KINDS:
            errors.append(f"{name}: invalid source_kind {app.get('source_kind')!r}")
        if app.get("license_scope") not in VALID_LICENSE_SCOPES:
            errors.append(f"{name}: invalid license_scope {app.get('license_scope')!r}")
        if app.get("status") not in VALID_STATUSES:
            errors.append(f"{name}: invalid status {app.get('status')!r}")
        if app.get("license_scope") == "project-lgpl" and app.get("license") != "LGPL-2.1-or-later":
            errors.append(f"{name}: project-lgpl entry must set license = 'LGPL-2.1-or-later'")

        if not isinstance(app.get("requires_wine"), bool):
            errors.append(f"{name}: requires_wine must be boolean")
        if not isinstance(app.get("supports_ab"), bool):
            errors.append(f"{name}: supports_ab must be boolean")
        if "stage_mmdevapi" in app and not isinstance(app.get("stage_mmdevapi"), bool):
            errors.append(f"{name}: stage_mmdevapi must be boolean")
        if "stage_xaudio2" in app and not isinstance(app.get("stage_xaudio2"), bool):
            errors.append(f"{name}: stage_xaudio2 must be boolean")
        if "stage_dmusic" in app and not isinstance(app.get("stage_dmusic"), bool):
            errors.append(f"{name}: stage_dmusic must be boolean")
        if "stage_xact" in app and not isinstance(app.get("stage_xact"), bool):
            errors.append(f"{name}: stage_xact must be boolean")
        if "stage_sapi" in app and not isinstance(app.get("stage_sapi"), bool):
            errors.append(f"{name}: stage_sapi must be boolean")
        if "virtual_midi_dest" in app and not isinstance(app.get("virtual_midi_dest"), bool):
            errors.append(f"{name}: virtual_midi_dest must be boolean")
        if "extra_dll_overrides" in app and not isinstance(app.get("extra_dll_overrides"), str):
            errors.append(f"{name}: extra_dll_overrides must be string")
        if "launcher" in app:
            launcher_val = app.get("launcher")
            if not isinstance(launcher_val, str) or not launcher_val:
                errors.append(f"{name}: launcher must be a non-empty string")
            elif not (REPO_ROOT / launcher_val).is_file():
                errors.append(f"{name}: missing launcher script '{launcher_val}'")
        if "launcher_env" in app:
            lenv = app.get("launcher_env")
            if not isinstance(lenv, dict) or not all(
                isinstance(k, str) and isinstance(v, str) for k, v in lenv.items()
            ):
                errors.append(f"{name}: launcher_env must be a table of string keys/values")
        if "allow_timeout" in app and not isinstance(app.get("allow_timeout"), bool):
            errors.append(f"{name}: allow_timeout must be boolean")
        if "dxmt9_coexist" in app and not isinstance(app.get("dxmt9_coexist"), bool):
            errors.append(f"{name}: dxmt9_coexist must be boolean")
        if "install_drive_letter" in app:
            dl = app.get("install_drive_letter")
            if not isinstance(dl, str) or not re.fullmatch(r"[a-zA-Z]", dl):
                errors.append(f"{name}: install_drive_letter must be a single ASCII letter")
        if "expected_wav_tap" in app:
            wt = app.get("expected_wav_tap")
            if not isinstance(wt, dict):
                errors.append(f"{name}: expected_wav_tap must be a table")
            else:
                valid_wt_keys = {
                    "min_frames",
                    "min_rms",
                    "max_peak",
                    "max_clipped",
                    "max_dc",
                    "allow_silent",
                }
                for wk, wv in wt.items():
                    if wk not in valid_wt_keys:
                        errors.append(f"{name}: unknown expected_wav_tap key '{wk}'")
                    elif wk == "allow_silent":
                        if not isinstance(wv, bool):
                            errors.append(f"{name}: expected_wav_tap.allow_silent must be boolean")
                    elif not isinstance(wv, (int, float)) or isinstance(wv, bool) or wv < 0:
                        errors.append(f"{name}: expected_wav_tap.{wk} must be a non-negative number")
        timeout = app.get("timeout_sec")
        if not isinstance(timeout, (int, float)) or timeout <= 0:
            errors.append(f"{name}: timeout_sec must be positive number")

        if not app.get("binary") and not app.get("binary_rel"):
            errors.append(f"{name}: must declare either 'binary' or 'binary_rel'")

    return errors


def parse_dxca_metrics(text: str) -> dict[str, int]:
    latest: dict[str, int] = {}
    for line in text.splitlines():
        if "[dxca-metrics]" not in line:
            continue
        parsed: dict[str, int] = {}
        for k, raw in METRICS_KV_RE.findall(line):
            try:
                parsed[k] = int(raw)
            except ValueError:
                continue
        if parsed:
            latest = parsed
    return latest


def parse_efx_bench(text: str) -> dict[str, Any] | None:
    for line in text.splitlines():
        m = EFX_BENCH_RE.search(line)
        if not m:
            continue
        return {
            "vendor": m.group(1),
            "renderer": m.group(2),
            "voices": int(m.group(3)),
            "efx": int(m.group(4)),
            "ticks": int(m.group(5)),
            "api_mean_us": float(m.group(6)),
            "p50_us": float(m.group(7)),
            "p95_us": float(m.group(8)),
            "p99_us": float(m.group(9)),
            "max_us": float(m.group(10)),
            "playing": int(m.group(11)),
        }
    return None


def check_expected_metrics(
    metrics: dict[str, int],
    expected: dict[str, dict[str, int | float]],
) -> list[str]:
    failures: list[str] = []
    if not expected:
        return failures
    if not metrics:
        return ["missing [dxca-metrics] output while expected_metrics is declared"]
    for key, bounds in expected.items():
        if key not in metrics:
            failures.append(f"missing metric '{key}'")
            continue
        val = metrics[key]
        if "min" in bounds and val < bounds["min"]:
            failures.append(f"{key}={val} < min {bounds['min']}")
        if "max" in bounds and val > bounds["max"]:
            failures.append(f"{key}={val} > max {bounds['max']}")
    return failures


def check_expected_wav_tap(
    wav_report: dict[str, Any] | None,
    wav_error: str | None,
    expected: dict[str, Any],
) -> list[str]:
    failures: list[str] = []
    if not expected:
        return failures
    if wav_error:
        return [f"wav_tap analysis error: {wav_error}"]
    if not wav_report:
        return ["missing dxca_tap.wav output while expected_wav_tap is declared"]
    frames = int(wav_report.get("frames", 0))
    rms = float(wav_report.get("rms", 0.0))
    peak = float(wav_report.get("peak", 0.0))
    clipped = int(wav_report.get("clipped_samples", 0))
    silent = bool(wav_report.get("silent", True))
    dc_list = wav_report.get("dc_offset_per_channel") or []
    max_abs_dc = max((abs(float(x)) for x in dc_list), default=0.0)

    if "min_frames" in expected and frames < int(expected["min_frames"]):
        failures.append(f"wav_tap frames={frames} < min_frames {int(expected['min_frames'])}")
    if not bool(expected.get("allow_silent", False)) and silent:
        failures.append("wav_tap output is completely silent (dead audio)")
    if "min_rms" in expected and rms < float(expected["min_rms"]):
        failures.append(f"wav_tap rms={rms:.6f} < min_rms {float(expected['min_rms']):.6f}")
    if "max_peak" in expected and peak > float(expected["max_peak"]):
        failures.append(f"wav_tap peak={peak:.6f} > max_peak {float(expected['max_peak']):.6f}")
    if "max_clipped" in expected and clipped > int(expected["max_clipped"]):
        failures.append(f"wav_tap clipped_samples={clipped} > max_clipped {int(expected['max_clipped'])}")
    if "max_dc" in expected and max_abs_dc > float(expected["max_dc"]):
        failures.append(f"wav_tap max_abs_dc={max_abs_dc:.6f} > max_dc {float(expected['max_dc']):.6f}")
    return failures


def resolve_app_binary(app: dict[str, Any]) -> tuple[Path, Path, Path]:
    if "binary" in app:
        bin_path = (REPO_ROOT / app["binary"]).resolve()
        return bin_path, bin_path.parent, bin_path.parent
    ext_env = app.get("external_env", "")
    ext_dir = os.environ.get(ext_env, "") if ext_env else ""
    if not ext_dir:
        ext_dir = str((REPO_ROOT / app.get("default_external_dir", "")).resolve())
    root = Path(ext_dir).resolve()
    bin_path = (root / app["binary_rel"]).resolve()
    cwd = root / "app" if (root / "app").is_dir() else bin_path.parent
    return bin_path, cwd, root


def resolve_dxmt9_root() -> Path | None:
    env_root = os.environ.get("DXCA_DXMT9_ROOT")
    if env_root:
        p = Path(env_root).expanduser().resolve()
        return p if p.is_dir() else None
    sibling = (REPO_ROOT.parent.parent / "dxmt9").resolve()
    return sibling if sibling.is_dir() else None


def resolve_winctl_binary(unix_arch: str) -> Path | None:
    env_bin = os.environ.get("DXCA_WINCTL_BIN")
    if env_bin:
        p = Path(env_bin).expanduser().resolve()
        return p if p.is_file() else None
    arch_suffix = "x86" if unix_arch == "aarch64" else "x64"
    dxmt9 = resolve_dxmt9_root()
    candidates = [
        REPO_ROOT / "experiments" / "apps" / "tool-winctl" / f"tool-winctl-{arch_suffix}.exe",
    ]
    if dxmt9 is not None:
        candidates.append(
            dxmt9 / "experiments" / "apps" / "tool-winctl" / f"tool-winctl-{arch_suffix}.exe"
        )
    for cand in candidates:
        if cand.is_file():
            return cand.resolve()
    return None


def ensure_install_drive_symlink(prefix: Path, letter: str, target_dir: Path) -> None:
    """Create `<prefix>/dosdevices/<letter>:` symlink pointing at the app root."""
    dosdevices = prefix / "dosdevices"
    dosdevices.mkdir(parents=True, exist_ok=True)
    link = dosdevices / f"{letter.lower()}:"
    if link.is_symlink() or link.exists():
        if link.is_symlink():
            link.unlink()
        else:
            return
    link.symlink_to(target_dir)


def resolve_wine_root(runtime: dict[str, Any], cli_wine_root: Path | None) -> Path | None:
    if cli_wine_root is not None:
        return cli_wine_root.resolve()
    env_root = os.environ.get("DXCA_WINE_ROOT")
    if env_root:
        return Path(env_root).resolve()
    wine_id = str(runtime.get("wine_id", "hadron-0.4.1"))
    candidates = [
        REPO_ROOT / "experiments" / "wine" / wine_id / "dist",
        REPO_ROOT / "experiments" / "wine" / wine_id,
        REPO_ROOT.parent.parent / "dxmt9" / "experiments" / "wine" / wine_id / "dist",
        REPO_ROOT.parent.parent / "dxmt9" / "experiments" / "wine" / wine_id,
    ]
    for cand in candidates:
        if (cand / "bin" / "wine").is_file():
            return cand.resolve()
    return candidates[-1].resolve()


def build_wine_env(
    app: dict[str, Any],
    leg: str,
    prefix: Path | None,
    tap_wav: Path | None,
    trace_json: Path | None,
    metrics: bool,
) -> dict[str, str]:
    env = os.environ.copy()
    # Apply catalogue launcher_env defaults only when caller has not explicitly set them.
    for k, v in (app.get("launcher_env") or {}).items():
        env.setdefault(k, str(v))
    if prefix is not None:
        env["WINEPREFIX"] = str(prefix)
    env.setdefault("WINEDEBUG", "-all")
    # Preserve Wine CPU baseline purity by stripping dxca knobs unless dxca leg sets them.
    for key in ("DXCA_METRICS", "DXCA_TAP_WAV_PATH", "DXCA_TRACE_PATH"):
        env.pop(key, None)

    if leg == "dxca":
        dlls = ["avrt", "dxcaasio", "openal32", "dsound", "dsdmo"]
        if app.get("stage_mmdevapi"):
            dlls.append("mmdevapi")
        if app.get("stage_xaudio2"):
            dlls.extend([
                "xaudio2_0", "xaudio2_1", "xaudio2_2", "xaudio2_3",
                "xaudio2_4", "xaudio2_5", "xaudio2_6", "xaudio2_7",
                "xaudio2_8", "xaudio2_9", "xaudio2_9redist",
                "x3daudio1_0", "x3daudio1_1", "x3daudio1_2", "x3daudio1_3",
                "x3daudio1_4", "x3daudio1_5", "x3daudio1_6", "x3daudio1_7",
                "xapofx1_0", "xapofx1_1", "xapofx1_2", "xapofx1_3",
                "xapofx1_4", "xapofx1_5",
            ])
        if app.get("stage_dmusic"):
            dlls.extend([
                "dmusic", "dmime", "dmloader", "dmsynth",
                "dmband", "dmstyle", "dmcompos", "dmscript",
            ])
        if app.get("stage_xact"):
            dlls.extend([
                "xactengine2_0", "xactengine2_1", "xactengine2_2", "xactengine2_3",
                "xactengine2_4", "xactengine2_5", "xactengine2_6", "xactengine2_7",
                "xactengine2_8", "xactengine2_9", "xactengine2_10",
                "xactengine3_0", "xactengine3_1", "xactengine3_2", "xactengine3_3",
                "xactengine3_4", "xactengine3_5", "xactengine3_6", "xactengine3_7",
            ])
        if app.get("stage_sapi"):
            dlls.append("sapi")
        dlls.append("winedxca")
        overrides = ",".join(dlls) + "=b"
        extra_ov = str(app.get("extra_dll_overrides", "")).strip()
        if extra_ov:
            overrides = f"{overrides};{extra_ov}"
        env["WINEDLLOVERRIDES"] = overrides
        env["DXCA_METRICS"] = "1" if metrics else "0"
        if tap_wav is not None:
            env["DXCA_TAP_WAV_PATH"] = str(tap_wav)
        if trace_json is not None:
            env["DXCA_TRACE_PATH"] = str(trace_json)
    else:
        overrides = str(app.get("baseline_dll_overrides") or "openal32=n,b")
        extra_ov = str(app.get("extra_dll_overrides", "")).strip()
        if extra_ov:
            overrides = f"{overrides};{extra_ov}"
        env["WINEDLLOVERRIDES"] = overrides
    return env


def summarize_ab_pair(baseline: dict[str, Any], dxca: dict[str, Any]) -> dict[str, Any]:
    out: dict[str, Any] = {}
    b_cpu = float(baseline.get("cpu_total_s", 0.0))
    d_cpu = float(dxca.get("cpu_total_s", 0.0))
    out["baseline_cpu_s"] = round(b_cpu, 4)
    out["dxca_cpu_s"] = round(d_cpu, 4)
    if d_cpu > 0.0 and b_cpu > 0.0:
        out["cpu_speedup_x"] = round(b_cpu / d_cpu, 3)

    out["baseline_wall_s"] = baseline.get("wall_s")
    out["dxca_wall_s"] = dxca.get("wall_s")
    if isinstance(baseline.get("wall_s"), (int, float)) and isinstance(dxca.get("wall_s"), (int, float)):
        out["wall_delta_s"] = round(float(dxca["wall_s"]) - float(baseline["wall_s"]), 4)

    b_bench = baseline.get("efx_bench") or {}
    d_bench = dxca.get("efx_bench") or {}
    if b_bench.get("p99_us") and d_bench.get("p99_us"):
        out["baseline_p99_us"] = b_bench["p99_us"]
        out["dxca_p99_us"] = d_bench["p99_us"]
        out["p99_speedup_x"] = round(float(b_bench["p99_us"]) / float(d_bench["p99_us"]), 3)
    return out


def _stage_cmd(
    unstage: bool,
    wine_root: Path,
    prefix: Path | None,
    unix_arch: str,
    unix_build_dir: Path,
    pe_build_dir: Path,
    include_mmdevapi: bool = False,
    include_xaudio2: bool = False,
    include_dmusic: bool = False,
    include_xact: bool = False,
    include_sapi: bool = False,
) -> list[str]:
    cmd = [
        str(REPO_ROOT / "scripts" / "run_python.sh"),
        str(STAGE_SCRIPT),
        "--wine-root",
        str(wine_root),
        "--unix-arch",
        unix_arch,
    ]
    if prefix is not None and (prefix / "drive_c" / "windows" / "syswow64").is_dir():
        cmd.extend(["--prefix", str(prefix)])
    if unstage:
        cmd.append("--unstage")
    else:
        if include_mmdevapi:
            cmd.append("--include-mmdevapi")
        if include_xaudio2:
            cmd.append("--include-xaudio2")
        if include_dmusic:
            cmd.append("--include-dmusic")
        if include_xact:
            cmd.append("--include-xact")
        if include_sapi:
            cmd.append("--include-sapi")
        cmd.extend([
            "--unix-build-dir",
            str(unix_build_dir),
            "--wow64-pe-build-dir",
            str(pe_build_dir),
        ])
    return cmd


def _finalize_truncated_wav(wav_path: Path) -> None:
    if not wav_path.is_file():
        return
    size = wav_path.stat().st_size
    if size <= 44:
        return
    with wav_path.open("r+b") as f:
        hdr = f.read(44)
        if len(hdr) < 44 or hdr[:4] != b"RIFF" or hdr[8:12] != b"WAVE":
            return
        riff_sz = struct.unpack("<I", hdr[4:8])[0]
        data_sz = struct.unpack("<I", hdr[40:44])[0]
        if riff_sz == 0 and data_sz == 0:
            f.seek(4)
            f.write(struct.pack("<I", size - 8))
            f.seek(40)
            f.write(struct.pack("<I", size - 44))


class _VirtualCoreMidiDest:
    """Temporary macOS CoreMIDI destination capturing real MIDISend packets across Wine."""

    def __init__(self, enabled: bool, name: str = "dxca Virtual MT-32 Loopback") -> None:
        self.enabled = enabled and sys.platform == "darwin"
        self.name = name
        self.active = False
        self._lock = threading.Lock()
        self._packets: list[bytes] = []
        self._cf = None
        self._cm = None
        self._client = ctypes.c_uint32(0)
        self._dest = ctypes.c_uint32(0)
        self._cf_strs: list[Any] = []
        self._cb_ref = None

    def __enter__(self) -> _VirtualCoreMidiDest:
        if not self.enabled:
            return self
        try:
            cf = ctypes.CDLL("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation")
            cm = ctypes.CDLL("/System/Library/Frameworks/CoreMIDI.framework/CoreMIDI")
            cf.CFStringCreateWithCString.argtypes = [
                ctypes.c_void_p,
                ctypes.c_char_p,
                ctypes.c_uint32,
            ]
            cf.CFStringCreateWithCString.restype = ctypes.c_void_p
            cf.CFRelease.argtypes = [ctypes.c_void_p]
            midi_read_proc = ctypes.CFUNCTYPE(
                None, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p
            )
            cm.MIDIClientCreate.argtypes = [
                ctypes.c_void_p,
                ctypes.c_void_p,
                ctypes.c_void_p,
                ctypes.POINTER(ctypes.c_uint32),
            ]
            cm.MIDIClientCreate.restype = ctypes.c_int32
            cm.MIDIDestinationCreate.argtypes = [
                ctypes.c_uint32,
                ctypes.c_void_p,
                midi_read_proc,
                ctypes.c_void_p,
                ctypes.POINTER(ctypes.c_uint32),
            ]
            cm.MIDIDestinationCreate.restype = ctypes.c_int32
            cm.MIDIEndpointDispose.argtypes = [ctypes.c_uint32]
            cm.MIDIClientDispose.argtypes = [ctypes.c_uint32]

            is_arm64 = platform.machine().lower() in ("arm64", "aarch64")

            def _on_read(pktlist_ptr: int, _read_rc: Any, _src_rc: Any) -> None:
                if not pktlist_ptr:
                    return
                num = ctypes.c_uint32.from_address(pktlist_ptr).value
                cur = pktlist_ptr + 4
                chunk: list[bytes] = []
                for _ in range(min(num, 4096)):
                    length = ctypes.c_uint16.from_address(cur + 8).value
                    if length > 65535:
                        break
                    chunk.append(bytes(ctypes.string_at(cur + 10, length)))
                    nxt = cur + 10 + length
                    cur = ((nxt + 3) & ~3) if is_arm64 else nxt
                if chunk:
                    with self._lock:
                        self._packets.extend(chunk)

            cb = midi_read_proc(_on_read)
            cf_client = cf.CFStringCreateWithCString(None, b"dxca Virtual MIDI Client", 0x08000100)
            cf_dest = cf.CFStringCreateWithCString(None, self.name.encode("utf-8"), 0x08000100)
            if not cf_client or not cf_dest:
                return self
            self._cf_strs = [cf_client, cf_dest]
            if cm.MIDIClientCreate(cf_client, None, None, ctypes.byref(self._client)) != 0:
                return self
            if (
                cm.MIDIDestinationCreate(
                    self._client, cf_dest, cb, None, ctypes.byref(self._dest)
                )
                != 0
            ):
                cm.MIDIClientDispose(self._client)
                self._client = ctypes.c_uint32(0)
                return self
            self._cf = cf
            self._cm = cm
            self._cb_ref = cb
            self.active = True
            time.sleep(0.15)
        except Exception:  # noqa: BLE001
            self.active = False
        return self

    def __exit__(self, *_exc: Any) -> None:
        if self._cm is not None:
            if self._dest.value:
                self._cm.MIDIEndpointDispose(self._dest)
            if self._client.value:
                self._cm.MIDIClientDispose(self._client)
        if self._cf is not None:
            for s in self._cf_strs:
                if s:
                    self._cf.CFRelease(s)
        self._cf_strs = []
        self._cb_ref = None

    def summary(self) -> dict[str, Any]:
        with self._lock:
            pkts = list(self._packets)
        joined = b"".join(pkts)
        sysex_count = sum(1 for p in pkts if p.startswith(b"\xf0"))
        has_note_on = (b"\x90\x3c\x64\xc1\x18\x80\x3c\x00" in joined) or any(
            p == b"\x90\x3c\x64" for p in pkts
        )
        has_mt32_sysex = any(p.startswith(b"\xf0\x41\x10\x16\x12") for p in pkts)
        return {
            "endpoint_name": self.name,
            "packet_count": len(pkts),
            "sysex_count": sysex_count,
            "has_note_on": has_note_on,
            "has_mt32_sysex": has_mt32_sysex,
        }


def _export_xctrace(trace_bundle: Path, xml_out: Path) -> None:
    if not trace_bundle.exists():
        return
    toc_out = xml_out.with_name("xctrace-toc.xml")
    subprocess.run(
        ["xcrun", "xctrace", "export", "--input", str(trace_bundle), "--toc", "--output", str(toc_out)],
        check=False,
        capture_output=True,
        text=True,
    )
    schema = "time-profile"
    if toc_out.is_file():
        try:
            root = ET.parse(toc_out).getroot()
            schemas = [t.get("schema") for t in root.findall(".//table") if t.get("schema")]
            if "time-profile" not in schemas and schemas:
                schema = schemas[0]
        except ET.ParseError:
            pass
    subprocess.run(
        [
            "xcrun",
            "xctrace",
            "export",
            "--input",
            str(trace_bundle),
            "--xpath",
            f'/trace-toc/run[@number="1"]/data/table[@schema="{schema}"]',
            "--output",
            str(xml_out),
        ],
        check=False,
        capture_output=True,
        text=True,
    )


def run_leg(
    app: dict[str, Any],
    leg: str,
    run_dir: Path,
    app_bin: Path,
    app_cwd: Path,
    app_root: Path,
    wine_root: Path | None,
    prefix: Path | None,
    unix_arch: str,
    unix_build_dir: Path,
    pe_build_dir: Path,
    timeout_sec: int,
    extra_args: list[str],
    tap_wav: bool,
    trace_json: bool,
    use_xctrace: bool,
    metrics: bool,
    keep_staged: bool,
) -> dict[str, Any]:
    leg_dir = run_dir / leg
    leg_dir.mkdir(parents=True, exist_ok=True)
    stdout_path = run_dir / f"{leg}.stdout.log"
    stderr_path = run_dir / f"{leg}.stderr.log"

    requires_wine = bool(app.get("requires_wine"))
    auto_wav_tap = bool(app.get("expected_wav_tap"))
    tap_path = (leg_dir / "dxca_tap.wav") if (leg == "dxca" and (tap_wav or auto_wav_tap)) else None
    trace_path = (leg_dir / "dxca_trace.json") if (leg == "dxca" and trace_json) else None
    launcher_rel = app.get("launcher")
    launcher_path = (REPO_ROOT / launcher_rel).resolve() if launcher_rel else None

    if requires_wine:
        assert wine_root is not None
        if prefix is not None:
            prefix.mkdir(parents=True, exist_ok=True)
            drive_letter = app.get("install_drive_letter")
            if drive_letter and app_root.is_dir():
                ensure_install_drive_symlink(prefix, str(drive_letter), app_root)
        # Guarantee clean Wine baseline/starting state before running either leg.
        subprocess.run(
            _stage_cmd(True, wine_root, prefix, unix_arch, unix_build_dir, pe_build_dir),
            check=True,
            capture_output=True,
            text=True,
        )
        wine_bin = wine_root / "bin" / "wine"
        env = build_wine_env(app, leg, prefix, tap_path, trace_path, metrics)
        if launcher_path is not None:
            env["DXCA_EXPERIMENT_APP"] = str(app["name"])
            env["DXCA_EXPERIMENT_LEG"] = leg
            env["DXCA_EXPERIMENT_WINE_BIN"] = str(wine_bin)
            env["DXCA_EXPERIMENT_WINE_ROOT"] = str(wine_root)
            env["DXCA_EXPERIMENT_UNIX_ARCH"] = unix_arch
            if prefix is not None:
                env["DXCA_EXPERIMENT_PREFIX"] = str(prefix)
            env["DXCA_EXPERIMENT_BINARY"] = str(app_bin)
            env["DXCA_EXPERIMENT_APP_ROOT"] = str(app_root)
            env["DXCA_EXPERIMENT_WORKDIR"] = str(app_cwd)
            env["DXCA_EXPERIMENT_OUTPUT_DIR"] = str(leg_dir)
            env["DXCA_EXPERIMENT_LOG"] = str(stdout_path)
            env["DXCA_EXPERIMENT_DLL_OVERRIDES"] = env.get("WINEDLLOVERRIDES", "")
            winctl_bin = resolve_winctl_binary(unix_arch)
            if winctl_bin is not None:
                env["DXCA_EXPERIMENT_WINCTL_BIN"] = str(winctl_bin)
            dxmt9_root = resolve_dxmt9_root()
            if dxmt9_root is not None:
                env["DXCA_EXPERIMENT_DXMT9_ROOT"] = str(dxmt9_root)
            base_cmd = ["bash", str(launcher_path), *extra_args]
        else:
            base_cmd = [str(wine_bin), str(app_bin), *app.get("args", []), *extra_args]
    else:
        base_cmd = [str(app_bin), *app.get("args", []), *extra_args]
        env = os.environ.copy()

    xctrace_bundle = leg_dir / "cpu.trace"
    xctrace_xml = leg_dir / "time-profile.xml"
    exec_cmd = (
        [
            "xcrun",
            "xctrace",
            "record",
            "--template",
            "Time Profiler",
            "--time-limit",
            f"{timeout_sec}s",
            "--no-prompt",
            "--output",
            str(xctrace_bundle),
            "--launch",
            "--",
            *base_cmd,
        ]
        if use_xctrace
        else base_cmd
    )

    staged = False
    timed_out = False
    exit_code = -1
    midi_summary: dict[str, Any] | None = None
    t0 = time.monotonic()
    r0 = resource.getrusage(resource.RUSAGE_CHILDREN)
    try:
        with _VirtualCoreMidiDest(
            enabled=bool(app.get("virtual_midi_dest", False)) and requires_wine
        ) as vdest:
            if vdest.active and leg == "dxca":
                env["DXCA_EXPECT_COREMIDI_OUT"] = "1"
            if requires_wine and leg == "dxca":
                assert wine_root is not None
                subprocess.run(
                    _stage_cmd(
                        False,
                        wine_root,
                        prefix,
                        unix_arch,
                        unix_build_dir,
                        pe_build_dir,
                        include_mmdevapi=bool(app.get("stage_mmdevapi", False)),
                        include_xaudio2=bool(app.get("stage_xaudio2", False)),
                        include_dmusic=bool(app.get("stage_dmusic", False)),
                        include_xact=bool(app.get("stage_xact", False)),
                        include_sapi=bool(app.get("stage_sapi", False)),
                    ),
                    check=True,
                    capture_output=True,
                    text=True,
                )
                staged = True
                # Snapshot child rusage again so staging script cost is excluded from workload CPU.
                t0 = time.monotonic()
                r0 = resource.getrusage(resource.RUSAGE_CHILDREN)

            with stdout_path.open("w", encoding="utf-8") as fout, stderr_path.open("w", encoding="utf-8") as ferr:
                try:
                    proc = subprocess.run(
                        exec_cmd,
                        cwd=app_cwd if app_cwd.is_dir() else REPO_ROOT,
                        env=env,
                        stdout=fout,
                        stderr=ferr,
                        timeout=timeout_sec,
                        check=False,
                    )
                    exit_code = proc.returncode
                except subprocess.TimeoutExpired:
                    timed_out = True
                    exit_code = 124
                    if requires_wine and wine_root is not None:
                        wineserver_bin = wine_root / "bin" / "wineserver"
                        if wineserver_bin.is_file():
                            subprocess.run(
                                [str(wineserver_bin), "-k"],
                                env=env,
                                check=False,
                                capture_output=True,
                                text=True,
                            )
            if vdest.active:
                midi_summary = vdest.summary()
    finally:
        if staged and not keep_staged and requires_wine:
            assert wine_root is not None
            subprocess.run(
                _stage_cmd(True, wine_root, prefix, unix_arch, unix_build_dir, pe_build_dir),
                check=False,
                capture_output=True,
                text=True,
            )

    r1 = resource.getrusage(resource.RUSAGE_CHILDREN)
    wall_s = time.monotonic() - t0
    user_s = max(0.0, r1.ru_utime - r0.ru_utime)
    sys_s = max(0.0, r1.ru_stime - r0.ru_stime)

    if use_xctrace and xctrace_bundle.exists():
        _export_xctrace(xctrace_bundle, xctrace_xml)

    stdout_text = stdout_path.read_text(encoding="utf-8", errors="replace")
    stderr_text = stderr_path.read_text(encoding="utf-8", errors="replace")
    parsed_metrics = parse_dxca_metrics(stderr_text)
    efx_bench = parse_efx_bench(stdout_text)
    threshold_failures = (
        check_expected_metrics(parsed_metrics, app.get("expected_metrics", {}))
        if (leg == "dxca" and metrics and requires_wine)
        else []
    )
    conditions = wild_cond.evaluate_wild_conditions(
        app_name=str(app["name"]),
        leg=leg,
        stdout_text=stdout_text,
        stderr_text=stderr_text,
        leg_dir=leg_dir,
        metrics=parsed_metrics,
    )
    if conditions and conditions.get("errors"):
        threshold_failures.extend(conditions["errors"])

    artifacts: dict[str, Any] = {}
    if midi_summary is not None:
        artifacts["coremidi_out"] = midi_summary
        if leg == "dxca" and exit_code == 0:
            if midi_summary["packet_count"] < 3:
                threshold_failures.append(
                    f"coremidi_out packet_count {midi_summary['packet_count']} < 3"
                )
            if not midi_summary["has_note_on"]:
                threshold_failures.append("coremidi_out missing NoteOn 90 3C 64")
            if not midi_summary["has_mt32_sysex"]:
                threshold_failures.append("coremidi_out missing Roland MT-32 SysEx F0 41 10 16 12")
    if tap_path is not None and tap_path.is_file():
        if timed_out:
            _finalize_truncated_wav(tap_path)
        sys.path.insert(0, str(AUDIOTRACE_DIR))
        import analyze_audiotrace as atr  # noqa: PLC0415

        try:
            artifacts["wav"] = atr.analyze_wav(tap_path)
        except Exception as exc:  # noqa: BLE001
            artifacts["wav_error"] = str(exc)
    if leg == "dxca" and requires_wine and app.get("expected_wav_tap"):
        threshold_failures.extend(
            check_expected_wav_tap(
                artifacts.get("wav"),
                artifacts.get("wav_error"),
                app.get("expected_wav_tap") or {},
            )
        )
    if trace_path is not None and trace_path.is_file():
        sys.path.insert(0, str(AUDIOTRACE_DIR))
        import analyze_audiotrace as atr  # noqa: PLC0415

        try:
            artifacts["perfetto"] = atr.analyze_perfetto(trace_path)
        except Exception as exc:  # noqa: BLE001
            artifacts["perfetto_error"] = str(exc)
    if xctrace_xml.is_file():
        sys.path.insert(0, str(AUDIOTRACE_DIR))
        import analyze_audiotrace as atr  # noqa: PLC0415

        artifacts["xctrace"] = atr.analyze_xctrace(xctrace_xml)

    return {
        "leg": leg,
        "command": exec_cmd,
        "exit_code": exit_code,
        "timed_out": timed_out,
        "wall_s": round(wall_s, 4),
        "user_s": round(user_s, 4),
        "sys_s": round(sys_s, 4),
        "cpu_total_s": round(user_s + sys_s, 4),
        "stdout_log": str(stdout_path),
        "stderr_log": str(stderr_path),
        "metrics": parsed_metrics,
        "efx_bench": efx_bench,
        "wild_conditions": conditions,
        "threshold_failures": threshold_failures,
        "artifacts": artifacts,
    }


def _print_list(apps: list[dict[str, Any]], wild_only: bool = False) -> None:
    print("name | status | kind | requires_wine | supports_ab | timeout_s | launcher | binary")
    for app in apps:
        if wild_only and app.get("source_kind") != "external-application":
            continue
        bin_spec = app.get("binary") or app.get("binary_rel")
        launcher = app.get("launcher") or "-"
        print(
            f"{app['name']} | {app['status']} | {app['source_kind']} | {app['requires_wine']} | "
            f"{app['supports_ab']} | {app['timeout_sec']} | {launcher} | {bin_spec}"
        )


def _register_temp_prefix_cleanup(prefix: Path) -> None:
    def _cleanup() -> None:
        if prefix.exists():
            shutil.rmtree(prefix, ignore_errors=True)

    atexit.register(_cleanup)

    def _on_signal(signum: int, _frame: Any) -> None:
        _cleanup()
        raise SystemExit(128 + signum)

    for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        try:
            signal.signal(sig, _on_signal)
        except (ValueError, OSError):
            pass


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalogue", type=Path, default=CATALOGUE_PATH)
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--wild-only", action="store_true", help="Filter --list to external wild apps")
    parser.add_argument("--check-catalogue", action="store_true")
    parser.add_argument("--app", help="[[app]].name from experiments/CATALOGUE.toml")
    parser.add_argument("--mode", choices=("dxca", "baseline", "ab"), default="dxca")
    parser.add_argument("--wine-root", type=Path)
    parser.add_argument("--prefix", type=Path)
    parser.add_argument("--keep-prefix", action="store_true", help="Keep auto-created temp prefix under tmp/prefixes")
    parser.add_argument("--unix-build-dir", type=Path)
    parser.add_argument("--wow64-pe-build-dir", type=Path)
    parser.add_argument("--unix-arch", choices=("aarch64", "x86_64"))
    parser.add_argument("--out", type=Path)
    parser.add_argument("--timeout", type=int)
    parser.add_argument("--tap-wav", action="store_true")
    parser.add_argument("--trace-json", action="store_true")
    parser.add_argument("--xctrace", action="store_true")
    parser.add_argument("--metrics", dest="metrics", action="store_true", default=True)
    parser.add_argument("--no-metrics", dest="metrics", action="store_false")
    parser.add_argument("--keep-staged", action="store_true")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--extra-arg", action="append", default=[])
    args = parser.parse_args(argv)

    data = load_catalogue(args.catalogue)
    errors = validate_catalogue(data)
    if args.check_catalogue:
        if errors:
            for err in errors:
                print(f"catalogue error: {err}", file=sys.stderr)
            return 1
        print(f"catalogue ok: {len(data.get('app', []))} app(s) verified")
        if not args.app and not args.list:
            return 0
    elif errors:
        for err in errors:
            print(f"catalogue error: {err}", file=sys.stderr)
        return 1

    apps = data.get("app", [])
    if args.list:
        _print_list(apps, wild_only=args.wild_only)
        return 0

    if not args.app:
        parser.error("specify --app, --list, or --check-catalogue")

    app = next((a for a in apps if a["name"] == args.app), None)
    if app is None:
        print(f"run_experiment: unknown app '{args.app}'", file=sys.stderr)
        return 2
    if args.mode in ("baseline", "ab") and not app.get("supports_ab", False):
        print(f"run_experiment: app '{args.app}' does not support mode '{args.mode}'", file=sys.stderr)
        return 2

    runtime = data.get("runtime", {})
    unix_arch = args.unix_arch or str(runtime.get("unix_arch", "aarch64"))
    unix_build_dir = (args.unix_build_dir or (REPO_ROOT / str(runtime.get("unix_build_dir", "build-arm64-builtin")))).resolve()
    pe_build_dir = (args.wow64_pe_build_dir or (REPO_ROOT / str(runtime.get("wow64_pe_build_dir", "build-win32-x86-builtin")))).resolve()
    timeout_sec = args.timeout if args.timeout and args.timeout > 0 else int(app["timeout_sec"])

    app_bin, app_cwd, app_root = resolve_app_binary(app)
    wine_root = resolve_wine_root(runtime, args.wine_root) if app["requires_wine"] else None

    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    run_dir = (args.out or (REPO_ROOT / "experiments" / "output" / f"{stamp}_{args.app}_{args.mode}")).resolve()
    env_prefix = os.environ.get("DXCA_WINE_PREFIX")
    auto_temp_prefix = False
    if args.prefix or env_prefix:
        prefix = (args.prefix or Path(env_prefix)).resolve()
    elif app["requires_wine"]:
        prefix = (DEFAULT_TEMP_PREFIX_ROOT / f"dxca-exp-{stamp}-{args.app}-{os.getpid()}").resolve()
        auto_temp_prefix = True
    else:
        prefix = None

    launcher_rel = app.get("launcher")
    launcher_path = (REPO_ROOT / launcher_rel).resolve() if launcher_rel else None
    winctl_bin = resolve_winctl_binary(unix_arch) if app["requires_wine"] else None
    dxmt9_root = resolve_dxmt9_root() if app.get("dxmt9_coexist") else None

    legs = ["baseline", "dxca"] if args.mode == "ab" else [args.mode]
    if args.dry_run:
        plan = {
            "app": app["name"],
            "mode": args.mode,
            "legs": legs,
            "binary": str(app_bin),
            "binary_exists": app_bin.is_file(),
            "app_root": str(app_root),
            "cwd": str(app_cwd),
            "launcher": str(launcher_path) if launcher_path else None,
            "launcher_env": app.get("launcher_env") or {},
            "allow_timeout": bool(app.get("allow_timeout", False)),
            "install_drive_letter": app.get("install_drive_letter"),
            "dxmt9_root": str(dxmt9_root) if dxmt9_root else None,
            "winctl_binary": str(winctl_bin) if winctl_bin else None,
            "wine_root": str(wine_root) if wine_root else None,
            "prefix": str(prefix) if prefix else None,
            "auto_temp_prefix": auto_temp_prefix,
            "unix_arch": unix_arch,
            "unix_build_dir": str(unix_build_dir),
            "wow64_pe_build_dir": str(pe_build_dir),
            "out": str(run_dir),
            "timeout_sec": timeout_sec,
            "tap_wav": args.tap_wav,
            "trace_json": args.trace_json,
            "xctrace": args.xctrace,
            "dxca_dll_overrides": build_wine_env(app, "dxca", None, None, None, metrics=False).get("WINEDLLOVERRIDES")
            if app["requires_wine"]
            else None,
            "baseline_dll_overrides": build_wine_env(app, "baseline", None, None, None, metrics=False).get("WINEDLLOVERRIDES")
            if app["requires_wine"] and app.get("supports_ab")
            else None,
        }
        print(json.dumps(plan, indent=2))
        return 0

    if not app_bin.is_file():
        print(f"run_experiment: missing binary {app_bin}", file=sys.stderr)
        return 2
    if app["requires_wine"] and (wine_root is None or not (wine_root / "bin" / "wine").is_file()):
        print(f"run_experiment: missing Wine root/binary under {wine_root}", file=sys.stderr)
        return 2

    if auto_temp_prefix and prefix is not None and not args.keep_prefix:
        _register_temp_prefix_cleanup(prefix)

    run_dir.mkdir(parents=True, exist_ok=True)
    leg_results: dict[str, dict[str, Any]] = {}
    for leg in legs:
        res = run_leg(
            app=app,
            leg=leg,
            run_dir=run_dir,
            app_bin=app_bin,
            app_cwd=app_cwd,
            app_root=app_root,
            wine_root=wine_root,
            prefix=prefix,
            unix_arch=unix_arch,
            unix_build_dir=unix_build_dir,
            pe_build_dir=pe_build_dir,
            timeout_sec=timeout_sec,
            extra_args=args.extra_arg,
            tap_wav=args.tap_wav,
            trace_json=args.trace_json,
            use_xctrace=args.xctrace,
            metrics=args.metrics,
            keep_staged=args.keep_staged,
        )
        leg_results[leg] = res

    summary: dict[str, Any] = {
        "schema": 1,
        "app": app["name"],
        "mode": args.mode,
        "timestamp_utc": stamp,
        "out_dir": str(run_dir),
        "legs": leg_results,
    }
    if "baseline" in leg_results and "dxca" in leg_results:
        summary["ab"] = summarize_ab_pair(leg_results["baseline"], leg_results["dxca"])

    (run_dir / "ab_summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")

    print(f"[run-experiment] app={app['name']} mode={args.mode} out={run_dir}")
    for leg, res in leg_results.items():
        print(
            f"  {leg}: rc={res['exit_code']} wall={res['wall_s']:.3f}s "
            f"cpu={res['cpu_total_s']:.3f}s (u={res['user_s']:.3f}s s={res['sys_s']:.3f}s) "
            f"metrics={res['metrics']}"
        )
        if res["threshold_failures"]:
            print(f"  {leg} THRESHOLD FAILURES: {res['threshold_failures']}", file=sys.stderr)
    if "ab" in summary:
        print(f"  A/B delta: {summary['ab']}")

    allow_timeout = bool(app.get("allow_timeout", False))
    ok = all(
        (r["exit_code"] == 0 or (allow_timeout and r["timed_out"]))
        and not r["threshold_failures"]
        for r in leg_results.values()
    )
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
