# NiceMCU C5 Mini: USB bench result

2026-11-28. This is a device bring-up result, not a completed FC/OSD or flight test.

## Board and image

- USB serial: COM37 during this bench session.
- esptool identity: ESP32-C5HF4 revision 1.0, 4 MB flash, no embedded PSRAM, 48 MHz crystal.
- Base MAC: `d0:cf:13:e5:59:80`.
- Source: `quad/`, FPV Scout 1.19.0 with the existing RF-WR headless/MSP hooks.
- Defaults: `sdkconfig.defaults;sdkconfig.defaults.esp32c5;sdkconfig.defaults.cyd-c5;sdkconfig.defaults.quad;sdkconfig.defaults.nicemcu`.
- Firmware image: 1,305,040 bytes (`0x13e9d0`); fits the 2 MiB app partition.
- Native USB console enabled; MSP UART1 TX GPIO11, RX GPIO12, 115200.

The initial no-PSRAM build failed the RF dump linker guard: BSS ended at `0x408205c0`, above the capture-bank boundary `0x40820000`. Setting `CONFIG_CYD_C5_BAND_LINES=1` in the NiceMCU defaults reduces the no-op display scratch buffer by 1,920 bytes. The final BSS ends at `0x4081fe40`; the original linker assertions remain enabled and pass. This leaves 448 bytes before the static-data boundary, so future changes must continue to pass that guard.

## Backup and write verification

A full 4 MiB original-flash backup was read and independently verified against the board with esptool (`Verification successful (digest matched)`) before flashing.

Original image SHA-256: `1d2acd1e7aa69cca51a47ee4eec82ec173e850c89fd01e322529abf9cc74ecef`.

The private original image and console logs are retained locally under `Documents/Codex/2026-11-28/rfwr-bench/`. They are not committed to the repository.

Bootloader, partition table and application writes each reported a verified hash. The board was rebooted into the application using esptool's watchdog reset.

## Checks that passed

- Existing analog C test: PAL/NTSC, both polarities, noise, tone/H-only rejection, confirmation, lock/resume, polarity isolation.
- Existing digital C harness linked to the actual Rust core: RF shape, synthetic O4/Avatar timing, control chirps, noise rejection, repeated evidence, expiry.
- Existing Remote ID C harness linked to the actual Rust core: Wi-Fi beacon/NAN and legacy/extended BLE fixtures, malformed input rejection.
- Live USB: `ready=1 mode=ALL`, phases advance through the scan, passes increased from 2 to 6 over the captured session, `errors=0` throughout. Reported internal heap varied with phase, down to 44,016 bytes in the observed samples.
- OSD formatting path: a temporary `RWR OWN 5800 A` produced `RWR OSD 1 "RWR CLEAR"`; `RWR OWN OFF` produced `RWR OSD 1 "RWR CLEAR NOVTX"`. A query confirmed the original state was restored: `manual=none fc=none`.

`cargo test` alone is not the host harness for this no-std static library: its panic handler conflicts with the standard test runtime. The successful digital/Remote ID checks instead built the Rust static library for the host and linked the repository's C harnesses against it.

## Not established yet

- The board was USB-only. No MSP packet reception by a real FC or visible analog OSD has been verified.
- No known external transmitter was switched on/off in a controlled RF test. These logs establish scan progress and zero reported capture errors, not sensitivity or false-alarm performance.
- The current user wiring target is **UART5**, replacing the historical UART4 attempt. Verify MSP at 115200 on UART5 without changing the SpeedyBee UART2 or VTX UART6 settings.
- Original own-link settings are unset. Set the correct own frequency only after identifying the current VTX channel.

For the bench hookup, power off before connecting Mini TX to FC RX5, Mini RX to FC TX5, and common GND. Keep the Mini-to-FC 5V connection disconnected while both are powered by their separate USB cables.

## Offline OSD preview

Open `tools/analog-osd-simulator.html` locally in Chrome/Edge. It previews the four actual firmware text fields in the historical saved analog OSD positions, with own-link suppression, warning scenarios, PAL/NTSC grids, and an alternative stacked layout. Layout controls do not change hardware. All RF and flight data in the HTML are simulated.
