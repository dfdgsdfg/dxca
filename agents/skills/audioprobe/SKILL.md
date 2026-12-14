---
name: audioprobe
description: Inspect target Windows PE games and audio DLLs using fast Python PE import/string/GUID/vtable probing or bounded llvm-objdump disassembly to determine required OpenAL, EFX, DirectSound, EAX, WASAPI, and XAudio2 symbols.
---

# Target Binary Audio Probing (`audioprobe`)

Start with a concrete support or debugging question (which OpenAL/EFX symbols `xrSound.dll` calls, which DirectSound COM methods or EAX property sets a title uses, or whether an audio DLL is packed). Run commands from the repository root through `scripts/run_python.sh`.

## Choose the Route

| Question | Command | Read Before Using |
|---|---|---|
| Is the PE packed, what arch is it, and which audio DLLs does it import? | `preflight <pe> --json` | [REA rules](../../rules/debug_rea.rules.md) |
| Which OpenAL/DirectSound/WASAPI/XAudio2 imports, EFX strings, and COM/EAX GUIDs are present? | `scan-audio <pe> --json` | [Audio COM vtables](references/audio-vtables.md) |
| Which COM method corresponds to an indirect vtable call offset (`+0x...`)? | `decode-slot --interface <name> --offset <hex>` | [Audio COM vtables](references/audio-vtables.md) |
| What instructions surround a specific RVA/VA audio call site? | `disasm <pe> --va <hex> --size 128` | [REA rules](../../rules/debug_rea.rules.md) |
| Complex multi-branch driver fallback or undocumented EAX property check? | Escalate to `rea` + Ghidra | [REA rules](../../rules/debug_rea.rules.md) |

## Quick Usage

```sh
scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py preflight /path/to/xrSound.dll --json
scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py scan-audio /path/to/xrSound.dll --json
scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py decode-slot --interface IDirectSoundBuffer8 --offset 0x10 --arch x86 --json
```

## License & Hygiene

- Target binary inspection is **behavioral evidence only** — never copy or translate proprietary/LGPL code into `dxca`.
- Helper tests live in `tests/native/scripts/test_probe_pe_audio.py` and run via `meson test -C build dxca-audioprobe-pe-spec`.
