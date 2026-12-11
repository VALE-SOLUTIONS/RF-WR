# RF-WR: agent handoff

State as of 2026-11-28. Read this before changing anything.

RF-WR ("RF Warning Receiver") is an RF awareness display for FPV. It has three parts:

| Path | What | Status |
|---|---|---|
| `dist/RF-WR.html` (built from `src/` by `scripts/build.py`) | Browser HUD simulator, F/A-18-style scope. **Connect C5** button reads live data over Web Serial | Works; live mode not tried against hardware |
| `firmware/` | Small ESP-IDF bench scanner for the XIAO ESP32-C5: passive Wi-Fi sweep (41 ch, 2.4 + 5 GHz) + Wi-Fi beacon Remote ID, prints `RWR [json]` lines for the HUD | Works on hardware; superseded by `quad/` for detection |
| `quad/` | FPV Scout firmware built headless (`CONFIG_SCOUT_QUAD`), writes threat lines into the Betaflight OSD over MSP | Runs on the XIAO; **FC link not working yet** (see Open problems) |

Docs: `README.md`, `docs/quad-hookup.md` (wiring, Betaflight setup, own-link rules, known problems, plan). Remote: `github.com/VALE-SOLUTIONS/RF-WR` (private), branch `main`, last firmware commit `92ac22d` (this handoff added in `3cdb105`). Commit as `VALE-SOLUTIONS <225650979+VALE-SOLUTIONS@users.noreply.github.com>` (repo-local git config is set).

## 2026-12-05 additions (unverified on hardware, see below)

- **Scan cycle:** `scout_all_step` (cyd_ui.h) now skips the 4.1 s Remote ID listen except every `QUAD_RID_EVERY` (4) passes, decided by Rust `rust_rfwr_rid_due` (`quad/rust-scout/src/rfwr.rs`). Expected: ~4 s passes, every 4th ~8 s. Each pass prints `RWR PASS <n> <ms> ms` on USB: **check those numbers on the XIAO/NiceMCU first.** RID aircraft expire after 30 s, so the count survives the gaps. Detection code is untouched. rust-scout is no longer byte-identical to FPV Scout: `rfwr.rs`, `mod rfwr;`, and `cfg(test)` gating of the no_std/panic handler so `cargo test` works.
- **Offline flasher:** `tools/rfwr-pack` (Rust, std only) merges a build dir into one image (`merge`) and builds `rfwr-flasher.html` (`page`) from `tools/flasher/index.html` + `vendor/esptool-js` (Apache-2.0). `.github/workflows/firmware.yml` runs the gate tests, builds both boards, and attaches the images and flasher to a `v*` release. **The workflow and the Web Serial flash itself have not run**: the CI image tag `espressif/idf:v6.0.2` is a guess, and no C5 was attached. The page was only tested headless (loads, esptool-js imports, error paths).
- **Pages:** the `pages` job (main only) publishes `index.html`, `flasher/`, `hud.html` (dist/RF-WR.html) and `osd.html` (tools/analog-osd-simulator.html). One-time setup: repo Settings > Pages > Source = GitHub Actions. Pages on a *private* repo needs a paid GitHub plan, and the site is then public unless the org enables Pages access control. Not run yet.\n- Tests: `cargo test --manifest-path quad/rust-scout/Cargo.toml`, `cargo test --manifest-path tools/rfwr-pack/Cargo.toml`.

## 2026-12-11: detection mirrors SignalScout 1.25.0

Ported from `VALE-SOLUTIONS/SignalScout` `firmware-src` at `6422274` (detection only; the user chose to keep RF-WR's zeroing, own-link skip, 4-pass RID cadence and fixed-gain analog retry).
- **Digital:** `SCOUT_RF_DJI` ("DJI-like link", 15 kHz OFDM, 5725-5850 MHz; OSD `DV DJI`). A digital hit within 25 MHz of an analog lock younger than 16 s is dropped; an unconfirmed hit with analog sync is dropped outside calibration too. SignalScout's friendly rule on `quad_zero`: after zeroing, a masked spot never fills `scout.all.digital.best` and a masked best is replaced by any new hit.
- **Remote ID:** `remote_id.rs` verbatim (position, altitude, speed, heading, pilot, maker; Wi-Fi/BLE drone-name matches from Fieldwatch, MIT). `scout_remote_id.h` = SignalScout's plus RF-WR's `live`/`listen_since`; OSD `RID n` = live aircraft + live name matches. Signal log gains `DJI-like link` / `Drone name match` and groups analog within 10 MHz.
- **Tests:** `quad/tests/test_signalscout_parity.py` runs the real `scout_rf_probe()` on the host; with `SIGNALSCOUT_SRC=<SignalScout>/firmware-src` it also checks the shared files are byte-identical. `test_rid_presence.c` covers name matches and report merge. Not yet seen on hardware.

## Licensing and attribution (mandatory)

`quad/` is a copy of `VALE-SOLUTIONS/FPV-Scout` `espsoup/` at `fc0ea99`, which derives from ESPsoup (GPL-3.0-or-later) and **C5VRX by Twotoz** (GPL-3.0-only). C5VRX's `AGENTS.md` requires visible credit in the README for any reuse: keep the attribution paragraph in `README.md`, `quad/LICENSE`, `quad/NOTICE`, `quad/SOURCES-FPV-Scout.md`, `quad/licenses/`. Do not strip or reword provenance. RF-WR is GPL-3.0-only.

## Build environment (Windows, PowerShell)

- ESP-IDF v6.0.2 at `C:\Users\Riley\esp\esp-idf-v6.0.2`, tools in `C:\Espressif`. Wrapper: `C:\Users\Riley\esp\idf.ps1 <project dir> <idf.py args>`. Quote `-B`, `-p` and `-D...` args, because PowerShell binds a bare `-D` to its own parameter.
- `quad/` builds a Rust `app_main` (`components/rfwr_app`, std on ESP-IDF): needs the nightly in `components/rfwr_app/rust-toolchain.toml` with `rust-src` (`rustup toolchain install nightly-2026-10-01 -c rust-src -c rustfmt`) and libclang (`LIBCLANG_PATH`, e.g. LLVM's `bin`). Leave `RUSTUP_TOOLCHAIN` unset: the old `1.100.0` setting overrides the pinned nightly and the build fails. Host tests still use stable.
- Quad build (XIAO):
  ```powershell
  Remove-Item Env:RUSTUP_TOOLCHAIN -ErrorAction SilentlyContinue; $q='C:\Users\Riley\esp\RF-WR\quad'
  & C:\Users\Riley\esp\idf.ps1 $q '-B' "$q\build-quad" '-DIDF_TARGET=esp32c5' "-DSDKCONFIG=$q\build-quad\sdkconfig" '-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.esp32c5;sdkconfig.defaults.cyd-c5;sdkconfig.defaults.quad' build
  ```
  NiceMCU variant: build dir `build-nicemcu`, append `;sdkconfig.defaults.nicemcu`.
- HUD: `python scripts/build.py`, `node tests/model.test.cjs`, `node tests/browser.test.mjs` (Chrome).
- Host caveat: Fusion 360 on this PC has leaked ~80 GB of commit charge. PowerShell then fails with OutOfMemory / "CLR failed" and builds fail. Check free commit (`Win32_OperatingSystem.FreeVirtualMemory`) before building.

## Hardware

- **XIAO ESP32-C5** (ESP32-C5HR8, 8 MB flash, 8 MB PSRAM), COM34, MAC `10:bd:a3:cd:c9:f4`. Runs the `quad/` build.
  - MSP UART1: **D6 = GPIO11 = TX**, **D7 = GPIO12 = RX**, 115200.
  - Leave D0, D1, D8, D9, D10 unconnected: FPV Scout's PARLIO capture drives GPIO 0, 1, 3, 4, 5, 8, 9, 10 as outputs.
- **NiceMCU ESP32-C5 Mini** (ESP32-C5HF4, 4 MB flash, **no PSRAM**; header TX/RX = GPIO11/12; VIN = 5 V; user LED IO23). Config `quad/sdkconfig.defaults.nicemcu` plus an internal-RAM fallback for the Remote ID state exist, and this variant was **built, flashed and USB-bench-tested on 2026-11-28**. It needs `CONFIG_CYD_C5_BAND_LINES=1` to avoid BSS overlapping the RF dump bank. Scan passes advance with zero reported capture errors; FC injection and controlled RF detection remain unverified. See `docs/nicemcu-bringup.md`.
- **FC: NeutronRC AT32F435 Mini AIO V1.2** (target NEUTRONRCF435MINI), Betaflight **2026.6.2**, USB VID 2E3C (COM45), NTSC, analog OSD (AT7456E), VTX R7 5880 MHz (vtx_band 5 / channel 7, SmartAudio on UART7), serial RX on UART3. **2026-12-03: NiceMCU C5 Mini (MAC `…59:80`, COM37) wired to UART2** (C5 TX→R2, C5 RX→T2, GND; right-edge pads, row 4; 5 V pad is directly above). Saved: `serial UART2 1 115200 57600 0 115200`; custom messages 81-84 at column 1, rows 4-7 (14465/14497/14529/14561). This build reports 89 OSD elements (the SKYSTARS build 98), so the osd-place check is `>= 89`. Verified both directions: the Mini reports `fc=5880`. **Goggles confirmed 2026-12-03:** the threat list (e.g. `ANA R3 5732`) shows at the upper left. First end-to-end RF-WR OSD on a real quad.
- **FC: SKYSTARS F7 HD PRO** (STM32F722), Betaflight **2026.6.2**, USB VID 0483 (was COM36). Analog setup: `osd_displayport_device = MAX7456`, SmartAudio VTX on UART6, VTX on **R3 5732 MHz**.
  - Serial (saved): `VCP` MSP · `UART1` 64 (serial RX) · `UART2` 1 (MSP, the user's SpeedyBee Bluetooth, **keep**) · `UART3` 1024 (ESC telemetry) · `UART4` 1 (MSP for the XIAO, enabled this session) · `UART5` 0 · `UART6` 2048 (SmartAudio).
  - UART4 pins: TX4 = A00, RX4 = A01.
  - `vtx_band/channel/freq` = 0 (no VTX table), so the FC reports no VTX frequency.

## How the quad build works

- **Detection is FPV Scout's, unchanged.** `scout_video.h`, `fpv_detect.h`, `scout_digital.h`, the DSP/capture headers and `rust-scout/` are byte-identical to FPV Scout `fc0ea99`. The CYD main-menu loop `scout_all_step` (analog → digital → control → Remote ID) runs headless; one pass takes about 8 s.
- **Display stubs:** `quad/components/cyd_c5/cyd_quad.c` replaces the LCD/touch/SD/LED driver with no-ops when `CONFIG_SCOUT_QUAD=y`.
- **OSD layer:** `quad/main/families/c5_c6_c61/scout_quad.h`, hooked into `cyd_ui.h` under `#if CONFIG_SCOUT_QUAD`. Every 250 ms it formats four 16-character lines and sends changed ones with `MSP2_SET_TEXT` (0x3007, text types 7–10 = Betaflight Custom message 1–4). All four are re-sent every 2 s, because the FC keeps them in RAM only. An empty slot shows the literal `CUSTOM_MSGn`, so lines are blanked with a space.
  - RFWR block (since 2026-12-03): custom messages 1-4 at column 22, rows 3-6, max 7 characters (`QUAD_COLS`), right of the horizon sidebar (column 21, rows 3-9 at its default position 14,6; the user's `osd_ah_sbar_pos` = 2254 = 14,6). Column 0 is cut off by analog overscan (goggles showed `FWR`), so not the left strip. Zeroing: `RFWR` / `ZEROING` / seconds left. Then line 1 `RFWR ON` (line 2 `NOVTX` when the own channel is unknown and nothing is detected); contacts on lines 2-3 and `DETECTED` (8 chars, into column 29) on line 4, blinking 1 s on / 0.5 s off: `AV <ch>` + `<mhz><0x01><dB>` (`quad_channel()`: one name per frequency, band order R F A B E within 3 MHz, shown at that channel's frequency), `DV O4|WS|?` + `<mhz>...`, else `RC ELRS|DJI|2` and `RID n`. Strength = SYM_RSSI (0x01; Betaflight copies custom messages to the OSD unfiltered; glyph confirmed in goggles on the NeutronRC AIO 2026-12-03) + `quad_db()`: dB over the noise floor, not dBm. Analog: `quad_analog_strength()`, one fixed-gain capture at the lock, peak over its own median. Digital: the hit's contrast. No overlap line: the own channel (SmartAudio VTX via MSP_VTX_CONFIG) is skipped first.
- **Startup zeroing** (`quad_zero_*` in scout_quad.h; it also learns every channel the analog sweep shortlists, in `scout_shortlist`). Verified 2026-12-03 (`718425e`): one pass learned 5705/5732/5752, every later 5725/5740 ghost lock (3-27 dB) stayed hidden (OSD `RFWR ON`), and a test VTX switched on after zeroing showed as `AV R5` / `5806` / `DETECTED`. Details: for 10 s (back from 20 s on 2026-12-03: with shortlist learning one pass finds every ghost; before it, 10 s missed the 5740 ghost) after boot, after a new own channel from the FC, or after `RWR ZERO`, detections are learned instead of shown (OSD: `RWR ZEROING`). Afterwards hits within 10 MHz of a learned spot stay hidden unless 15 dB stronger, and control-link types seen while zeroing stay hidden. `RWR ZERO?` lists spots. Why: the own VTX's spurious emissions, e.g. analog locks and `O4` at 5725-5740 with the own VTX on 5880 (NeutronRC AIO, 2026-12-03; zeroing learned 5725/26 dB and 5740/20 dB, later 12-25 dB locks there stayed hidden, OSD `RWR CLR`), and the quad's own ELRS. Limits: a real transmitter on during zeroing is learned; other ELRS pilots are hidden once our own ELRS is.
- **RID OSD freshness (local change):** `scout_rid_live()` clears a source after a completed same-channel Wi-Fi dwell or BLE window without a report. `scout_rid_recent()` remains the 30 s history count. SignalScout channel order/dwell times are retained; interrupted windows and scanning other bands do not establish absence. Host regression `quad/tests/scout/test_rid_presence.c` passes (onset, refresh, absence, interrupted windows, reacquisition and history isolation); NiceMCU firmware builds successfully. Installed with the headless performance update on the identified NiceMCU C5 Mini (COM37) on 2026-12-04. User confirmed RFWR ON in goggles; FC COM45 remains disarmed with unchanged OSD positions. Live RID on/off testing was deferred by the user because no transmitter was available.
- **Headless performance (2026-12-04, installed locally):** main-menu LCD rendering is omitted but `last_draw`/`dirty` bookkeeping remains. `quad_blink_off()` holds a new/changed contact set on for 1 s; `RWR PERF?` reports cycle/phase durations, max UI servicing gap, minimum internal heap and RID live/history counts. Host tests: `quad/tests/test_quad_performance.py` (`SCOUT_TEST_CC` may point to zig.exe). Recovery backup and console logs: `C:\Users\Riley\Documents\RFWR\_local\performance-2026-12-04`. No GitHub push for this update. Scan order, dwell times, detection thresholds and FC configuration retained.
- **Analog shortlist fix (2026-12-04, installed locally):** `scout_shortlist()` filters learned/masked self-emission candidates before ranking so they cannot crowd an external VTX out of the 3-slot list. Contrast is remeasured only on learned frequencies; +15 dB breakthrough retained. With assertions explicitly enabled (`-UNDEBUG` for Zig), `quad/tests/test_quad_analog_shortlist.py` reproduces the previous failure and passes after the fix; blink/timing and RID checks also pass. Live R5/5806 detection repeats after zeroing with R5 off. A late own-channel update can restart zeroing and learn an active test transmitter; calibration limitation remains. Logs/report: `_local/performance-2026-12-04` under Documents/RFWR.
- **Own link:** every 2 s the C5 sends `MSP_VTX_CONFIG` (88, MSP v1) and parses freq (payload bytes 5–6) and type (5 = MSP VTX → digital, 40 MHz; others analog, 20 MHz). A manual own link on the USB console overrides it and is kept in NVS (`rfwr`/`own`):
  - `RWR OWN <4900-6400> A [skip 10-60]`: analog, default skip ±30
  - `RWR OWN <mhz> D [width 10-60]`: digital
  - `RWR OWN OFF`, `RWR OWN?`

  The analog sweep skips ±skip around an analog own link and ±10 around a digital one (a digital link can't fake video sync). The digital probe skips max(skip, width/2, 10). Overlap uses both widths. The XIAO currently has `RWR OWN 5732 A` stored (skip 30).
- **Self-check:** a boot self-check (`quad_selftest`) asserts the line formats and skip/overlap boundaries and prints `RWR quad selftest OK`. Each changed OSD line is echoed on USB as `RWR OSD n "..."`. `SCOUT?` returns pass count, errors and heap.

## Betaflight facts learned the hard way (2026.6.2)

- Custom message positions have **no CLI setting**. They are OSD elements **81–84** (`#ifdef` blocks in the enum all come after element 88, so these indices are stable). Set them with `MSP_SET_OSD_CONFIG` (85): `[element u8][pos u16][screen=1]`, then `MSP_EEPROM_WRITE` (250).
  - pos = `x | y<<5 | 0x3800`; 0x3800 = visible in OSD profiles 1–3, matching the user's other elements.
  - Saved for the old two-column layout: 81 = 14689 (x1, y11), 82 = 14721 (x1, y12), 83 = 14737 (x17, y12), 84 = 14705 (x17, y11).
  - RFWR block saved on the NeutronRC AIO: column 22, rows 3-6: 81 = 14454, 82 = 14486, 83 = 14518, 84 = 14550. Nearby items: vbat 22,1, altitude 23,2. Confirmed in full in goggles 2026-12-03. With the 10 s zeroing (2026-12-03): a second VTX on R5 was flagged as `AV A4` / `5805<RSSI>24` / `DETECTED` right after zeroing (true positive), and `DETECTED` shows in full at column 22-29. That zeroing learned only 5725 (the 30 s runs also learned 5740), so a 5740 false alert may return; lengthen QUAD_ZERO_US to ~20 s if it does.
- `MSP_OSD_CONFIG` (84) replies exceed 255 bytes. Use **MSP v2** (16-bit length), not v1 (jumbo frames).
- `MSP2_GET_TEXT` does **not** handle the custom message types, so the FC's received text can't be read back.
- `serialpassthrough` with a **number** uses the 0-based port id (4 = UART5). Use the name: `serialpassthrough UART4 115200`. The FC stays bridged until it restarts.
- The Betaflight web app in Chrome (window title "Betaflight - Google Chrome") holds the FC's COM port; disconnect it before using the CLI or MSP.
- Leaving the CLI with `exit` reboots without saving; `save` persists.
- Test scripts (PowerShell, MSP v2 with CRC8 DVB-S2): `tools/bf-msp/osd-read.ps1`, `osd-place.ps1`, `uart4-passthrough.ps1`. COM ports are hard-coded: FC COM36, XIAO COM34.

## XIAO USB gotchas

- Connecting esptool to the running app often fails with **"Write timeout"** and leaves the USB port refusing writes. Recovery: hold BOOT, tap RESET, release BOOT, then use esptool with `--before no-reset --after watchdog-reset`.
- An RTS reset, opening the port with RTS asserted, or sometimes a plain RESET lands in ROM download mode: writes are accepted but nothing answers. Recover from the PC with `python -m esptool --chip esp32c5 -p COM34 --before no-reset --after watchdog-reset chip-id`.
- Flash from `quad/build-quad`: `python -m esptool --chip esp32c5 -p COM34 -b 460800 --before no-reset --after watchdog-reset write-flash "@flash_args"`.

## Open problems (in priority order)

1. **The FC no longer enumerates on USB.** It runs (status LED blinks). The PC's USB stack is healthy, and one cable/port pair turned out to be dead for data (the XIAO didn't enumerate on it either). History:
   - FC USB worked whenever the XIAO's **5V wire** to the FC was off.
   - With it on, USB failed (error 43 "Device Descriptor Request Failed"), even on battery power and with D6 lifted.
   - Since the D6 → RX4 reflow, the FC is not seen at all, even on the known-good cable.

   Leading hypothesis: the XIAO's 5V wire is on a VBUS/USB-related pad rather than a plain 5V pad, and/or the reflow bridged something near the FC's USB lines. Next step: disconnect the 5V wire, replug, inspect the pads (ask the user for a photo).
2. **XIAO → FC on UART4 receives nothing.** Passthrough proved FC TX4 → XIAO D7 works (the XIAO parsed an injected `MSP_VTX_CONFIG` reply, `fc=5800`). XIAO D6 → FC RX4 delivered 0 bytes. The wires are now the right way round. Suspect the D6 joint/pad (currently lifted). This is why the goggles show `CUSTOM_MSG1-4` placeholders instead of RWR text.
3. **Own VTX overloads the C5.** On the bench (VTX a few cm from the XIAO) the XIAO reported "analog video" up to ±49 MHz from 5732 and "digital" at 5683. With the battery out it reported none. The ±30 skip only removes the nearest hits. Needs antenna separation / lowest VTX power testing; widening the skip further blinds the band.
4. **Own ELRS** radio link always shows as `ELRS` on line 4 (own-link covers video only).
5. **Remote ID** listening runs every pass but hasn't decoded a broadcast here (none nearby). FPV Scout decoded live BLE Remote ID on the CYD in 1.15.1.
6. **NiceMCU build** passes USB bench checks; verify the actual FC/OSD link next (see `docs/nicemcu-bringup.md`). The user now intends UART5, not the historical UART4 setup.
7. Plan steps 3–7 in `docs/quad-hookup.md` (FC bench, analog/digital quad tests, desense measurement, first flight).

## December 4 analog reliability follow-up (local, not pushed)

Installed app SHA-256 `14f16b07262a9c40bebde9e7484762d9024b132fad20a05069a2816da8360be7` on NiceMCU C5 COM37, app partition only. Added bounded hardware-gain retry and strict vertical-confirmation burst for strongest candidate, restored gain on exits, retuned winning channel before strength, and clear analog cache after completed empty pass. Four assertion-enabled host harnesses pass. Prior build had five consecutive R5 locks in each of two on captures and cleared in between; user's apparent second dropout matched whole-contact blinking in the trace. Latest build keeps details steady and blinks only DETECTED; live final display/off-on validation pending. Initial post-flash zeroing learned 5806; repeated calibration after user confirmed R5 off. Logs in Documents/RFWR/_local/performance-2026-12-04. See docs/performance-validation.md for limits. No new GitHub push.

## End of bench session - December 4, 2026

User requested stopping for tonight. Do not assume flash-mode readiness from the unanswered prior question. Installed device remains the steady-detail app `14f16b07262a9c40bebde9e7484762d9024b132fad20a05069a2816da8360be7`; user confirmed that presentation worked. A later source/build correction prioritizes confirmed external candidates over learned self-emissions and directs the extra confirmation window accordingly. It passes all five host regression harnesses and builds (0x1403f0 bytes), but is NOT FLASHED. Latest pending build is quad/build-nicemcu/fpv_scout.bin; see local session-handoff.json for its hash. Resume by checking hardware/port, keeping R5 off for flash and calibration, then on/off/replug tests. No GitHub push. Full scan remains about 6.5 seconds, no instant detection/clearing claim. Last steady-contact-on.log shows 5740 self-emission competing with R5, the reason for the pending correction. All logs and recovery backup remain local under Documents/RFWR/_local/performance-2026-12-04.
