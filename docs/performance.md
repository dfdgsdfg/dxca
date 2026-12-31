# Performance & Benchmarks

Audio offloading mainly reduces emulated mixer CPU overhead, callback latency,
and audio-induced frame-time spikes on voice- or EFX-heavy workloads rather than
substantially affecting GPU-bound frame rates.

Measured on Apple M1 (macOS 27.0.1) against a 48 kHz / 256-frame (`5.33 ms`)
callback budget:

## Native DSP & session microbenchmarks

| Benchmark         | Workload / lane           | Mean       | Budget (`5.33 ms`) | p99        |
| ----------------- | ------------------------- | ----------: | ------------------: | ----------: |
| `dxca-bench`      | 32 active voices          | `83.3 us`  | `1.56%`            | `88.5 us`  |
| `dxca-bench`      | 64 active voices          | `159.6 us` | `2.99%`            | `166.8 us` |
| `dxca-bench`      | 128 active voices         | `322.4 us` | `6.04%`            | `388.3 us` |
| `dxca-fuzz-bench` | `dsp-efx-fuzz`            | `162.6 us` | `3.05%`            | `187.8 us` |
| `dxca-fuzz-bench` | `session-ring-render`     | `1.4 us`   | `0.03%`            | `3.2 us`   |
| `dxca-fuzz-bench` | `session-control-drain`   | `0.6 us`   | `0.01%`            | `2.5 us`   |
| `dxca-fuzz-bench` | `asio-xaudio2-codec-fuzz` | `1.3 us`   | `0.02%`            | `3.7 us`   |
| `dxca-fuzz-bench` | `coremidi-wasapi-fuzz`    | `7.7 us`   | `0.15%`            | `24.3 us`  |

## Wine workloads (x86 / FEX / ARM64 host)

| Workload                          | Notes                                                                                  | Underruns | AUHAL p99         |
| --------------------------------- | -------------------------------------------------------------------------------------- | ---------: | -----------------: |
| 9 Wine API harnesses              | OpenAL, `dsound` FX, WASAPI MMCSS, XAudio2 (32v), MIDI In/Out, ASIO, XACT, DirectMusic | `0`       | `11.71–183.50 us` |
| `harness-xact-x86`                | `WBND`/`SDBK`/`XGSF`, MS-ADPCM, notifications (`0.960 s` WAV)                          | `0`       | `13.71 us`        |
| `harness-dmusic-x86`              | `WAVE` + SMF MIDI + `DMSG` + `DLS` (`1.040 s` WAV)                                     | `0`       | `28.54 us`        |
| `harness-asio-x86`                | 48 kHz / 256 frames / 406 buffer switches                                              | `0`       | `18.88 us`        |
| *Street Fighter IV* (45 s)        | `dsound` A/B capture (`42.77 s` WAV)                                                   | `0`       | `12.42 us`        |
| *S.T.A.L.K.E.R.: Call of Pripyat* | `snd_efx on`, `FEX_DISKCACHE=0`                                                        | `0`       | `12.88 us`        |

## A/B highlights (`hadron-0.4.1` ARM64 Wine + FEX)

- **`openal_efx_bench_x86` (32 voices, EAX Reverb + Lowpass vs. `OpenAL Soft`):** `3.1–3.6x` lower CPU (`2.63–3.04 s` → `0.85 s`), `2.4–2.7x` fewer instructions, `7.4–8.9x` lower API p99 latency (`4.5–5.4 ms` → `0.61 ms`), and `~25 MB` lower peak memory.
- **`openal_efx_bench_x86` (64 voices, EAX Reverb + Lowpass vs. `OpenAL Soft`):** `3.4–3.5x` lower CPU (`4.58–4.75 s` → `1.36 s`) and `7.0–8.3x` lower API p99 latency (`8.2–9.2 ms` → `1.11 ms`).
- ***S.T.A.L.K.E.R.: Call of Pripyat* (`snd_targets=32`, `snd_efx on`):** `<0.6%` total audio + bridge CPU (`xctrace`), `0` underruns, `~300k` zero-syscall cursor polls, `-51%` voluntary context switches (`298,786` → `145,665`), and `+84%` → `+4.8%` max frame-time spike scaling across `snd_targets=4 → 32` (`225.33 ms` → `159.33 ms`).
