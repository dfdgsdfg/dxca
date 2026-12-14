#!/usr/bin/env python3
"""Lightweight PE32/PE32+ audio binary probe helper for the audioprobe skill.

Pure standard-library Python helper for Tier 1 static inspection of target
Windows executables and audio DLLs (OpenAL, DirectSound, EAX, WASAPI, XAudio2).
"""

from __future__ import annotations

import argparse
import collections
import hashlib
import json
import math
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
from dataclasses import dataclass

AUDIO_DLL_STEMS = (
    "openal32",
    "wrap_oal",
    "soft_oal",
    "dsound",
    "eax",
    "winmm",
    "mmdevapi",
    "xaudio2",
    "x3daudio",
    "xactengine",
    "fmod",
    "mss32",
    "binkw",
    "vorbis",
    "ogg",
)

AUDIO_VTABLES: dict[str, list[str]] = {
    "IDirectSound8": [
        "QueryInterface",
        "AddRef",
        "Release",
        "CreateSoundBuffer",
        "GetCaps",
        "DuplicateSoundBuffer",
        "SetCooperativeLevel",
        "Compact",
        "GetSpeakerConfig",
        "SetSpeakerConfig",
        "Initialize",
        "VerifyCertification",
    ],
    "IDirectSoundBuffer8": [
        "QueryInterface",
        "AddRef",
        "Release",
        "GetCaps",
        "GetCurrentPosition",
        "GetFormat",
        "GetVolume",
        "GetPan",
        "GetFrequency",
        "GetStatus",
        "Initialize",
        "Lock",
        "Play",
        "SetCurrentPosition",
        "SetFormat",
        "SetVolume",
        "SetPan",
        "SetFrequency",
        "Stop",
        "Unlock",
        "Restore",
        "SetFX",
        "AcquireResources",
        "GetObjectInPath",
    ],
    "IDirectSound3DListener": [
        "QueryInterface",
        "AddRef",
        "Release",
        "GetAllParameters",
        "GetDistanceFactor",
        "GetDopplerFactor",
        "GetOrientation",
        "GetPosition",
        "GetRolloffFactor",
        "GetVelocity",
        "SetAllParameters",
        "SetDistanceFactor",
        "SetDopplerFactor",
        "SetOrientation",
        "SetPosition",
        "SetRolloffFactor",
        "SetVelocity",
        "CommitDeferredSettings",
    ],
    "IDirectSound3DBuffer": [
        "QueryInterface",
        "AddRef",
        "Release",
        "GetAllParameters",
        "GetConeAngles",
        "GetConeOrientation",
        "GetConeOutsideVolume",
        "GetMaxDistance",
        "GetMinDistance",
        "GetMode",
        "GetPosition",
        "GetVelocity",
        "SetAllParameters",
        "SetConeAngles",
        "SetConeOrientation",
        "SetConeOutsideVolume",
        "SetMaxDistance",
        "SetMinDistance",
        "SetMode",
        "SetPosition",
        "SetVelocity",
    ],
    "IDirectSoundNotify": [
        "QueryInterface",
        "AddRef",
        "Release",
        "SetNotificationPositions",
    ],
    "IKsPropertySet": [
        "QueryInterface",
        "AddRef",
        "Release",
        "Set",
        "Get",
        "QuerySupport",
    ],
    "IDirectSoundCapture8": [
        "QueryInterface",
        "AddRef",
        "Release",
        "CreateCaptureBuffer",
        "GetCaps",
        "Initialize",
    ],
    "IDirectSoundCaptureBuffer8": [
        "QueryInterface",
        "AddRef",
        "Release",
        "GetCaps",
        "GetCurrentPosition",
        "GetFormat",
        "GetStatus",
        "Initialize",
        "Lock",
        "Start",
        "Stop",
        "Unlock",
        "GetObjectInPath",
        "GetFXStatus",
    ],
    "IMMDeviceEnumerator": [
        "QueryInterface",
        "AddRef",
        "Release",
        "EnumAudioEndpoints",
        "GetDefaultAudioEndpoint",
        "GetDevice",
        "RegisterEndpointNotificationCallback",
        "UnregisterEndpointNotificationCallback",
    ],
    "IAudioClient": [
        "QueryInterface",
        "AddRef",
        "Release",
        "Initialize",
        "GetBufferSize",
        "GetStreamLatency",
        "GetCurrentPadding",
        "IsFormatSupported",
        "GetMixFormat",
        "GetDevicePeriod",
        "Start",
        "Stop",
        "Reset",
        "SetEventHandle",
        "GetService",
    ],
    "IAudioRenderClient": [
        "QueryInterface",
        "AddRef",
        "Release",
        "GetBuffer",
        "ReleaseBuffer",
    ],
    "IAudioCaptureClient": [
        "QueryInterface",
        "AddRef",
        "Release",
        "GetBuffer",
        "ReleaseBuffer",
        "GetNextPacketSize",
    ],
    "IAudioClock": [
        "QueryInterface",
        "AddRef",
        "Release",
        "GetFrequency",
        "GetPosition",
        "GetCharacteristics",
    ],
    "IXAudio2": [
        "QueryInterface",
        "AddRef",
        "Release",
        "RegisterForCallbacks",
        "UnregisterForCallbacks",
        "CreateSourceVoice",
        "CreateSubmixVoice",
        "CreateMasteringVoice",
        "StartEngine",
        "StopEngine",
        "CommitChanges",
        "GetPerformanceData",
        "SetDebugConfiguration",
    ],
}


def guid_bytes(guid_str: str) -> bytes:
    parts = guid_str.split("-")
    d1 = int(parts[0], 16)
    d2 = int(parts[1], 16)
    d3 = int(parts[2], 16)
    tail = bytes.fromhex(parts[3] + parts[4])
    return struct.pack("<IHH", d1, d2, d3) + tail


KNOWN_AUDIO_GUIDS: dict[str, bytes] = {
    "IID_IDirectSound": guid_bytes("279AFA83-4981-11CE-A521-0020AF0BE560"),
    "IID_IDirectSound8": guid_bytes("C50A7E93-F395-4834-9EF6-7FA99DE50966"),
    "IID_IDirectSoundBuffer": guid_bytes("279AFA85-4981-11CE-A521-0020AF0BE560"),
    "IID_IDirectSoundBuffer8": guid_bytes("6825A449-7524-4D82-920F-50E36AB3AB1E"),
    "IID_IDirectSound3DListener": guid_bytes("279AFA84-4981-11CE-A521-0020AF0BE560"),
    "IID_IDirectSound3DBuffer": guid_bytes("279AFA86-4981-11CE-A521-0020AF0BE560"),
    "IID_IDirectSoundNotify": guid_bytes("B0210783-89CD-11D0-AF08-00A0C925CD16"),
    "IID_IKsPropertySet": guid_bytes("31EFAC30-515C-11D0-A9AA-00AA0061BE93"),
    "IID_IDirectSoundCapture": guid_bytes("B0210781-89CD-11D0-AF08-00A0C925CD16"),
    "IID_IDirectSoundCaptureBuffer": guid_bytes("B0210782-89CD-11D0-AF08-00A0C925CD16"),
    "IID_IDirectSoundCaptureBuffer8": guid_bytes("00990DF4-0DBB-4872-833E-6D303E80AEB6"),
    "IID_IMMDeviceEnumerator": guid_bytes("A95664D2-9614-4F35-A746-DE8DB63617E6"),
    "IID_IAudioClient": guid_bytes("1CB9AD4C-DBFA-4C32-B178-C2F568A703B2"),
    "IID_IAudioRenderClient": guid_bytes("F294ACFC-3146-4483-A7BF-ADDCA7C260E2"),
    "IID_IAudioCaptureClient": guid_bytes("C8ADBD64-E71E-48A0-A4DE-185C395CD317"),
    "IID_IAudioClock": guid_bytes("CD63314F-3FBA-4A1B-812C-EF96358728E7"),
    "DSPROPSETID_EAX20_Listener": guid_bytes("0306A6A8-B224-11D2-99E5-0000E8D8C722"),
    "DSPROPSETID_EAX20_Buffer": guid_bytes("0306A6A7-B224-11D2-99E5-0000E8D8C722"),
    "DSPROPSETID_EAX30_Listener": guid_bytes("A8FA6882-B476-11D3-BDB9-00C0F02DDF87"),
    "DSPROPSETID_EAX30_Buffer": guid_bytes("A8FA6881-B476-11D3-BDB9-00C0F02DDF87"),
}

AUDIO_STRING_RES = (
    re.compile(r"\bAL_[A-Z0-9_]{3,}\b"),
    re.compile(r"\bALC_[A-Z0-9_]{3,}\b"),
    re.compile(r"\bal[A-Z][A-Za-z0-9_]{2,}\b"),
    re.compile(r"\balc[A-Z][A-Za-z0-9_]{2,}\b"),
    re.compile(r"\bEAX[A-Za-z0-9_]*\b"),
    re.compile(r"\bDirectSound[A-Za-z0-9_]*\b"),
    re.compile(r"\b(?:Generic Software|Generic Hardware|OpenAL32|wrap_oal|soft_oal|eax\.dll)\b", re.I),
    re.compile(r"\bsnd_[a-z0-9_]+\b"),
)

ASCII_RUN_RE = re.compile(rb"[\x20-\x7e]{4,}")
UTF16LE_RUN_RE = re.compile(rb"(?:[\x20-\x7e]\x00){4,}")


@dataclass
class Section:
    name: str
    virtual_size: int
    virtual_address: int
    raw_size: int
    raw_offset: int
    entropy: float


class PeImage:
    def __init__(self, path: pathlib.Path) -> None:
        self.path = path
        self.data = path.read_bytes()
        self.sha256 = hashlib.sha256(self.data).hexdigest()

        if len(self.data) < 0x40 or self.data[:2] != b"MZ":
            raise ValueError(f"{path}: missing MZ DOS header")
        pe_offset = struct.unpack_from("<I", self.data, 0x3C)[0]
        if pe_offset + 24 > len(self.data) or self.data[pe_offset : pe_offset + 4] != b"PE\x00\x00":
            raise ValueError(f"{path}: missing PE signature")

        coff_off = pe_offset + 4
        self.machine, num_sections, _, _, _, opt_size, _ = struct.unpack_from(
            "<HHIIIHH", self.data, coff_off
        )
        opt_off = coff_off + 20
        magic = struct.unpack_from("<H", self.data, opt_off)[0]
        if magic == 0x10B:
            self.is_pe32_plus = False
            self.image_base = struct.unpack_from("<I", self.data, opt_off + 28)[0]
            dd_off = opt_off + 96
            num_dd = struct.unpack_from("<I", self.data, opt_off + 92)[0]
        elif magic == 0x20B:
            self.is_pe32_plus = True
            self.image_base = struct.unpack_from("<Q", self.data, opt_off + 24)[0]
            dd_off = opt_off + 112
            num_dd = struct.unpack_from("<I", self.data, opt_off + 108)[0]
        else:
            raise ValueError(f"{path}: unsupported PE optional magic 0x{magic:x}")

        self.data_dirs: list[tuple[int, int]] = []
        for idx in range(min(num_dd, 16)):
            rva, size = struct.unpack_from("<II", self.data, dd_off + idx * 8)
            self.data_dirs.append((rva, size))

        sec_off = opt_off + opt_size
        self.sections: list[Section] = []
        for idx in range(num_sections):
            entry = sec_off + idx * 40
            raw_name, vsize, vaddr, rsize, roff = struct.unpack_from("<8sIIII", self.data, entry)
            name = raw_name.split(b"\x00", 1)[0].decode("ascii", errors="replace")
            sec_bytes = self.data[roff : roff + rsize] if rsize > 0 else b""
            self.sections.append(
                Section(
                    name=name,
                    virtual_size=vsize,
                    virtual_address=vaddr,
                    raw_size=rsize,
                    raw_offset=roff,
                    entropy=_shannon_entropy(sec_bytes),
                )
            )

    @property
    def arch_name(self) -> str:
        return {
            0x014C: "i386",
            0x8664: "x86_64",
            0xAA64: "arm64",
        }.get(self.machine, f"0x{self.machine:04x}")

    def rva_to_offset(self, rva: int) -> int | None:
        if rva == 0:
            return None
        for sec in self.sections:
            span = max(sec.virtual_size, sec.raw_size)
            if sec.virtual_address <= rva < sec.virtual_address + span:
                off = sec.raw_offset + (rva - sec.virtual_address)
                if 0 <= off < len(self.data):
                    return off
        if rva < len(self.data):
            return rva
        return None

    def read_cstr(self, rva: int) -> str:
        off = self.rva_to_offset(rva)
        if off is None:
            return ""
        end = self.data.find(b"\x00", off, min(len(self.data), off + 512))
        if end == -1:
            end = min(len(self.data), off + 512)
        return self.data[off:end].decode("ascii", errors="replace")

    def parse_imports(self) -> dict[str, list[str]]:
        imports: dict[str, list[str]] = collections.defaultdict(list)
        if len(self.data_dirs) > 1 and self.data_dirs[1][0] != 0:
            desc_off = self.rva_to_offset(self.data_dirs[1][0])
            while desc_off is not None and desc_off + 20 <= len(self.data):
                orig_first_thunk, _, _, name_rva, first_thunk = struct.unpack_from(
                    "<IIIII", self.data, desc_off
                )
                if orig_first_thunk == 0 and name_rva == 0 and first_thunk == 0:
                    break
                dll_name = self.read_cstr(name_rva)
                thunk_rva = orig_first_thunk or first_thunk
                self._read_thunk_list(dll_name, thunk_rva, imports)
                desc_off += 20

        if len(self.data_dirs) > 13 and self.data_dirs[13][0] != 0:
            desc_off = self.rva_to_offset(self.data_dirs[13][0])
            while desc_off is not None and desc_off + 32 <= len(self.data):
                _, name_rva, _, _, int_rva, _, _, _ = struct.unpack_from(
                    "<IIIIIIII", self.data, desc_off
                )
                if name_rva == 0 and int_rva == 0:
                    break
                dll_name = self.read_cstr(name_rva)
                self._read_thunk_list(dll_name, int_rva, imports)
                desc_off += 32

        return {dll: sorted(set(syms)) for dll, syms in sorted(imports.items())}

    def _read_thunk_list(
        self, dll_name: str, thunk_rva: int, imports: dict[str, list[str]]
    ) -> None:
        thunk_off = self.rva_to_offset(thunk_rva)
        stride = 8 if self.is_pe32_plus else 4
        ord_flag = (1 << 63) if self.is_pe32_plus else (1 << 31)
        fmt = "<Q" if self.is_pe32_plus else "<I"
        while thunk_off is not None and thunk_off + stride <= len(self.data):
            val = struct.unpack_from(fmt, self.data, thunk_off)[0]
            if val == 0:
                break
            if val & ord_flag:
                imports[dll_name].append(f"#{val & 0xFFFF}")
            else:
                hint_off = self.rva_to_offset(int(val))
                if hint_off is not None and hint_off + 2 < len(self.data):
                    sym = self.read_cstr(int(val) + 2)
                    if sym:
                        imports[dll_name].append(sym)
            thunk_off += stride

    def parse_exports(self) -> list[str]:
        if not self.data_dirs or self.data_dirs[0][0] == 0:
            return []
        exp_off = self.rva_to_offset(self.data_dirs[0][0])
        if exp_off is None or exp_off + 40 > len(self.data):
            return []
        _, _, _, _, _, _, _, num_names, _, names_rva, _ = struct.unpack_from(
            "<IIIIIIIII II".replace(" ", ""), self.data, exp_off
        )
        names_off = self.rva_to_offset(names_rva)
        if names_off is None:
            return []
        out: list[str] = []
        for idx in range(min(num_names, 4096)):
            if names_off + idx * 4 + 4 > len(self.data):
                break
            sym_rva = struct.unpack_from("<I", self.data, names_off + idx * 4)[0]
            sym = self.read_cstr(sym_rva)
            if sym:
                out.append(sym)
        return sorted(set(out))


def _shannon_entropy(data: bytes) -> float:
    if not data:
        return 0.0
    counts = collections.Counter(data)
    total = len(data)
    ent = 0.0
    for count in counts.values():
        p = count / total
        ent -= p * math.log2(p)
    return round(ent, 3)


def is_audio_dll(dll_name: str) -> bool:
    low = dll_name.lower()
    return any(stem in low for stem in AUDIO_DLL_STEMS)


def extract_audio_strings(data: bytes) -> dict[str, list[str]]:
    found: set[str] = set()
    for match in ASCII_RUN_RE.finditer(data):
        text = match.group(0).decode("ascii", errors="ignore")
        for regex in AUDIO_STRING_RES:
            for hit in regex.findall(text):
                found.add(hit)
    for match in UTF16LE_RUN_RE.finditer(data):
        text = match.group(0).decode("utf-16le", errors="ignore")
        for regex in AUDIO_STRING_RES:
            for hit in regex.findall(text):
                found.add(hit)

    grouped: dict[str, list[str]] = {
        "al_calls": [],
        "alc_calls": [],
        "al_extensions": [],
        "eax_and_dsound": [],
        "snd_cvars": [],
        "dll_strings": [],
    }
    for s in sorted(found):
        if s.startswith("alc") and len(s) > 3 and s[3].isupper():
            grouped["alc_calls"].append(s)
        elif s.startswith("al") and len(s) > 2 and s[2].isupper():
            grouped["al_calls"].append(s)
        elif s.startswith(("AL_", "ALC_")):
            grouped["al_extensions"].append(s)
        elif s.startswith("snd_"):
            grouped["snd_cvars"].append(s)
        elif any(tok in s.lower() for tok in ("openal32", "wrap_oal", "soft_oal", "eax.dll", "generic ")):
            grouped["dll_strings"].append(s)
        else:
            grouped["eax_and_dsound"].append(s)
    return grouped


def find_audio_guids(pe: PeImage) -> list[dict[str, str]]:
    hits: list[dict[str, str]] = []
    for name, needle in sorted(KNOWN_AUDIO_GUIDS.items()):
        start = 0
        while True:
            pos = pe.data.find(needle, start)
            if pos == -1:
                break
            hits.append({"guid": name, "fileOffset": f"0x{pos:x}"})
            start = pos + 16
    return hits


def cmd_preflight(pe: PeImage) -> dict:
    imports = pe.parse_imports()
    audio_dlls = [dll for dll in imports if is_audio_dll(dll)]
    return {
        "file": str(pe.path),
        "format": "PE32+" if pe.is_pe32_plus else "PE32",
        "arch": pe.arch_name,
        "imageBase": f"0x{pe.image_base:x}",
        "sha256": pe.sha256,
        "sections": [
            {
                "name": s.name,
                "va": f"0x{s.virtual_address:x}",
                "vsize": s.virtual_size,
                "rawSize": s.raw_size,
                "entropy": s.entropy,
            }
            for s in pe.sections
        ],
        "importedDllCount": len(imports),
        "audioDlls": audio_dlls,
        "exportCount": len(pe.parse_exports()),
    }


def cmd_scan_audio(pe: PeImage) -> dict:
    imports = pe.parse_imports()
    audio_imports = {dll: syms for dll, syms in imports.items() if is_audio_dll(dll)}
    return {
        "file": str(pe.path),
        "arch": pe.arch_name,
        "audioImports": audio_imports,
        "strings": extract_audio_strings(pe.data),
        "guids": find_audio_guids(pe),
    }


def cmd_decode_slot(interface: str, raw_offset: str, arch: str) -> dict:
    if interface not in AUDIO_VTABLES:
        raise ValueError(
            f"unknown interface '{interface}' (available: {', '.join(sorted(AUDIO_VTABLES))})"
        )
    offset = int(raw_offset, 0)
    ptr_size = 8 if arch == "x64" else 4
    if offset < 0 or offset % ptr_size != 0:
        raise ValueError(f"offset 0x{offset:x} is not aligned to {ptr_size}-byte {arch} slots")
    slot = offset // ptr_size
    methods = AUDIO_VTABLES[interface]
    method = methods[slot] if slot < len(methods) else "<out-of-range>"
    return {
        "interface": interface,
        "arch": arch,
        "offset": f"0x{offset:x}",
        "slot": slot,
        "method": method,
    }


def find_llvm_objdump() -> str:
    env_tool = os.environ.get("LLVM_OBJDUMP")
    if env_tool and pathlib.Path(env_tool).is_file():
        return env_tool
    for candidate in (
        pathlib.Path.home() / "llvm-mingw" / "bin" / "llvm-objdump",
        pathlib.Path("/opt/homebrew/opt/llvm/bin/llvm-objdump"),
    ):
        if candidate.is_file():
            return str(candidate)
    found = shutil.which("llvm-objdump")
    if found:
        return found
    raise RuntimeError("llvm-objdump not found (set LLVM_OBJDUMP or install llvm)")


def cmd_disasm(pe: PeImage, raw_va: str, size: int) -> dict:
    va = int(raw_va, 0)
    tool = find_llvm_objdump()
    proc = subprocess.run(
        [
            tool,
            "-d",
            "--no-show-raw-insn",
            f"--start-address=0x{va:x}",
            f"--stop-address=0x{va + size:x}",
            str(pe.path),
        ],
        text=True,
        capture_output=True,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(proc.stderr.strip() or f"llvm-objdump failed ({proc.returncode})")
    return {
        "file": str(pe.path),
        "startVa": f"0x{va:x}",
        "size": size,
        "disassembly": proc.stdout.splitlines(),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_pre = sub.add_parser("preflight", help="Inspect PE format, sections, and audio DLL imports")
    p_pre.add_argument("pe", type=pathlib.Path)
    p_pre.add_argument("--json", action="store_true")

    p_scan = sub.add_parser("scan-audio", help="Extract audio imports, strings, and COM/EAX GUIDs")
    p_scan.add_argument("pe", type=pathlib.Path)
    p_scan.add_argument("--json", action="store_true")

    p_slot = sub.add_parser("decode-slot", help="Resolve COM vtable byte offset to method name")
    p_slot.add_argument("--interface", required=True)
    p_slot.add_argument("--offset", required=True)
    p_slot.add_argument("--arch", choices=("x86", "x64"), default="x86")
    p_slot.add_argument("--json", action="store_true")

    p_dis = sub.add_parser("disasm", help="Bounded disassembly via llvm-objdump")
    p_dis.add_argument("pe", type=pathlib.Path)
    p_dis.add_argument("--va", required=True)
    p_dis.add_argument("--size", type=int, default=128)
    p_dis.add_argument("--json", action="store_true")

    args = parser.parse_args(argv)
    if args.cmd == "preflight":
        res = cmd_preflight(PeImage(args.pe))
    elif args.cmd == "scan-audio":
        res = cmd_scan_audio(PeImage(args.pe))
    elif args.cmd == "decode-slot":
        res = cmd_decode_slot(args.interface, args.offset, args.arch)
    else:
        res = cmd_disasm(PeImage(args.pe), args.va, args.size)

    if args.json:
        print(json.dumps(res, indent=2))
    else:
        print(json.dumps(res, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
