# Post-Mix WAV Tap Recipe (`DXCA_TAP_WAV_PATH`)

## 1. Capture Post-Mix PCM16 Output

Set `DXCA_TAP_WAV_PATH` before running the workload (or pass `--tap-wav` to `scripts/run_apps/run_experiment.py`):

```sh
DXCA_TAP_WAV_PATH=traces/dxca_tap.wav /path/to/wine bench.exe
```

`MixerRt::renderBlock` copies rendered stereo frames into a lock-free SPSC tap ring, and the non-RT control thread drains and closes the RIFF PCM16 WAV header on shutdown.

## 2. Check RMS, Clipping, Discontinuities, and Tail Decay

```sh
scripts/run_python.sh agents/skills/audiotrace/scripts/analyze_audiotrace.py \
  wav traces/dxca_tap.wav --tail-sec 0.5 --glitch-threshold 0.25 --json
```

Key checks:
- `silent == false` when audio should be audible.
- `clipped_samples == 0` (`peak < 1.0`).
- `abs(dc_offset)` small (`< 0.01`).
- `glitch_count == 0` for smooth synthesized tones / steady tails (note: broadband sound effects with sharp transients may trip low thresholds; compare against `--glitch-threshold`).
- `tail_rms > 0` after source stop when testing `ALC_EXT_EFX` / `EAX 2.0` reverb decay tails.
