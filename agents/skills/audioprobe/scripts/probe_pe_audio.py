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


OPENAL_AL_ENUMS: dict[int, str] = {
    0x0202: "AL_SOURCE_RELATIVE",
    0x1001: "AL_CONE_INNER_ANGLE",
    0x1002: "AL_CONE_OUTER_ANGLE",
    0x1003: "AL_PITCH",
    0x1004: "AL_POSITION",
    0x1005: "AL_DIRECTION",
    0x1006: "AL_VELOCITY",
    0x1007: "AL_LOOPING",
    0x1009: "AL_BUFFER",
    0x100A: "AL_GAIN",
    0x100D: "AL_MIN_GAIN",
    0x100E: "AL_MAX_GAIN",
    0x100F: "AL_ORIENTATION",
    0x1010: "AL_SOURCE_STATE",
    0x1011: "AL_INITIAL",
    0x1012: "AL_PLAYING",
    0x1013: "AL_PAUSED",
    0x1014: "AL_STOPPED",
    0x1015: "AL_BUFFERS_QUEUED",
    0x1016: "AL_BUFFERS_PROCESSED",
    0x1020: "AL_REFERENCE_DISTANCE",
    0x1021: "AL_ROLLOFF_FACTOR",
    0x1022: "AL_CONE_OUTER_GAIN",
    0x1023: "AL_MAX_DISTANCE",
    0x1024: "AL_SEC_OFFSET",
    0x1025: "AL_SAMPLE_OFFSET",
    0x1026: "AL_BYTE_OFFSET",
    0x1027: "AL_SOURCE_TYPE",
    0x1028: "AL_STATIC",
    0x1029: "AL_STREAMING",
    0x1030: "AL_UNDETERMINED",
    0x1100: "AL_FORMAT_MONO8",
    0x1101: "AL_FORMAT_MONO16",
    0x1102: "AL_FORMAT_STEREO8",
    0x1103: "AL_FORMAT_STEREO16",
    0x10010: "AL_FORMAT_MONO_FLOAT32",
    0x10011: "AL_FORMAT_STEREO_FLOAT32",
    0x1204: "AL_FORMAT_QUAD8",
    0x1205: "AL_FORMAT_QUAD16",
    0x1206: "AL_FORMAT_QUAD32",
    0x1207: "AL_FORMAT_REAR8",
    0x1208: "AL_FORMAT_REAR16",
    0x1209: "AL_FORMAT_REAR32",
    0x120A: "AL_FORMAT_51CHN8",
    0x120B: "AL_FORMAT_51CHN16",
    0x120C: "AL_FORMAT_51CHN32",
    0x120D: "AL_FORMAT_61CHN8",
    0x120E: "AL_FORMAT_61CHN16",
    0x120F: "AL_FORMAT_61CHN32",
    0x1210: "AL_FORMAT_71CHN8",
    0x1211: "AL_FORMAT_71CHN16",
    0x1212: "AL_FORMAT_71CHN32",
    0x2001: "AL_FREQUENCY",
    0x2002: "AL_BITS",
    0x2003: "AL_CHANNELS",
    0x2004: "AL_SIZE",
    0xA001: "AL_INVALID_NAME",
    0xA002: "AL_INVALID_ENUM",
    0xA003: "AL_INVALID_VALUE",
    0xA004: "AL_INVALID_OPERATION",
    0xA005: "AL_OUT_OF_MEMORY",
    0xB001: "AL_VENDOR",
    0xB002: "AL_VERSION",
    0xB003: "AL_RENDERER",
    0xB004: "AL_EXTENSIONS",
    0xC000: "AL_DOPPLER_FACTOR",
    0xC001: "AL_DOPPLER_VELOCITY",
    0xC003: "AL_SPEED_OF_SOUND",
    0xD000: "AL_DISTANCE_MODEL",
    0xD001: "AL_INVERSE_DISTANCE",
    0xD002: "AL_INVERSE_DISTANCE_CLAMPED",
    0xD003: "AL_LINEAR_DISTANCE",
    0xD004: "AL_LINEAR_DISTANCE_CLAMPED",
    0xD005: "AL_EXPONENT_DISTANCE",
    0xD006: "AL_EXPONENT_DISTANCE_CLAMPED",
}

OPENAL_ALC_ENUMS: dict[int, str] = {
    0x0310: "ALC_CAPTURE_DEVICE_SPECIFIER",
    0x0311: "ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER",
    0x0312: "ALC_CAPTURE_SAMPLES",
    0x0313: "ALC_CONNECTED",
    0x1000: "ALC_MAJOR_VERSION",
    0x1001: "ALC_MINOR_VERSION",
    0x1002: "ALC_ATTRIBUTES_SIZE",
    0x1003: "ALC_ALL_ATTRIBUTES",
    0x1004: "ALC_DEFAULT_DEVICE_SPECIFIER",
    0x1005: "ALC_DEVICE_SPECIFIER",
    0x1006: "ALC_EXTENSIONS",
    0x1012: "ALC_DEFAULT_ALL_DEVICES_SPECIFIER",
    0x1013: "ALC_ALL_DEVICES_SPECIFIER",
    0x20001: "ALC_EFX_MAJOR_VERSION",
    0x20002: "ALC_EFX_MINOR_VERSION",
    0x20003: "ALC_MAX_AUXILIARY_SENDS",
}

OPENAL_EFX_ENUMS: dict[int, str] = {
    0x20004: "AL_METERS_PER_UNIT",
    0x20005: "AL_DIRECT_FILTER",
    0x20006: "AL_AUXILIARY_SEND_FILTER",
    0x20007: "AL_AIR_ABSORPTION_FACTOR",
    0x20008: "AL_ROOM_ROLLOFF_FACTOR",
    0x20009: "AL_CONE_OUTER_GAINHF",
    0x2000A: "AL_DIRECT_FILTER_GAINHF_AUTO",
    0x2000B: "AL_AUXILIARY_SEND_FILTER_GAIN_AUTO",
    0x2000C: "AL_AUXILIARY_SEND_FILTER_GAINHF_AUTO",
    0x8000: "AL_EFFECT_EAXREVERB",
    0x8001: "AL_EFFECT_TYPE / AL_FILTER_TYPE",
    0x0001: "AL_EFFECT_REVERB / AL_FILTER_LOWPASS / AL_EFFECTSLOT_EFFECT",
    0x0002: "AL_FILTER_HIGHPASS / AL_EFFECTSLOT_GAIN",
    0x0003: "AL_FILTER_BANDPASS / AL_EFFECTSLOT_AUXILIARY_SEND_AUTO",
}

EAX20_LISTENER_PROPS: dict[int, str] = {
    0: "DSPROPERTY_EAXLISTENER_NONE",
    1: "DSPROPERTY_EAXLISTENER_ALLPARAMETERS",
    2: "DSPROPERTY_EAXLISTENER_ROOM",
    3: "DSPROPERTY_EAXLISTENER_ROOMHF",
    4: "DSPROPERTY_EAXLISTENER_ROOMROLLOFFFACTOR",
    5: "DSPROPERTY_EAXLISTENER_DECAYTIME",
    6: "DSPROPERTY_EAXLISTENER_DECAYHFRATIO",
    7: "DSPROPERTY_EAXLISTENER_REFLECTIONS",
    8: "DSPROPERTY_EAXLISTENER_REFLECTIONSDELAY",
    9: "DSPROPERTY_EAXLISTENER_REVERB",
    10: "DSPROPERTY_EAXLISTENER_REVERBDELAY",
    11: "DSPROPERTY_EAXLISTENER_ENVIRONMENT",
    12: "DSPROPERTY_EAXLISTENER_ENVIRONMENTSIZE",
    13: "DSPROPERTY_EAXLISTENER_ENVIRONMENTDIFFUSION",
    14: "DSPROPERTY_EAXLISTENER_AIRABSORPTIONHF",
    15: "DSPROPERTY_EAXLISTENER_FLAGS",
}

EAX20_BUFFER_PROPS: dict[int, str] = {
    0: "DSPROPERTY_EAXBUFFER_NONE",
    1: "DSPROPERTY_EAXBUFFER_ALLPARAMETERS",
    2: "DSPROPERTY_EAXBUFFER_DIRECT",
    3: "DSPROPERTY_EAXBUFFER_DIRECTHF",
    4: "DSPROPERTY_EAXBUFFER_ROOM",
    5: "DSPROPERTY_EAXBUFFER_ROOMHF",
    6: "DSPROPERTY_EAXBUFFER_ROOMROLLOFFFACTOR",
    7: "DSPROPERTY_EAXBUFFER_OBSTRUCTION",
    8: "DSPROPERTY_EAXBUFFER_OBSTRUCTIONLFRATIO",
    9: "DSPROPERTY_EAXBUFFER_OCCLUSION",
    10: "DSPROPERTY_EAXBUFFER_OCCLUSIONLFRATIO",
    11: "DSPROPERTY_EAXBUFFER_OCCLUSIONROOMRATIO",
    12: "DSPROPERTY_EAXBUFFER_OUTSIDEVOLUMEHF",
    13: "DSPROPERTY_EAXBUFFER_AIRABSORPTIONFACTOR",
    14: "DSPROPERTY_EAXBUFFER_FLAGS",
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

    def offset_to_va(self, file_off: int) -> int | None:
        for sec in self.sections:
            if sec.raw_offset <= file_off < sec.raw_offset + sec.raw_size:
                return self.image_base + sec.virtual_address + (file_off - sec.raw_offset)
        return None

    def va_to_offset(self, va: int) -> int | None:
        rva = va - self.image_base
        if rva < 0:
            return None
        return self.rva_to_offset(rva)

    def read_ascii_at_va(self, va: int) -> str | None:
        off = self.va_to_offset(va)
        if off is None or off >= len(self.data):
            return None
        end = self.data.find(b"\x00", off, min(len(self.data), off + 128))
        if end <= off + 2:
            return None
        raw = self.data[off:end]
        if all(32 <= b < 127 for b in raw):
            return raw.decode("ascii")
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

    def parse_iat_slots(self) -> dict[int, tuple[str, str]]:
        """Map exact PE IAT slot VA -> (dll_name, symbol_name)."""
        slots: dict[int, tuple[str, str]] = {}
        if len(self.data_dirs) <= 1 or self.data_dirs[1][0] == 0:
            return slots
        desc_off = self.rva_to_offset(self.data_dirs[1][0])
        stride = 8 if self.is_pe32_plus else 4
        ord_flag = (1 << 63) if self.is_pe32_plus else (1 << 31)
        fmt = "<Q" if self.is_pe32_plus else "<I"
        while desc_off is not None and desc_off + 20 <= len(self.data):
            orig_first_thunk, _, _, name_rva, first_thunk = struct.unpack_from(
                "<IIIII", self.data, desc_off
            )
            if orig_first_thunk == 0 and name_rva == 0 and first_thunk == 0:
                break
            dll_name = self.read_cstr(name_rva)
            lookup_rva = orig_first_thunk or first_thunk
            thunk_off = self.rva_to_offset(lookup_rva)
            idx = 0
            while thunk_off is not None and thunk_off + stride <= len(self.data):
                val = struct.unpack_from(fmt, self.data, thunk_off)[0]
                if val == 0:
                    break
                if val & ord_flag:
                    sym = f"#{val & 0xFFFF}"
                else:
                    sym = self.read_cstr(int(val) + 2)
                if sym and first_thunk != 0:
                    slot_va = self.image_base + first_thunk + idx * stride
                    slots[slot_va] = (dll_name, sym)
                thunk_off += stride
                idx += 1
            desc_off += 20
        return slots

    def parse_exports(self) -> list[str]:
        if not self.data_dirs or self.data_dirs[0][0] == 0:
            return []
        # IMAGE_EXPORT_DIRECTORY has two WORD version fields in both PE32 and PE32+.
        directory = struct.Struct("<IIHHIIIIIII")
        exp_rva, exp_size = self.data_dirs[0]
        exp_off = self.rva_to_offset(exp_rva)
        if exp_size < directory.size or exp_off is None or exp_off + directory.size > len(self.data):
            return []
        _, _, _, _, _, _, _, num_names, _, names_rva, _ = directory.unpack_from(self.data, exp_off)
        names_off = self.rva_to_offset(names_rva)
        if names_off is None:
            return []
        out: list[str] = []
        for idx in range(min(num_names, 4096, (len(self.data) - names_off) // 4)):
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
        pathlib.Path.home() / "opt" / "llvm-mingw" / "bin" / "llvm-objdump",
        pathlib.Path.home() / "llvm-mingw" / "bin" / "llvm-objdump",
        pathlib.Path("/opt/homebrew/opt/llvm/bin/llvm-objdump"),
    ):
        if candidate.is_file():
            return str(candidate)
    found = shutil.which("llvm-objdump")
    if found:
        return found
    raise RuntimeError("llvm-objdump not found (set LLVM_OBJDUMP or install llvm)")


def default_openal_def_path() -> pathlib.Path | None:
    candidate = pathlib.Path(__file__).resolve().parents[4] / "src" / "openal" / "openal32.def"
    return candidate if candidate.is_file() else None


def parse_def_exports(def_path: pathlib.Path) -> set[str]:
    exports: set[str] = set()
    for line in def_path.read_text(encoding="utf-8").splitlines():
        stripped = line.split(";", 1)[0].strip()
        if not stripped or stripped.startswith(("LIBRARY", "EXPORTS")):
            continue
        sym = stripped.split()[0].strip('"')
        if sym:
            exports.add(sym)
    return exports


def lookup_enum_names(val: int, domain: str = "all") -> dict:
    matches: list[dict[str, str]] = []
    if domain in ("al", "all") and val in OPENAL_AL_ENUMS:
        matches.append({"domain": "al", "name": OPENAL_AL_ENUMS[val]})
    if domain in ("alc", "all") and val in OPENAL_ALC_ENUMS:
        matches.append({"domain": "alc", "name": OPENAL_ALC_ENUMS[val]})
    if domain in ("efx", "all") and val in OPENAL_EFX_ENUMS:
        matches.append({"domain": "efx", "name": OPENAL_EFX_ENUMS[val]})

    deferred = (val & 0x80000000) != 0
    base = val & ~0x80000000
    if domain in ("eax-listener", "all") and base in EAX20_LISTENER_PROPS:
        matches.append(
            {
                "domain": "eax-listener",
                "name": EAX20_LISTENER_PROPS[base] + (" | EAX_DEFERRED" if deferred else ""),
            }
        )
    if domain in ("eax-buffer", "all") and base in EAX20_BUFFER_PROPS:
        matches.append(
            {
                "domain": "eax-buffer",
                "name": EAX20_BUFFER_PROPS[base] + (" | EAX_DEFERRED" if deferred else ""),
            }
        )
    return {
        "value": f"0x{val:x}",
        "deferred": deferred,
        "matches": matches,
    }


def cmd_decode_enum(raw_value: str, domain: str) -> dict:
    val = int(raw_value, 0) & 0xFFFFFFFF
    return lookup_enum_names(val, domain)


HEX_IMM_RE = re.compile(r"0x([0-9a-fA-F]+)")
PUSH_IMM_RE = re.compile(r"\bpush[lq]?\s+\$0x([0-9a-fA-F]+)")
COM_OFFSET_RE = re.compile(r"0x([0-9a-fA-F]+)\(%[a-z0-9]+\)")


def build_guid_va_map(pe: PeImage) -> dict[int, str]:
    guid_map: dict[int, str] = {}
    for g in find_audio_guids(pe):
        off = int(g["fileOffset"], 0)
        va = pe.offset_to_va(off)
        if va is not None:
            guid_map[va] = g["guid"]
    return guid_map


def run_llvm_objdump(pe: PeImage, start: int | None = None, stop: int | None = None) -> list[str]:
    tool = find_llvm_objdump()
    cmd = [tool, "-d", "--no-show-raw-insn"]
    if start is not None and stop is not None:
        cmd.extend([f"--start-address=0x{start:x}", f"--stop-address=0x{stop:x}"])
    cmd.append(str(pe.path))
    proc = subprocess.run(cmd, text=True, capture_output=True, check=False)
    if proc.returncode != 0:
        raise RuntimeError(proc.stderr.strip() or f"llvm-objdump failed ({proc.returncode})")
    return proc.stdout.splitlines()


def annotate_disasm_lines(
    pe: PeImage, lines: list[str], iface: str | None = None
) -> list[str]:
    iat_slots = pe.parse_iat_slots()
    guid_vas = build_guid_va_map(pe)
    out: list[str] = []
    ptr_size = 8 if pe.is_pe32_plus else 4

    for line in lines:
        notes: list[str] = []
        for m in HEX_IMM_RE.finditer(line):
            v = int(m.group(1), 16)
            if v in iat_slots:
                dll, sym = iat_slots[v]
                notes.append(f"IAT: {dll}!{sym}")
            elif v in guid_vas:
                notes.append(f"GUID: {guid_vas[v]}")
            elif v >= pe.image_base and v < pe.image_base + 0x2000000:
                s = pe.read_ascii_at_va(v)
                if s:
                    notes.append(f"STR: {s!r}")

        for m in PUSH_IMM_RE.finditer(line):
            v = int(m.group(1), 16)
            if v >= 0x200:
                dec = lookup_enum_names(v, "all")
                for hit in dec["matches"]:
                    if hit["domain"] in ("al", "alc", "efx"):
                        notes.append(f"ENUM: {hit['name']}")

        if iface and iface in AUDIO_VTABLES and ("call" in line or "jmp" in line):
            m_off = COM_OFFSET_RE.search(line)
            if m_off:
                off = int(m_off.group(1), 16)
                if off % ptr_size == 0:
                    slot = off // ptr_size
                    methods = AUDIO_VTABLES[iface]
                    if slot < len(methods):
                        notes.append(f"COM? slot {slot} (+0x{off:x}): {iface}::{methods[slot]}")

        if notes:
            dedup = list(dict.fromkeys(notes))
            out.append(f"{line}    ;; {'; '.join(dedup)}")
        else:
            out.append(line)
    return out


def cmd_xref(pe: PeImage, needle: str, regex: bool, ignore_case: bool, is_guid: bool) -> dict:
    targets: dict[int, str] = {}
    if is_guid:
        needle_bytes = KNOWN_AUDIO_GUIDS.get(needle)
        if needle_bytes is None:
            raise ValueError(f"unknown GUID name '{needle}'")
        pos = 0
        while True:
            idx = pe.data.find(needle_bytes, pos)
            if idx == -1:
                break
            va = pe.offset_to_va(idx)
            if va is not None:
                targets[va] = needle
            pos = idx + 16
    else:
        flags = re.IGNORECASE if ignore_case else 0
        pat = re.compile(needle if regex else re.escape(needle), flags)
        for m in ASCII_RUN_RE.finditer(pe.data):
            txt = m.group(0).decode("ascii", errors="ignore")
            if pat.search(txt):
                va = pe.offset_to_va(m.start())
                if va is not None:
                    targets[va] = txt

    xrefs: list[dict] = []
    if targets:
        dis_lines = run_llvm_objdump(pe)
        for line in dis_lines:
            m_addr = re.match(r"^\s*([0-9a-fA-F]+):\s*(.*)$", line)
            if not m_addr:
                continue
            seen_vas: set[int] = set()
            for m_hex in HEX_IMM_RE.finditer(m_addr.group(2)):
                va = int(m_hex.group(1), 16)
                if va in targets and va not in seen_vas:
                    seen_vas.add(va)
                    xrefs.append(
                        {
                            "insnVa": f"0x{int(m_addr.group(1), 16):x}",
                            "targetVa": f"0x{va:x}",
                            "targetLabel": targets[va],
                            "instruction": m_addr.group(2).strip(),
                        }
                    )

    return {
        "file": str(pe.path),
        "query": needle,
        "targetVas": {f"0x{k:x}": v for k, v in sorted(targets.items())},
        "xrefs": xrefs,
    }


def cmd_audit_openal(pe: PeImage, def_path: pathlib.Path | None, skip_disasm: bool) -> dict:
    resolved_def = def_path if def_path is not None else default_openal_def_path()
    dxca_exports = parse_def_exports(resolved_def) if resolved_def else set()

    imports = pe.parse_imports()
    oal_imports: list[str] = []
    for dll, syms in imports.items():
        stem = dll.lower().removesuffix(".dll")
        if stem in ("openal32", "wrap_oal", "soft_oal"):
            oal_imports.extend(syms)
    oal_imports = sorted(set(oal_imports))

    supported = [s for s in oal_imports if s in dxca_exports] if dxca_exports else oal_imports
    missing = [s for s in oal_imports if dxca_exports and s not in dxca_exports]

    iat_slots = pe.parse_iat_slots()
    oal_slot_vas = {
        va: sym
        for va, (dll, sym) in iat_slots.items()
        if dll.lower().removesuffix(".dll") in ("openal32", "wrap_oal", "soft_oal")
    }

    call_sites: dict[str, list[str]] = {sym: [] for sym in oal_imports}
    observed_enums: dict[str, list[str]] = {}
    if not skip_disasm and oal_slot_vas:
        lines = run_llvm_objdump(pe)
        for line in lines:
            m_addr = re.match(r"^\s*([0-9a-fA-F]+):\s*(.*)$", line)
            if not m_addr:
                continue
            insn_va = f"0x{int(m_addr.group(1), 16):x}"
            body = m_addr.group(2)
            for m_hex in HEX_IMM_RE.finditer(body):
                va = int(m_hex.group(1), 16)
                if va in oal_slot_vas:
                    sym = oal_slot_vas[va]
                    call_sites.setdefault(sym, []).append(insn_va)
            for m_push in PUSH_IMM_RE.finditer(body):
                v = int(m_push.group(1), 16)
                if v >= 0x200:
                    dec = lookup_enum_names(v, "all")
                    for hit in dec["matches"]:
                        if hit["domain"] in ("al", "alc", "efx"):
                            observed_enums.setdefault(hit["name"], []).append(insn_va)

    strings = extract_audio_strings(pe.data)
    return {
        "file": str(pe.path),
        "arch": pe.arch_name,
        "defPath": str(resolved_def) if resolved_def else None,
        "openalImportCount": len(oal_imports),
        "supportedImports": supported,
        "missingImports": missing,
        "probedExtensions": strings["al_extensions"],
        "eaxAndEfxStrings": strings["eax_and_dsound"],
        "guids": find_audio_guids(pe),
        "callSites": {k: v for k, v in sorted(call_sites.items()) if v},
        "observedEnums": {k: v for k, v in sorted(observed_enums.items())},
    }


def cmd_disasm(
    pe: PeImage,
    raw_va: str | None,
    size: int,
    raw_start: str | None = None,
    raw_stop: str | None = None,
    iface: str | None = None,
) -> dict:
    if raw_start is not None and raw_stop is not None:
        start = int(raw_start, 0)
        stop = int(raw_stop, 0)
    elif raw_va is not None:
        start = int(raw_va, 0)
        stop = start + size
    else:
        raise ValueError("either --va or (--start and --stop) is required")
    lines = run_llvm_objdump(pe, start, stop)
    return {
        "file": str(pe.path),
        "startVa": f"0x{start:x}",
        "stopVa": f"0x{stop:x}",
        "disassembly": annotate_disasm_lines(pe, lines, iface=iface),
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

    p_audit = sub.add_parser(
        "audit-openal", help="Diff OpenAL imports against dxca openal32.def and map call sites"
    )
    p_audit.add_argument("pe", type=pathlib.Path)
    p_audit.add_argument("--def-path", type=pathlib.Path)
    p_audit.add_argument("--skip-disasm", action="store_true")
    p_audit.add_argument("--json", action="store_true")

    p_xref = sub.add_parser("xref", help="Locate .text instructions referencing strings or GUIDs")
    p_xref.add_argument("pe", type=pathlib.Path)
    p_xref.add_argument("needle")
    p_xref.add_argument("--regex", action="store_true")
    p_xref.add_argument("-i", "--ignore-case", action="store_true")
    p_xref.add_argument("--guid", action="store_true")
    p_xref.add_argument("--json", action="store_true")

    p_enum = sub.add_parser("decode-enum", help="Decode OpenAL / ALC / EFX / EAX hex constants")
    p_enum.add_argument("value")
    p_enum.add_argument(
        "--domain",
        choices=("all", "al", "alc", "efx", "eax-listener", "eax-buffer"),
        default="all",
    )
    p_enum.add_argument("--json", action="store_true")

    p_slot = sub.add_parser("decode-slot", help="Resolve COM vtable byte offset to method name")
    p_slot.add_argument("--interface", required=True)
    p_slot.add_argument("--offset", required=True)
    p_slot.add_argument("--arch", choices=("x86", "x64"), default="x86")
    p_slot.add_argument("--json", action="store_true")

    p_dis = sub.add_parser("disasm", help="Bounded disassembly with IAT/enum/GUID annotations")
    p_dis.add_argument("pe", type=pathlib.Path)
    p_dis.add_argument("--va")
    p_dis.add_argument("--size", type=int, default=128)
    p_dis.add_argument("--start")
    p_dis.add_argument("--stop")
    p_dis.add_argument("--iface")
    p_dis.add_argument("--json", action="store_true")

    args = parser.parse_args(argv)
    if args.cmd == "preflight":
        res = cmd_preflight(PeImage(args.pe))
    elif args.cmd == "scan-audio":
        res = cmd_scan_audio(PeImage(args.pe))
    elif args.cmd == "audit-openal":
        res = cmd_audit_openal(PeImage(args.pe), args.def_path, args.skip_disasm)
    elif args.cmd == "xref":
        res = cmd_xref(PeImage(args.pe), args.needle, args.regex, args.ignore_case, args.guid)
    elif args.cmd == "decode-enum":
        res = cmd_decode_enum(args.value, args.domain)
    elif args.cmd == "decode-slot":
        res = cmd_decode_slot(args.interface, args.offset, args.arch)
    else:
        res = cmd_disasm(PeImage(args.pe), args.va, args.size, args.start, args.stop, args.iface)

    print(json.dumps(res, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
