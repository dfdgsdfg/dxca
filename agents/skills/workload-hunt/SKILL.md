---
name: workload-hunt
description: Guide offline dxca property fuzzing and cost-guided temporal hunts using reviewed Windows audio workload profiles (for example S.T.A.L.K.E.R.: Call of Pripyat 32-voice OpenAL streaming).
---

# Workload-Guided Audio Hunting

Run from the `dxca` root. Read [test.rules.md](../../rules/test.rules.md) and [audioprobe](../audioprobe/SKILL.md). Keep the correctness oracle independent of the workload profile, and keep scratch outputs under `tests/ephyra/out/` or `tmp/`.

## Run Portable Audio Campaigns

```sh
mkdir -p tests/ephyra/out
work=$(mktemp -d tests/ephyra/out/workload-XXXXXXXX)
for target in ring-doorbell epoch-reclaim; do
  bash scripts/run_python.sh scripts/run_suites/hunt_temporal.py \
    --target "$target" --seed 12345 --cases 256 \
    --workload-profile agents/skills/workload-hunt/assets/cop-openal.json \
    --out "$work/$target"
  bash scripts/run_python.sh scripts/run_suites/hunt_temporal.py \
    --replay "$work/$target/report.json"
done
```

## Provenance

Reviewed profiles in `assets/` pin target PE digests in [PROVENANCE.json](assets/PROVENANCE.json) established via `audioprobe`. Edit experimental sequences in a copied profile outside `assets/`.
