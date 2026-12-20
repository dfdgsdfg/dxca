#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Apply SFIV Benchmark display settings into the active Wine prefix."""

from __future__ import annotations

import getpass
import os
import re
from pathlib import Path


def config_path(prefix: Path) -> Path:
    """Resolve CAPCOM/STREETFIGHTERIVBENCHMARK/config.ini under prefix."""
    try:
        registry = (prefix / "user.reg").read_text(encoding="utf-8", errors="replace")
    except FileNotFoundError:
        registry = ""
    match = re.search(
        r'^"Local AppData"="C:\\\\users\\\\([^\\/:"]+)\\\\AppData\\\\Local"$',
        registry,
        re.IGNORECASE | re.MULTILINE,
    )
    user = match.group(1) if match else getpass.getuser()
    users = prefix.resolve() / "drive_c" / "users"
    path = users / user / "AppData" / "Local" / "CAPCOM" / "STREETFIGHTERIVBENCHMARK" / "config.ini"
    if not path.resolve().is_relative_to(users) or path.is_symlink():
        raise ValueError(f"SFIV config outside Wine profile or symlinked: {path}")
    return path


def update_display_config(
    data: bytes,
    resolution: str = "1280x800",
    disable_vsync: bool = True,
) -> bytes:
    """Ensure [DISPLAY] has the requested resolution and VSync setting."""
    newline = b"\r\n" if (b"\r\n" in data or not data) else b"\n"
    lines = data.splitlines(keepends=True)
    start = next(
        (i for i, ln in enumerate(lines) if ln.strip().upper() == b"[DISPLAY]"),
        None,
    )
    if start is None:
        if data and not data.endswith(b"\n"):
            lines[-1] += newline
        start = len(lines)
        lines.append(b"[DISPLAY]" + newline)
    end = next(
        (i for i in range(start + 1, len(lines)) if lines[i].lstrip().startswith(b"[")),
        len(lines),
    )
    settings: dict[bytes, bytes] = {b"Resolution": resolution.encode("ascii")}
    if disable_vsync:
        settings[b"VSync"] = b"OFF"
    for key, value in settings.items():
        for i in range(start + 1, end):
            name, sep, rest = lines[i].partition(b"=")
            if sep and name.strip().lower() == key.lower():
                tail = rest[len(rest.rstrip(b"\r\n")) :]
                lines[i] = name + sep + value + (tail or newline)
                break
        else:
            if not lines[end - 1].endswith(b"\n"):
                lines[end - 1] += newline
            lines.insert(end, key + b"=" + value + newline)
            end += 1
    return b"".join(lines)


def main() -> int:
    prefix_raw = os.environ.get("DXCA_EXPERIMENT_PREFIX") or os.environ.get("WINEPREFIX")
    if not prefix_raw:
        raise SystemExit("sfiv_config: missing DXCA_EXPERIMENT_PREFIX / WINEPREFIX")
    resolution = os.environ.get("DXCA_SFIV_RESOLUTION", "1280x800")
    disable_vsync = os.environ.get("DXCA_DISABLE_VSYNC", "1") != "0"
    cfg = config_path(Path(prefix_raw))
    original = cfg.read_bytes() if cfg.exists() else b""
    updated = update_display_config(original, resolution=resolution, disable_vsync=disable_vsync)
    if original != updated:
        cfg.parent.mkdir(parents=True, exist_ok=True)
        cfg.write_bytes(updated)
    out_dir = os.environ.get("DXCA_EXPERIMENT_OUTPUT_DIR")
    if out_dir:
        out_path = Path(out_dir)
        out_path.mkdir(parents=True, exist_ok=True)
        (out_path / "sfiv-requested.ini").write_bytes(updated)
    print(f"[sfiv] requested resolution={resolution} config={cfg}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
