# RF-WR quad firmware

Headless firmware for the ESP32-C5 on the quad (Seeed XIAO ESP32-C5, NiceMCU ESP32-C5 Mini). It scans 5.8 GHz analog and digital video and Remote ID and reports to Betaflight's OSD over MSP. The receive backend comes from ESPsoup (ESP-SDR fork) and the detection from FPV Scout / SignalScout; their original description is kept in [README-ESPsoup.md](README-ESPsoup.md) and [SOURCES-FPV-Scout.md](SOURCES-FPV-Scout.md).

The firmware is moving to Rust module by module: see [docs/rust-port.md](../docs/rust-port.md). Only the ESP32-C5 quad build is kept.

## Build

ESP-IDF v6.0.2, the Rust nightly pinned in `components/rfwr_app/rust-toolchain.toml` (with `rust-src`) and libclang. `app_main` is Rust (`components/rfwr_app`, std on ESP-IDF via `esp-idf-sys`); the detection core is `rust-scout`. The build commands for both boards are in the [project README](../README.md#1-flash-the-c5).

## Host tests

Run from this directory with a host C compiler and Cargo:

```sh
cargo test --manifest-path rust-scout/Cargo.toml --locked
cargo test --release --manifest-path parity/Cargo.toml --locked     # C-vs-Rust differential tests
python3 -m unittest $(ls tests/test_*.py | sed 's#/#.#;s#\.py$##')
```

The C tests under `tests/scout/` link the host Rust core; [.github/workflows/firmware.yml](../.github/workflows/firmware.yml) has the exact commands. Keep assertions on: do not compile them with `NDEBUG`.
