#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Parse launcher and application logs for dxca wild audio benchmark runs."""

from __future__ import annotations

import re
from pathlib import Path
from typing import Any

WILD_TITLES = {
    "app-openal-stkcop-bench": "stkcop",
    "app-dsound-sfiv-bench": "sfiv",
    "app-openal-heaven-bench": "heaven",
    "app-xaudio2-heaven-bench": "heaven",
    "app-openal-valley-bench": "valley",
    "app-xaudio2-valley-bench": "valley",
    "app-dsound-ffxi-bench3": "ffxi",
    "app-xaudio2-ffxiv-arr-bench": "ffxiv",
    "app-dsound-tlr-bench": "tlr",
    "app-dsound-3dmark03": "3dmark03",
    "app-dsound-3dmark2001se": "3dmark2001se",
    "app-dsound-dmc4-bench": "dmc4",
    "app-dsound-re5-bench": "re5",
    "app-openal-sanctuary-bench": "sanctuary",
    "app-openal-tropics-bench": "tropics",
}

_STKCOP_CFG_RE = re.compile(
    r"^\[stkcop\]\s+config:\s+lane=(\S+)\s+preset=(\S+)\s+renderer=(\S+)\s+vid_mode=(\S+)\s+snd_efx=(\S+)"
)
_UNIGINE_LAUNCH_RE = re.compile(
    r"^\[(heaven|valley)\]\s+launch=(\S+)\s+sound_app=(\S+)\s+quality=(\S+)\s+resolution=(\d+x\d+)"
)
_UNIGINE_LEGACY_LAUNCH_RE = re.compile(
    r"^\[(sanctuary|tropics)\]\s+launch=(\S+)\s+sound_app=(\S+)\s+resolution=(\d+x\d+)"
)
_TLR_LAUNCH_RE = re.compile(r"^\[tlr\]\s+launch=(\S+)\s+resolution=(\d+x\d+)")
_FFXI_LAUNCH_RE = re.compile(r"^\[ffxi-bench3\]\s+mode=(\S+)")
_FFXIV_LAUNCH_RE = re.compile(r"^\[ffxiv-arr\]\s+preset=(\S+)\s+resolution=(\d+x\d+)")
_3DMARK_LANE_RE = re.compile(r"^\[3dmark-lane\]\s+product=(\S+)\s+lane=(\S+)\s+source=(\S+)")
_3DMARK2001_LAUNCH_RE = re.compile(r"^\[3dmark2001se\]\s+mode=(\S+)")
_DMC4_LAUNCH_RE = re.compile(r"^\[dmc4\]\s+launch=(\S+)\s+resolution=(\d+x\d+)")
_RE5_LAUNCH_RE = re.compile(r"^\[re5\]\s+resolution=(\d+x\d+)")
_SFIV_LAUNCH_RE = re.compile(r"^\[sfiv\]\s+launch=(\S+)")


def evaluate_wild_conditions(
    app_name: str,
    leg: str,
    stdout_text: str,
    stderr_text: str,
    leg_dir: Path,
    metrics: dict[str, int],
) -> dict[str, Any] | None:
    """Extract title-specific launch & audio qualification markers."""
    title = WILD_TITLES.get(app_name)
    if not title:
        return None

    combined = f"{stdout_text}\n{stderr_text}"
    lines = [ln.strip() for ln in combined.splitlines()]
    cond: dict[str, Any] = {"title": title, "leg": leg, "warnings": [], "errors": []}

    if title == "stkcop":
        for ln in lines:
            m = _STKCOP_CFG_RE.match(ln)
            if m:
                cond.update(
                    lane=m.group(1),
                    preset=m.group(2),
                    renderer=m.group(3),
                    vid_mode=m.group(4),
                    snd_efx=m.group(5),
                )
        xray_log = leg_dir / "xray_engine.log"
        if xray_log.is_file():
            xtxt = xray_log.read_text(encoding="utf-8", errors="replace")
            cond["xray_log_present"] = True
            cond["selected_dxca_device"] = "dxca CoreAudio" in xtxt or "efx[yes]" in xtxt
            cond["eax2_present"] = "EAX 2.0 extension: present" in xtxt
            cond["shader_portal_error"] = "Shader 'portal' not found" in xtxt
            if cond["shader_portal_error"]:
                cond["errors"].append("CoP hit startup Shader 'portal' error")
        else:
            cond["xray_log_present"] = False

    elif title in ("heaven", "valley"):
        for ln in lines:
            m = _UNIGINE_LAUNCH_RE.match(ln)
            if m:
                cond.update(
                    launch=m.group(2),
                    sound_app=m.group(3),
                    quality=m.group(4),
                    resolution=m.group(5),
                )
            if ln == f"[{title}] phoronix=running":
                cond["phoronix_running"] = True
        log_html = leg_dir / f"{title}_log.html"
        if log_html.is_file():
            htxt = log_html.read_text(encoding="utf-8", errors="replace")
            cond["unigine_log_present"] = True
            cond["phoronix_running"] = cond.get("phoronix_running", False) or (
                "Phoronix running" in htxt
            )
            cond["sound_init_openal"] = "ALSound" in htxt or "OpenAL" in htxt
            cond["sound_init_xaudio2"] = "XAudio2" in htxt
            if "sound_app" in cond and cond["sound_app"] == "null":
                cond["warnings"].append("Unigine launched with -sound_app null (audio disabled)")
        else:
            cond["unigine_log_present"] = False

    elif title == "sfiv":
        for ln in lines:
            m = _SFIV_LAUNCH_RE.match(ln)
            if m:
                cond["launch"] = m.group(1)
            if ln.startswith("[sfiv] menu-enter=sent"):
                cond["menu_enter_sent"] = True
        cond["config_recorded"] = (leg_dir / "sfiv-requested.ini").is_file()

    elif title == "tlr":
        for ln in lines:
            m = _TLR_LAUNCH_RE.match(ln)
            if m:
                cond.update(launch=m.group(1), resolution=m.group(2))
            if ln == "[tlr] eula=accepted":
                cond["eula_accepted"] = True
            if ln.startswith("[tlr] menu-start=sent"):
                cond["menu_start_sent"] = True

    elif title == "ffxi":
        for ln in lines:
            m = _FFXI_LAUNCH_RE.match(ln)
            if m:
                cond["mode"] = m.group(1)

    elif title == "ffxiv":
        for ln in lines:
            m = _FFXIV_LAUNCH_RE.match(ln)
            if m:
                cond.update(preset=m.group(1), resolution=m.group(2))

    elif title in ("sanctuary", "tropics"):
        for ln in lines:
            m = _UNIGINE_LEGACY_LAUNCH_RE.match(ln)
            if m:
                cond.update(launch=m.group(2), sound_app=m.group(3), resolution=m.group(4))
            if ln == f"[{title}] phoronix=running":
                cond["phoronix_running"] = True
        log_html = leg_dir / f"{title}_log.html"
        if log_html.is_file():
            htxt = log_html.read_text(encoding="utf-8", errors="replace")
            cond["unigine_log_present"] = True
            cond["phoronix_running"] = cond.get("phoronix_running", False) or (
                "Phoronix running" in htxt
            )
            cond["sound_init_openal"] = "ALSound" in htxt or "OpenAL" in htxt
            cond["efx_found"] = "Found ALC_EXT_EFX" in htxt or "Found EFX Reverb" in htxt
            if "sound_app" in cond and cond["sound_app"] == "null":
                cond["warnings"].append("Unigine launched with -sound_app null (audio disabled)")
        else:
            cond["unigine_log_present"] = False

    elif title == "3dmark2001se":
        for ln in lines:
            m = _3DMARK2001_LAUNCH_RE.match(ln)
            if m:
                cond["mode"] = m.group(1)

    elif title == "dmc4":
        for ln in lines:
            m = _DMC4_LAUNCH_RE.match(ln)
            if m:
                cond.update(launch=m.group(1), resolution=m.group(2))
            if ln == "[dmc4] menu-enter=sent":
                cond["menu_enter_sent"] = True

    elif title == "re5":
        for ln in lines:
            m = _RE5_LAUNCH_RE.match(ln)
            if m:
                cond["resolution"] = m.group(1)

    elif title == "3dmark03":
        fmod_dialog_dismissed = False
        for ln in lines:
            m = _3DMARK_LANE_RE.match(ln)
            if m:
                cond.update(product=m.group(1), lane=m.group(2), lane_source=m.group(3))
            if ln == "[3dmark03] fmod-dialog=dismissed":
                fmod_dialog_dismissed = True
        cond["fmod_dialog_dismissed"] = fmod_dialog_dismissed
        if leg == "dxca" and fmod_dialog_dismissed:
            cond["errors"].append("3DMark03 FMOD reported DirectSound driver error under dxca")

    if leg == "dxca":
        cond["dxca_packets_sent"] = metrics.get("ring_packets_sent", 0)
        cond["dxca_rt_underruns"] = metrics.get("rt_underruns", 0)
        cond["dxca_control_ring_stalls"] = metrics.get("control_ring_stalls", 0)

    return cond
