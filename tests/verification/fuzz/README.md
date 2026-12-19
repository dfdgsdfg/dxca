# Offline Ephyra Fuzz & Protocol PBT (`tests/verification/fuzz/`, LGPL-2.1-or-later)

`tests/verification/fuzz/` mirrors `dxmt9`'s offline Rust PBT FFI pattern with zero external crate dependencies. Normal `meson test -C build` runs `dxca-ephyra-manifest-check` without invoking Cargo.

## Build and Replay

```sh
meson setup build-ephyra -Ddxca_ephyra=true
meson compile -C build-ephyra
meson test -C build-ephyra --suite ephyra --print-errorlogs

export RUSTFLAGS="-L native=$PWD/build-ephyra/tests/verification/fuzz -C link-arg=-Wl,-rpath,$PWD/build-ephyra/tests/verification/fuzz"
cargo test --offline --manifest-path tests/verification/fuzz/Cargo.toml
cargo run --offline --manifest-path tests/verification/fuzz/Cargo.toml --bin control_ring_pbt -- 12345 1000
cargo run --offline --manifest-path tests/verification/fuzz/Cargo.toml --bin epoch_lifetime_pbt -- 12345 1000
```

Saved failing or witness traces under `tests/verification/fuzz/out/` are gitignored and replayed via `--replay <trace>`.
