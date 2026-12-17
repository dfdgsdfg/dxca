# Tests

Native unit/property suites, offline PCM oracles, Python harness audits, and opt-in Ephyra Rust drivers.

## Two-Axis Meson Suites

Every test in `meson test -C build` declares `[<domain>, <tier>]`:

| Tier | Command | Focus |
|---|---|---|
| `cpu` | `meson test -C build --suite cpu` | Deterministic native unit, offline PCM oracle, RT guard, tracing, and PBT checks |
| `audits` | `meson test -C build --suite audits` | Spec hygiene, code style, PE boundary, RT symbol, counter table, Ephyra manifest, temporal hunt |
| `verification` | `meson test -C build --suite verification` | TLA+ transition-table check, TLA+ inventory, and TLA<->C++ binding self-test |
| `ephyra` | `meson test -C build-ephyra --suite ephyra` | Opt-in `-Ddxca_ephyra=true` C ABI protocol library and Cargo replay drivers |
