# Fast Tier-1 Binary Probing (`probe_pe_audio.py`)

Run Tier 1 before launching Ghidra / `rea` whenever you need answers about a PE32 (`i386`) or PE32+ (`x64`) Windows audio binary in seconds. Run all Python commands from the repository root via `scripts/run_python.sh`.

## 1. Preflight the binary

Record architecture, `imageBase`, section entropy (packed warning at `>= 7.2`), SHA-256, and imported audio DLLs (`OpenAL32.dll`, `wrap_oal.dll`, `dsound.dll`, `winmm.dll`, `mmdevapi.dll`, `xaudio2_*.dll`):

```sh
bash scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py \
  preflight /path/to/xrSound.dll --json
```

If an `.exe` has no audio imports, check sibling DLLs (e.g. `xrSound.dll`, `mss32.dll`, `fmodex.dll`).

## 2. Full OpenAL support diff (`audit-openal`)

Compare all `OpenAL32` / `wrap_oal` / `soft_oal` IAT imports in the binary directly against `dxca`'s `src/openal/openal32.def`, list every IAT call-site VA in `.text`, and collect nearby pushed OpenAL/ALC/EFX enum constants:

```sh
bash scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py \
  audit-openal /path/to/xrSound.dll --json
```

Use `--skip-disasm` for pure IAT/string/GUID diffing without running `llvm-objdump`.

## 3. Jump from strings, extensions, or GUIDs to `.text` xrefs

Locate exact VAs of strings (`ALC_EXT_EFX`, `EAX2.0`, `Generic Hardware`) or COM/EAX GUIDs (`DSPROPSETID_EAX20_Listener`, `IID_IDirectSound8`, `IID_IKsPropertySet`) and every instruction referencing them:

```sh
bash scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py \
  xref /path/to/xrSound.dll 'ALC_EXT_EFX' --json

bash scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py \
  xref /path/to/xrSound.dll DSPROPSETID_EAX20_Listener --guid --json
```

## 4. Disassemble with inline IAT, enum, GUID, and string annotations

Inspect any suspicious range using either `--start`/`--stop` or `--va`/`--size`:

```sh
bash scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py \
  disasm /path/to/xrSound.dll --start 0x10008de7 --stop 0x10008e45
```

Inline annotations decode:
- `;; IAT: OpenAL32.dll!alSourceQueueBuffers`
- `;; ENUM: AL_BUFFERS_PROCESSED` / `ALC_DEVICE_SPECIFIER` / `AL_EFFECT_EAXREVERB`
- `;; GUID: DSPROPSETID_EAX20_Listener`
- `;; STR: "ALC_EXT_EFX"`
- Optional `;; COM? slot N (+0x...): IDirectSoundBuffer8::Lock` when `--iface IDirectSoundBuffer8` is supplied.

## 5. Standalone constant & slot decoders

```sh
bash scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py \
  decode-enum 0x1016 --domain al --json

bash scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py \
  decode-enum 0x80000002 --domain eax-listener --json

bash scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py \
  decode-slot --interface IDirectSoundBuffer8 --offset 0x2c --arch x86 --json
```

When full multi-branch C pseudocode is needed beyond bounded disassembly, escalate to Tier 2 (`rea` + Ghidra) per [REA rules](../../../rules/debug_rea.rules.md).
