---
name: workload-hunt
description: Guide offline dxca property fuzzing and cost-guided temporal hunts using reviewed Windows audio workload profiles (for example S.T.A.L.K.E.R.: Call of Pripyat 32-voice OpenAL streaming).
---

# Workload-Guided Audio Hunting

Run from the `dxca` root. Read [verification.rules.md](../../rules/verification.rules.md) and [audioprobe](../audioprobe/SKILL.md). Keep the correctness oracle independent of the workload profile, and keep scratch outputs under `tests/verification/fuzz/out/` or `tmp/`.

## Run Portable Audio Campaigns

```sh
mkdir -p tests/verification/fuzz/out
work=$(mktemp -d tests/verification/fuzz/out/workload-XXXXXXXX)
for target in ring-doorbell epoch-reclaim; do
  bash scripts/run_python.sh tests/verification/hunt/hunt_temporal.py \
    --target "$target" --seed 12345 --cases 256 \
    --workload-profile tests/verification/seeds/profiles/cop-openal.json \
    --out "$work/$target"
  bash scripts/run_python.sh tests/verification/hunt/hunt_temporal.py \
    --replay "$work/$target/report.json"
done
```

## Provenance

Reviewed profiles in `tests/verification/seeds/profiles/` pin target PE digests in [PROVENANCE.json](../../../tests/verification/seeds/profiles/PROVENANCE.json) established via `audioprobe`. Edit experimental sequences in a copied profile outside `tests/verification/seeds/profiles/`.
