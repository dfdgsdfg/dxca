#!/usr/bin/env python3
"""Audit that PE headers and PE frontends never pull in macOS audio/ObjC APIs."""

from __future__ import annotations

import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
PE_SCAN_DIRS = (
    REPO_ROOT / "include" / "dxca",
    REPO_ROOT / "src" / "asio",
    REPO_ROOT / "src" / "avrt",
    REPO_ROOT / "src" / "dmusic",
    REPO_ROOT / "src" / "dsound",
    REPO_ROOT / "src" / "dxca" / "config",
    REPO_ROOT / "src" / "dxca" / "generated",
    REPO_ROOT / "src" / "dxca" / "protocol",
    REPO_ROOT / "src" / "openal",
    REPO_ROOT / "src" / "sapi",
    REPO_ROOT / "src" / "wasapi",
    REPO_ROOT / "src" / "winedxca" / "pe",
    REPO_ROOT / "src" / "xact",
    REPO_ROOT / "src" / "xaudio2",
)
SOURCE_SUFFIXES = {".h", ".hpp", ".c", ".cpp", ".m", ".mm"}

FORBIDDEN_PATTERNS = (
    (
        re.compile(
            r"#\s*(include|import)\s*<\s*(CoreAudio|CoreMIDI|CoreMotion|AudioToolbox|AudioUnit|"
            r"CoreFoundation|AVFoundation|AVFAudio|Foundation|AppKit|Cocoa|Metal|Speech|"
            r"ApplicationServices|mach|dispatch|os|objc)/"
        ),
        "macOS framework/runtime include",
    ),
    (re.compile(r"@(interface|implementation|protocol)\b"), "Objective-C directive"),
    (re.compile(r"\bobjc_msgSend\b"), "Objective-C runtime dispatch"),
    (
        re.compile(r"\b(?:std::)?mem(?:set|cpy)\s*\([^;]*(?:->|\.)dwSize\b"),
        "untrusted caller dwSize passed as memset/memcpy length",
    ),
    (
        re.compile(r"\b(?:std::)?memset\s*\([^,]+,\s*0\s*,\s*(?:dwParam2|paramsLen|cbPropData)\s*\)"),
        "unbounded caller length passed directly to memset",
    ),
    (
        re.compile(r'\bLoadLibraryW\s*\(\s*L"(?:dsound|mfplat)\.dll"\s*\)'),
        "uncached LoadLibraryW handle leak (use dxca::protocol::loadCachedSystemModule)",
    ),
    (
        re.compile(r"\bWaitForSingleObject\s*\([^,]*Thread[^,]*,\s*\d+u?\s*\)"),
        "finite-timeout worker thread join risking UAF (use dxca::protocol::joinWorkerThread)",
    ),
    (
        re.compile(r"\b(?:std::|::)?v?swprintf\s*\("),
        "swprintf/vswprintf (links against legacy 2-arg ntdll!swprintf on Wine PE; use snprintf + ASCII/UTF-16 widen)",
    ),
)


def main() -> int:
    errors: list[str] = []
    scanned = 0
    for root in PE_SCAN_DIRS:
        if not root.exists():
            continue
        for path in sorted(root.rglob("*")):
            if not path.is_file() or path.suffix not in SOURCE_SUFFIXES:
                continue
            scanned += 1
            rel = path.relative_to(REPO_ROOT).as_posix()
            text = path.read_text(encoding="utf-8", errors="replace")
            for lineno, line in enumerate(text.splitlines(), 1):
                for regex, label in FORBIDDEN_PATTERNS:
                    if regex.search(line):
                        errors.append(f"{rel}:{lineno}: forbidden {label} in PE/shared boundary")

    if errors:
        for err in errors:
            print(f"PE boundary audit: {err}", file=sys.stderr)
        return 1

    print(f"PE boundary audit ok: {scanned} files scanned")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
