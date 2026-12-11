# Rust port

Goal: all RF-WR firmware code in Rust, as far as practical. Chosen 2026-12-11: **std on ESP-IDF (`esp-idf-svc`), incremental**.

## What "pure Rust" can and cannot mean here

The detection runs on Espressif's closed PHY calls (`phy_force_rx_gain`, `phy_pbus_*`, `phy_set_freq`, the RF dump into PARLIO), and Wi-Fi and BLE Remote ID need Espressif's binary stacks. Those stay as Espressif's binaries whatever the toolchain. ESP-IDF is the stack that already sets them up correctly for these calls, which is why the port keeps it underneath rather than moving to `no_std` esp-hal and rebuilding PHY bring-up from scratch.

## How a module moves

1. Write the Rust in `quad/rust-scout/src/`, same `#[repr(C)]` layout as the C structs it touches.
2. Freeze the C it replaces in `quad/parity/c/` (verbatim, from the commit before the switch) and add differential tests in `quad/parity/tests/`: seeded inputs, C and Rust side by side, outputs and state compared exactly.
3. Prove the tests can fail: inject small bugs (an off-by-one, a wrong constant) and check that a test catches each one.
4. Replace the C body with a call to the Rust export (`rust_*`), keeping the C function names so callers do not change.
5. Build both boards (XIAO, NiceMCU), run every host gate, commit.

SignalScout-shared detection: where possible the shared C file is left untouched and RF-WR's caller switches to the Rust export (as for `scout_video_quality`), so the file stays byte-identical, keeps serving as the parity reference and future SignalScout syncs stay copies. Otherwise `tests/test_signalscout_parity.py` keeps the byte-identical check for files that are still C. When one of those moves to Rust, its SignalScout C becomes the frozen reference in `quad/parity/c/` (`build.rs` reads `SIGNALSCOUT_SRC` when set), so the Rust is checked against SignalScout itself. Later SignalScout changes then have to be ported by hand and land in the reference first.

## Scope: the quad build only

Chosen 2026-12-11: port what the XIAO and NiceMCU quad images run and delete the rest. The inherited FPV Scout / ESPsoup code for nine other chips (ESP32, C2, C3, C6, C61, H2, S2, S3, S31), the USB/Ethernet streaming app, the LCD UI and fonts, the S2 ROM console, ring capture and the release/packaging tools were removed, with their tests. The cut list came from the compiler: every file in `compile_commands.json` plus every header `ninja -t deps` reports for `build-quad` and `build-nicemcu` was kept. `main/CMakeLists.txt` now refuses any target but `esp32c5`. License, NOTICE and provenance files stay as they were; `#if CONFIG_IDF_TARGET_ESP32C6/C61` branches inside kept files go when each file is ported.

## Status

| Area | Files (C) | State |
|---|---|---|
| Digital confirmation (`scout_rf_finish_sweep`) | `scout_digital.h` | Rust in `track.rs`, parity-tested; C caller not switched yet (file is SignalScout-shared) |
| RF-WR quad layer: own link, skips, zeroing, OSD view and lines, blink, MSP framing and VTX parser, `RWR OWN` parser | `scout_quad.h`, `quad_step()` in `cyd_ui.h` | **Rust** (`quad.rs`), C keeps UART, NVS, console I/O and send timing |
| Already Rust before the port | `digital.rs`, `composite.rs`, `remote_id.rs`, `rfwr.rs` | Rust |
| Analog line quality (`scout_video_quality`) | `scout_video.h` | **Rust** (`video.rs`), called from `cyd_ui.h`; `scout_video.h` stays byte-identical to SignalScout and is the reference |
| Analog sync detector (`fpv_detect`) | `fpv_detect.h` | Rust before the port (`lib.rs`); C fallback kept for SignalScout parity |
| Analog LCD preview | rest of `scout_video.h` | C, unused headless; not worth porting while the quad has no screen |
| Scan decisions: digital probe profiles, family and best-hit rule; analog shortlist order; recheck winner; comparison winner (quality, learned self-emission, cleaner neighbour) | `scout_rf_probe`, `scout_shortlist`, `scout_recheck_winner`, `scout_finish_comparison` in `cyd_ui.h` | **Rust** (`scan.rs`); C keeps the radio work (retune, spectrum, captures) and the zeroing lookups it feeds in |
| Rest of the scan loop, console | `cyd_ui.h` | C |
| Remote ID bookkeeping: merge, signal trend, 30 s expiry, sighting store, OSD presence windows, name-match filing | `scout_remote_id.h` | **Rust** (`rid.rs`); decoding was already Rust (`remote_id.rs`); Wi-Fi/BLE radio control and channel schedule stay C |
| Power spectrum for the scan loop and `SPEC`/`SWEEP`: mean removal, Hann window, FFT (in IRAM, as before), averaging, 0.01 dB | `spec_compute`, `fft_i32`, `db100_u64` in `c5_dsp.h` | **Rust** (`spectrum.rs`); the sine and log2 tables are still built in C (newlib float) and passed in, so the device values are unchanged |
| Rest of demod and spectrum DSP | `demod_dsp.h`, `c5_*.h`, `cspec_dsp.h`, `spectrum*.c` | C |
| Capture bookkeeping: sentinels, overrun canaries, two-half flip lag and re-order, wire packing | `fast_capture`, `opt_pack`, `opt_wire` in `c5_engine.h` | **Rust** (`capture.rs`). Fixes a C crash: n = 16381..16383 (reachable from `DDC`) memmoved ~4 G words |
| DC DAC search (response, Newton steps, latch) | `dc_calibrate` in `dc_cal.h` | **Rust** (`dc.rs`), calling back the C measurement and PBUS writes |
| Register access: dump arm/go/flip/halt, PBUS takeover, PARLIO, receiver bring-up | `c5_engine.h`, `dc_cal.h`, `parlio_cap.h`, `receiver.c` | C. Raw register writes and FreeRTOS critical sections gain nothing from a 1:1 Rust copy without `esp-idf-sys`; they move with the `esp-idf-svc` entry point |
| Entry point, UART, NVS, USB console | `receiver.c`, `scout_quad.h` | C, moves to `esp-idf-svc` at the end |

Hardware: nothing ported has been on a board yet. `quad_selftest()` still runs at boot and now asserts the Rust code; check for `RWR quad selftest OK` on USB after flashing.

## Known limits

- The host gates link `rust-scout` built for the host. On Windows with `SCOUT_TEST_CC=zig.exe`, Rust's default host target is MSVC; if linking fails there, use `rustup target add x86_64-pc-windows-gnu` and build `rust-scout` for it, or run the gates in WSL.
- `RWR OWN` numbers past 4,294,967,295 saturate (newlib's behaviour, which is what the device ran); the host C test library wraps instead, so the parity test stays at 9 digits.
