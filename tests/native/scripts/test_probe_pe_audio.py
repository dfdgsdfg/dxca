#!/usr/bin/env python3
"""Unit tests for agents/skills/audioprobe/scripts/probe_pe_audio.py."""

from __future__ import annotations

import json
import pathlib
import struct
import subprocess
import sys
import tempfile

REPO_ROOT = pathlib.Path(__file__).resolve().parents[3]
PROBE_SCRIPT = (
    REPO_ROOT / "agents" / "skills" / "audioprobe" / "scripts" / "probe_pe_audio.py"
)


def build_synthetic_pe32(path: pathlib.Path, extra_oal_symbol: str | None = None) -> None:
    """Build a minimal valid PE32 image with OpenAL32/dsound imports, strings, and GUIDs."""
    dos_header = bytearray(0x80)
    dos_header[0:2] = b"MZ"
    struct.pack_into("<I", dos_header, 0x3C, 0x80)

    # .rdata section starts at file offset 0x200, RVA 0x1000.
    rdata = bytearray(0x600)
    rdata_rva = 0x1000

    def put_bytes(rel_off: int, payload: bytes) -> int:
        rdata[rel_off : rel_off + len(payload)] = payload
        return rdata_rva + rel_off

    oal_name_rva = put_bytes(0x100, b"OpenAL32.dll\x00")
    ds_name_rva = put_bytes(0x120, b"dsound.dll\x00")

    hn_alc_open = put_bytes(0x140, b"\x00\x00alcOpenDevice\x00")
    hn_al_queue = put_bytes(0x160, b"\x00\x00alSourceQueueBuffers\x00")
    hn_ds_create8 = put_bytes(0x190, b"\x00\x00DirectSoundCreate8\x00")

    # ILTs at 0x200 and 0x220.
    oal_entries = [hn_alc_open, hn_al_queue]
    if extra_oal_symbol:
        hn_extra = put_bytes(0x1B0, b"\x00\x00" + extra_oal_symbol.encode("ascii") + b"\x00")
        oal_entries.append(hn_extra)
    oal_entries.append(0)
    oal_ilt_rva = put_bytes(0x200, struct.pack("<" + "I" * len(oal_entries), *oal_entries))
    ds_ilt_rva = put_bytes(0x220, struct.pack("<II", hn_ds_create8, 0))

    # Import descriptors at offset 0 (3 entries * 20 bytes = 60 bytes).
    struct.pack_into("<IIIII", rdata, 0x00, oal_ilt_rva, 0, 0, oal_name_rva, oal_ilt_rva)
    struct.pack_into("<IIIII", rdata, 0x14, ds_ilt_rva, 0, 0, ds_name_rva, ds_ilt_rva)
    struct.pack_into("<IIIII", rdata, 0x28, 0, 0, 0, 0, 0)

    # Strings and IID_IKsPropertySet GUID bytes in .rdata.
    put_bytes(0x300, b"ALC_EXT_EFX\x00alGenEffects\x00Generic Software\x00snd_efx\x00")
    iid_iks = struct.pack("<IHH", 0x31EFAC30, 0x515C, 0x11D0) + bytes.fromhex(
        "A9AA00AA0061BE93"
    )
    put_bytes(0x380, iid_iks)

    # Three functions, two names. Keep the WORD version fields and ordinal
    # table distinct from the DWORD name count and name pointer table.
    put_bytes(0x440, struct.pack("<III", 0x1000, 0x1010, 0x1020))
    first_name = put_bytes(0x470, b"AudioInit\x00")
    last_name = put_bytes(0x480, b"AudioStop\x00")
    put_bytes(0x450, struct.pack("<II", first_name, last_name))
    put_bytes(0x460, struct.pack("<HH", 0, 2))
    put_bytes(0x490, b"synthetic.dll\x00")
    struct.pack_into("<IIHH", rdata, 0x400, 0, 0, 2, 7)
    struct.pack_into("<IIII", rdata, 0x40C, 0x1490, 1, 3, 2)
    struct.pack_into("<III", rdata, 0x41C, 0x1440, 0x1450, 0x1460)

    # PE signature + COFF header (20 bytes) + PE32 optional header (224 bytes) + 1 section (40 bytes).
    pe_hdr = bytearray(4 + 20 + 224 + 40)
    pe_hdr[0:4] = b"PE\x00\x00"
    struct.pack_into("<HHIIIHH", pe_hdr, 4, 0x014C, 1, 0, 0, 0, 224, 0x0102)
    opt_off = 24
    struct.pack_into("<H", pe_hdr, opt_off, 0x10B)
    struct.pack_into("<I", pe_hdr, opt_off + 28, 0x00400000)
    struct.pack_into("<I", pe_hdr, opt_off + 92, 16)
    struct.pack_into("<II", pe_hdr, opt_off + 96, 0x1400, 0xA0)
    # DataDirectory[1] = Import Table at RVA 0x1000, size 60.
    struct.pack_into("<II", pe_hdr, opt_off + 96 + 8, 0x1000, 60)

    sec_off = opt_off + 224
    struct.pack_into(
        "<8sIIII", pe_hdr, sec_off, b".rdata\x00\x00", len(rdata), 0x1000, len(rdata), 0x200
    )

    image = bytearray(0x200 + len(rdata))
    image[0 : len(dos_header)] = dos_header
    image[0x80 : 0x80 + len(pe_hdr)] = pe_hdr
    image[0x200:] = rdata
    path.write_bytes(bytes(image))


def run_probe(*args: str) -> dict:
    proc = subprocess.run(
        [sys.executable, str(PROBE_SCRIPT), *args],
        text=True,
        capture_output=True,
        check=True,
    )
    return json.loads(proc.stdout)


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="dxca-audioprobe-test-") as tmp:
        pe_path = pathlib.Path(tmp) / "synthetic_audio_app.exe"
        build_synthetic_pe32(pe_path)

        pre = run_probe("preflight", str(pe_path), "--json")
        assert pre["format"] == "PE32"
        assert pre["arch"] == "i386"
        assert pre["exportCount"] == 2
        assert pre["audioDlls"] == ["OpenAL32.dll", "dsound.dll"]

        scan = run_probe("scan-audio", str(pe_path), "--json")
        assert scan["audioImports"]["OpenAL32.dll"] == [
            "alSourceQueueBuffers",
            "alcOpenDevice",
        ]
        assert scan["audioImports"]["dsound.dll"] == ["DirectSoundCreate8"]
        assert "ALC_EXT_EFX" in scan["strings"]["al_extensions"]
        assert "alGenEffects" in scan["strings"]["al_calls"]
        assert "snd_efx" in scan["strings"]["snd_cvars"]
        assert any(g["guid"] == "IID_IKsPropertySet" for g in scan["guids"])

        sys.path.insert(0, str(PROBE_SCRIPT.parent))
        import probe_pe_audio  # noqa: E402

        pe = probe_pe_audio.PeImage(pe_path)
        assert pe.parse_exports() == ["AudioInit", "AudioStop"]
        # Place the export directory exactly at EOF, then truncate one byte.
        pe.data_dirs[0] = (0x1500, 40)
        pe.data = pe.data[:0x700] + pe.data[0x600:0x628]
        assert pe.parse_exports() == ["AudioInit", "AudioStop"]
        pe.data = pe.data[:-1]
        assert pe.parse_exports() == []

        # Verify PeImage.parse_iat_slots() exact VAs.
        iat_slots = probe_pe_audio.PeImage(pe_path).parse_iat_slots()
        assert iat_slots[0x00401200] == ("OpenAL32.dll", "alcOpenDevice")
        assert iat_slots[0x00401204] == ("OpenAL32.dll", "alSourceQueueBuffers")
        assert iat_slots[0x00401220] == ("dsound.dll", "DirectSoundCreate8")

        def_path = REPO_ROOT / "src" / "openal" / "openal32.def"
        audit_ok = run_probe("audit-openal", str(pe_path), "--def-path", str(def_path), "--skip-disasm", "--json")
        assert audit_ok["openalImportCount"] == 2
        assert audit_ok["supportedImports"] == ["alSourceQueueBuffers", "alcOpenDevice"]
        assert audit_ok["missingImports"] == []

        pe_missing = pathlib.Path(tmp) / "synthetic_missing.exe"
        build_synthetic_pe32(pe_missing, extra_oal_symbol="alUnsupportedFakeCall")
        audit_miss = run_probe(
            "audit-openal", str(pe_missing), "--def-path", str(def_path), "--skip-disasm", "--json"
        )
        assert audit_miss["missingImports"] == ["alUnsupportedFakeCall"]

    enum_al = run_probe("decode-enum", "0x1016", "--domain", "al", "--json")
    assert enum_al["matches"][0]["name"] == "AL_BUFFERS_PROCESSED"
    enum_alc = run_probe("decode-enum", "0x20003", "--domain", "alc", "--json")
    assert enum_alc["matches"][0]["name"] == "ALC_MAX_AUXILIARY_SENDS"
    enum_efx = run_probe("decode-enum", "0x8000", "--domain", "efx", "--json")
    assert enum_efx["matches"][0]["name"] == "AL_EFFECT_EAXREVERB"
    enum_eax = run_probe("decode-enum", "0x80000002", "--domain", "eax-listener", "--json")
    assert enum_eax["deferred"] is True
    assert "DSPROPERTY_EAXLISTENER_ROOM" in enum_eax["matches"][0]["name"]

    slot_x86 = run_probe(
        "decode-slot",
        "--interface",
        "IDirectSoundBuffer8",
        "--offset",
        "0x10",
        "--arch",
        "x86",
        "--json",
    )
    assert slot_x86["method"] == "GetCurrentPosition"

    slot_x64 = run_probe(
        "decode-slot",
        "--interface",
        "IDirectSoundBuffer8",
        "--offset",
        "0x58",
        "--arch",
        "x64",
        "--json",
    )
    assert slot_x64["method"] == "Lock"

    print("audioprobe unit spec ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
