# RF-WR

**RF Warning Receiver** — an experimental RF awareness OSD with an F/A-18-inspired HUD, built from the FPV Scout offline simulator.

Current version: **0.1.0 prototype**. All observations and flight data are simulated. Hardware integration and frequency hopping are future research, not implemented features.

![RF-WR cockpit preview](docs/preview.png)

## Try it

Download this repository and open **[dist/RF-WR.html](dist/RF-WR.html)** in desktop Chrome or Edge. The file runs offline, makes no HTTP requests, and needs no installation or connected radio. GitHub's file viewer shows the source; download the HTML to run it.

- **Busy spectrum:** acquire analog, digital candidate, control candidate, Remote ID, and unknown contacts.
- **Channel overlap:** show an amber caution when assumed occupied bandwidth overlaps the configured video band.
- **Own link only:** test manual own-link suppression.
- **Quiet band:** watch contacts age and disappear while the scanner remains live.
- **Pause scanner feed:** test stale-data warnings and recovery.
- Select contacts on the scope or list. Use **Focus**, optional **Audio**, and **Acknowledge** to explore cockpit behavior.
- Switch to **Original Scout simulator** for the inherited CYD interface and bench tools.

The circular scope uses **frequency sectors and relative simulated strength**. It does not show emitter bearing or physical range. Own tags are manual; classifications are hypotheses, not authenticated identities. A contact can combine multiple emitters, and overlap does not establish interference.

## XIAO ESP32-C5 scanner (experimental)

`firmware/` is an ESP-IDF v6.0.2 app for the Seeed XIAO ESP32-C5. It listens passively (it never transmits) on 41 Wi-Fi channels across 2.4 GHz and 5 GHz, including 5.8 GHz up to channel 177 / 5885 MHz. It stays 50 ms on each channel, so one sweep takes about 2 s. For each channel it prints one `RWR [...]` JSON line on the USB console:

- **Wi-Fi activity** (`unknown`): the frame count and the strongest RSSI during the dwell.
- **Remote ID beacon** (`rid`): ASTM F3411 vendor IEs in Wi-Fi beacons, with the Basic ID decoded when present. It is unauthenticated.

```sh
idf.py -C firmware set-target esp32c5 build flash
```

In `dist/RF-WR.html`, press **Connect C5** and pick the XIAO's port to swap the simulated feed for the live one. This bench scanner only sees 802.11 frames. For analog, digital, control-link and Bluetooth Remote ID detection, use the quad build below.

## RF-WR quad: warnings in the Betaflight OSD (experimental)

`quad/` is the [FPV Scout](https://github.com/VALE-SOLUTIONS/FPV-Scout) firmware (`espsoup/` at `fc0ea99`), built headless for a XIAO ESP32-C5 mounted on the quad. It runs Scout's all-signal scan and writes the results to Betaflight's four **Custom message** OSD elements over MSP, so they show in the pilot's existing OSD. The scan is the same one the CYD's main menu runs: analog video sweep and lock, DJI O4 / Avatar / unknown digital, ELRS and DJI-like control links, and Remote ID over Wi-Fi beacon, NAN and BLE. Nothing transmits except the MSP UART.

The four messages form a small **RFWR block** at column 22, rows 3–6: a 7-character strip right of Betaflight's horizon sidebar, which sits at column 21, rows 3–9 in its default position. (Column 0, left of the other bar, is cut off by overscan on analog.)

- After power-up: `RFWR`, `ZEROING` and a 20-second countdown (two scan passes).
- Then line 1 reads `RFWR ON` (`NOVTX` under it when the own channel is unknown).
- A contact blinks slowly (1 s on, 0.5 s off) on lines 2–3, with `DETECTED` on line 4. Each frequency gets one name, by band order Raceband, Fatshark, A, B, E (so 5805 and 5806 both read `R5 5806`). A video contact is `AV R3` (or `DV O4`/`WS`/`?`), then the frequency with Betaflight's RSSI glyph and dB over the noise floor, e.g. `5732⏉21` (not dBm: the C5 isn't calibrated). Without video, `RC ELRS`/`RC DJI`/`RC 2` and `RID 2` (Remote ID reports, not aircraft) take one line each. What doesn't fit is dropped. `DETECTED` is 8 characters and runs into column 29.

Preview it in `tools/analog-osd-simulator.html` (version 3); with a C5 on USB, **Connect C5 (live)** shows the real lines without an FC.

**Startup zeroing:** for the first 20 s after power-up the OSD shows `ZEROING` while the C5 learns what your own quad emits: your VTX's spurious copies on other channels and your own ELRS. After that, hits near a learned frequency stay hidden unless they get 10 dB stronger, and control links seen while zeroing stay hidden. Power up with your own VTX and radio on and nobody else's gear running. `RWR ZERO` on the USB console zeros again; a new VTX channel from the FC does too.

Every two seconds the C5 reads the FC's VTX frequency and type (`MSP_VTX_CONFIG`), or you can set the own link by hand on the USB console (`RWR OWN 5806 A`, `RWR OWN 5795 D`). Detections on your own link are skipped, using a wider skip for digital links. Without a VTX frequency the block shows `NOVTX` and your own channel isn't skipped. See [Own link](docs/quad-hookup.md#own-link).

See [docs/quad-hookup.md](docs/quad-hookup.md) for analog and digital VTX hookup, the UART budget, known problems and the plan.

**Wiring:** XIAO D6 (GPIO11, TX) to an FC UART RX pad, D7 (GPIO12, RX) to that UART's TX pad, plus GND and 5 V. Leave D0, D1, D8, D9 and D10 unconnected: the radio capture drives them as outputs.

**Betaflight 4.5 or later:** in the Ports tab, enable **MSP** on that UART at 115200. In the OSD tab, place **Custom message 1–4**. The messages live in FC RAM and are never saved; the C5 re-sends them every 2 s.

```powershell
$env:RUSTUP_TOOLCHAIN = '1.100.0'   # plus: rustup target add riscv32imac-unknown-none-elf
idf.py -C quad -B quad/build-quad -DIDF_TARGET=esp32c5 "-DSDKCONFIG=quad/build-quad/sdkconfig" "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.esp32c5;sdkconfig.defaults.cyd-c5;sdkconfig.defaults.quad" build flash
```

The USB console prints `RWR quad selftest OK` at boot and an `RWR OSD n "..."` line whenever a message changes. That makes it a bench check without an FC.

**Limits:** these results are hypotheses, the same as on the CYD. The C5 has one radio, so a full analog, digital, control and Remote ID cycle takes about 8 s (bench: 23 passes in about 3 minutes, 0 errors). Send `SCOUT?` on the USB console to see the current phase and pass count. Your own VTX transmits close to the C5's antenna and will desensitise it on 5.8 GHz. How much is unmeasured, so separate the antennas as far as the frame allows. This build has not yet flown or been tested against a real FC.

## Development

Python 3 and Node.js 18+ are sufficient for the build and model checks. No third-party packages are required.

```sh
python scripts/build.py
node tests/model.test.cjs
```

The builder assembles the vendored Scout simulator and editable RF-WR sources into the checked-in standalone HTML. Rebuild `dist/RF-WR.html` whenever changing `src/`.

For the browser checks, install Google Chrome and run:

```sh
node tests/browser.test.mjs
```

Set `CHROME_PATH` if Chrome is installed elsewhere. Tests use an isolated headless profile and save screenshots/results under `.test-output/`, which is ignored by Git. Windows Chrome is verified; other platforms have not been tested.

## Source layout

| Path | Purpose |
|---|---|
| `src/rwr-model.js` | Contact confirmation, overlap, acknowledgment, freshness, aging and expiry |
| `src/rwr-ui.js` | Simulated observations, scope, selection, controls and tones |
| `src/rwr.css` / `src/rwr-markup.html` | Cockpit layout and HUD |
| `vendor/FPV-Scout-Offline-Simulator.html` | Unmodified upstream simulator snapshot |
| `scripts/build.py` | Standalone HTML assembly |
| `tests/` | Model and browser behavior checks |
| `dist/RF-WR.html` | Ready-to-run offline prototype |

## Validation and next steps

Local model and Chrome checks cover contact confirmation, own filtering, warnings, acknowledgment, data staleness, aging/expiry, scope and list selection, audio synthesis, Focus, inherited analog scanning/settings, mobile layout, and offline behavior. Audio generation is checked; physical speaker output is not.

Development priorities are to refine the cockpit UX, define an observation feed from Scout, measure scan timing and false alerts on hardware, and integrate the display into fpvOS. The only hardware input is the XIAO C5 Wi-Fi scanner above; there is no radar detection, direction finding, automatic channel switching, or frequency hopping.

## Attribution and license

RF-WR is maintained by **Vale Remote Solutions** and is licensed under **GPL-3.0-only**.

`quad/` contains the FPV Scout firmware source with its notices retained (see [quad/SOURCES-FPV-Scout.md](quad/SOURCES-FPV-Scout.md), [quad/LICENSE](quad/LICENSE), [quad/NOTICE](quad/NOTICE)). The radio backend, FFT and capture engine derive from [ESPsoup](https://github.com/pit711/espsoup-firmware) by Peter Holzhauser and contributors, based on [ESPARGOS ESP-SDR](https://github.com/ESPARGOS/esp-sdr) (GPL-3.0-or-later). The analog video detection adapts **C5VRX by Twotoz and the C5VRX contributors** (upstream commit `8b60fef0f43f43a5305d941568c5975386867fc0`): [canonical source](https://github.com/Twotoz/C5VRX), [official website and Discord invite](https://twotoz.github.io/C5VRX/). This derivative is not an official C5VRX release; see [the C5VRX branding terms](quad/licenses/C5VRX-branding.md). RF-WR's changes are the headless display stubs (`quad/components/cyd_c5/cyd_quad.c`), the MSP/OSD layer (`quad/main/families/c5_c6_c61/scout_quad.h`) and the `CONFIG_SCOUT_QUAD` hooks in `cyd_ui.h`. It derives from [FPV Scout](https://github.com/VALE-SOLUTIONS/FPV-Scout); see [NOTICE](NOTICE) and [LICENSE](LICENSE). This repository contains the simulator and RF-WR prototype, not the Scout hardware firmware or fpvOS binaries. It is an independent project, not an official Caddx or fpvOS release.
