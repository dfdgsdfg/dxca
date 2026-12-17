---
name: audioprobe
description: Inspect target Windows PE games and audio DLLs using fast Python PE import/string/GUID/vtable probing or bounded llvm-objdump disassembly to determine required OpenAL, EFX, DirectSound, EAX, WASAPI, and XAudio2 symbols.
---

# Target Binary Audio Probing (`audioprobe`)

Start with a concrete support or debugging question (which OpenAL/EFX/EAX symbols `xrSound.dll` calls, how an engine enumerates devices or drains buffers, which DirectSound COM methods a title uses, or whether an audio DLL is packed). Run commands from the repository root through `scripts/run_python.sh`.

Use the two-tier workflow: reach for **Tier 1** first (seconds, zero decompiler startup) using pre-built OpenAL/EFX/EAX/COM tables; escalate to **Tier 2** (`rea` + Ghidra) only when large multi-branch fallback logic requires full decompilation.

## Choose the Route

| Question | Route | Read Before Using |
|---|---|---|
| Is the PE packed, what arch is it, and which audio DLLs does it import? | Tier 1 `preflight` | [Fast probe recipe](references/fast-probe.md) |
| Which OpenAL/DirectSound/WASAPI/XAudio2 imports, EFX strings, and COM/EAX GUIDs exist? | Tier 1 `scan-audio` | [OpenAL/EFX/EAX ref](references/openal-efx-eax.md), [Audio COM vtables](references/audio-vtables.md) |
| Does `dxca` (`openal32.def`) cover every OpenAL import, and where are the `.text` call sites & enums? | Tier 1 `audit-openal` | [Support audit recipe](references/support-audit.md), [OpenAL/EFX/EAX ref](references/openal-efx-eax.md) |
| Where in `.text` is an extension string, CVar, or COM/EAX GUID referenced? | Tier 1 `xref` | [Fast probe recipe](references/fast-probe.md) |
| What IAT calls, enums, GUIDs, strings, or COM slots occur in a VA range? | Tier 1 `disasm --start/--stop` | [Fast probe recipe](references/fast-probe.md), [OpenAL/EFX/EAX ref](references/openal-efx-eax.md) |
| What OpenAL/ALC/EFX/EAX constant (`0x...`) or COM offset (`+0x...`) is pushed? | `decode-enum` / `decode-slot` | [OpenAL/EFX/EAX ref](references/openal-efx-eax.md), [Audio COM vtables](references/audio-vtables.md) |
| Complex multi-branch driver fallback or undocumented EAX branch? | Escalate to `rea` + Ghidra | [REA rules](../../rules/debug_rea.rules.md) |

## Quick Usage

```sh
scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py preflight /path/to/xrSound.dll --json
scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py audit-openal /path/to/xrSound.dll --json
scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py xref /path/to/xrSound.dll DSPROPSETID_EAX20_Listener --guid --json
scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py disasm /path/to/xrSound.dll --start 0x10008de7 --stop 0x10008e45
scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py decode-enum 0x1016 --domain al --json
scripts/run_python.sh agents/skills/audioprobe/scripts/probe_pe_audio.py decode-slot --interface IDirectSoundBuffer8 --offset 0x10 --arch x86 --json
```

## License & Hygiene

- Target binary inspection is **behavioral evidence only** — never copy or translate proprietary/LGPL code into `dxca`.
- Helper unit tests live in `tests/native/scripts/test_probe_pe_audio.py` and run via `meson test -C build dxca-audioprobe-pe-spec`.
