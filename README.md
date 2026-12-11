# RF-WR

**RF Warning Receiver**: a small ESP32-C5 board that rides on your FPV quad, listens to the airwaves around you and puts what it hears into your **Betaflight OSD**: other pilots' analog or digital video, RC links and Remote ID. It only listens; it never transmits on the radio.

**📖 [Step-by-step illustrated guide in the wiki](https://github.com/VALE-SOLUTIONS/RF-WR/wiki)**: parts, flashing, wiring, Betaflight setup, reading the OSD and troubleshooting.

Status: **experimental**. Bench-tested on a real quad (NeutronRC AT32F435 AIO, Betaflight 2026.6.2, analog video) and confirmed in goggles. Not yet flight-tested.

![RF-WR in the Betaflight OSD: zeroing at power-up, all clear, and another pilot's VTX detected](docs/img/osd-states.svg)

## What you see in the goggles

RF-WR uses Betaflight's four **Custom message** lines as a small block on the right, just past the horizon bar:

| Goggles show | Meaning |
|---|---|
| `RFWR` / `ZEROING` / `7` | Power-up: for 10 s it learns your own quad's signals so it won't warn you about yourself |
| `RFWR ON` | Running, nothing around |
| `RFWR ON` / `NOVTX` | Running, but it doesn't know your own video channel (see [Options](#options)) |
| `AV R5` / `5806⏉24` / `DETECTED` | Another **analog** VTX on R5 (5806 MHz), 24 dB above the noise floor. `DETECTED` blinks until it's gone |
| `DV O4` / `5795⏉14` | **Digital** video: `O4` DJI, `WS` Walksnail, `?` unknown |
| `RC ELRS`, `RC DJI`, `RC 2` | Another pilot's **RC link** (2 = both kinds) |
| `RID 2` | **Remote ID** broadcasts heard recently (reports, not a count of drones) |

- **⏉** is Betaflight's own RSSI antenna symbol. The number after it is dB above the noise floor: bigger means stronger or closer. It is **not dBm**, since the C5 isn't calibrated.
- Each frequency always gets the same name, picked in band order R, F, A, B, E. A VTX on 5805 or 5806 MHz always reads `R5 5806`.
- There is room for one video contact, or an RC line plus a RID line. The most urgent wins.

## In the field

![RF-WR in the field: what it hears around your quad, and the routine for every flight](docs/img/in-the-field.svg)

## What you need

| Part | Notes |
|---|---|
| **ESP32-C5 board** | NiceMCU ESP32-C5 Mini (tested) or Seeed XIAO ESP32-C5 |
| **Flight controller** | Betaflight **4.5 or later** with one free UART |
| **Analog video** | An FC with an analog OSD chip (AT7456E / MAX7456). Digital systems (MSP DisplayPort, e.g. Ascent GT PRO) are untested: see [docs/quad-hookup.md](docs/quad-hookup.md#digital-vtx-dji-o3o4-walksnail-hdzero) |
| **3 wires** (4 in the air) | TX, RX, GND, plus 5 V once it's mounted |

## Quick start

### 1. Flash the C5

**Easiest, no toolchain:** use the hosted flasher (GitHub Pages, once enabled; see [AGENTS.md](AGENTS.md)) or download `rfwr-flasher.html` from the latest [release](../../releases), open it in Chrome or Edge, pick your board, hold **BOOT**, tap **RST**, release **BOOT**, press **Flash**. It works offline and holds both boards' firmware.

**Or build it yourself.** You need [ESP-IDF v6.0.2](https://docs.espressif.com/projects/esp-idf/en/v6.0.2/esp32c5/get-started/), the Rust nightly pinned in `quad/components/rfwr_app/rust-toolchain.toml` with `rust-src`, and libclang (for `esp-idf-sys` bindings; on Windows install LLVM and point `LIBCLANG_PATH` at its `bin`). Do not set `RUSTUP_TOOLCHAIN`: it overrides the pinned nightly. For the **NiceMCU C5 Mini**:

```powershell
rustup toolchain install nightly-2026-10-01 -c rust-src -c rustfmt   # once
$env:LIBCLANG_PATH = 'C:\Program Files\LLVM\bin'          # once per shell, if libclang is not on PATH
idf.py -C quad -B quad/build-nicemcu -DIDF_TARGET=esp32c5 "-DSDKCONFIG=quad/build-nicemcu/sdkconfig" "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.esp32c5;sdkconfig.defaults.cyd-c5;sdkconfig.defaults.quad;sdkconfig.defaults.nicemcu" build
```

Then hold **BOOT**, tap **RST** and release **BOOT** to enter download mode, and flash:

```powershell
cd quad/build-nicemcu
python -m esptool --chip esp32c5 -p COM37 --before no-reset --after watchdog-reset write-flash "@flash_args"
```

Use your board's COM port. For the XIAO, use the build dir `quad/build-quad` and leave `;sdkconfig.defaults.nicemcu` off the end.

### 2. Wire it to the flight controller

Power everything off first. TX goes to RX, and RX goes to TX:

![Flight controller to XIAO ESP32-C5 or NiceMCU ESP32-C5 Mini](docs/img/wiring-fc-xiao-nicemcu.svg)

| C5 Mini header | XIAO pin | Flight controller |
|---|---|---|
| **TX** (GPIO11) | D6 | **RX** pad of a free UART |
| **RX** (GPIO12) | D7 | **TX** pad of the same UART |
| **GND** | GND | **GND** |
| 5V (vin) | 5V | **5V**, once it's on the quad |

- On the bench, power the C5 from its own USB and leave the 5 V wire off.
- XIAO: leave D0, D1, D8, D9 and D10 unconnected. The radio capture drives them.
- Example: NeutronRC AT32F435 AIO, UART2: pads **R2** and **T2** on the right edge, with **5** and **G** directly above them.

### 3. Set up Betaflight

1. **Ports tab:** turn on **Configuration/MSP** for that UART at **115200**, then save.
2. **OSD tab:** switch on **Custom message 1–4** and drag them into a column, one under the other. The recommended spot is just right of the horizon bar (column 22, rows 3–6).

Or let the script place them for you. Close the Configurator first:

```powershell
.\tools\bf-msp\osd-place.ps1 -Port COM45                    # column 22, rows 3-6
.\tools\bf-msp\osd-place.ps1 -Port COM45 -Column 1 -Row 9    # anywhere else
.\tools\bf-msp\osd-place.ps1 -Port COM45 -Hd                 # HD MSP DisplayPort OSD (Ascent, Walksnail, HDZero): column 40, rows 3-6
```

Keep every line clear of the screen edges. Analog goggles crop the outer column, so text in column 0 loses its first letter.

### 4. Power up

1. Turn on **your own radio**, then plug in the battery. Have **nobody else's** VTX or radio running.
2. Watch `ZEROING` count down from 10. RF-WR learns your VTX's stray emissions on other channels, and your ELRS link.
3. `RFWR ON` means it's watching. Anything new now appears under it, with `DETECTED` blinking below.

### 5. Check it

Turn on a second VTX on another channel. Within a scan pass (about 8 s) you should see it, e.g. `AV R5` / `5806⏉24` / `DETECTED`.

## Options

**Your own video channel** is found automatically. Betaflight reports the VTX frequency it set over SmartAudio or IRC Tramp, and RF-WR ignores anything within ±30 MHz of it. If your FC doesn't know the channel (button-set VTX, DJI, no VTX table), the OSD shows `NOVTX`. Set the channel by hand on the C5's USB console instead (any serial terminal at 115200):

| Command | Does |
|---|---|
| `RWR OWN 5806 A` | My VTX is analog on 5806 MHz (saved across reboots) |
| `RWR OWN 5795 D` | My VTX is digital on 5795 MHz |
| `RWR OWN OFF` | Forget it; use what Betaflight reports |
| `RWR OWN?` | Show which channel is in use |
| `RWR ZERO` | Zero again now (10 s) |
| `RWR ZERO?` | List the frequencies learned while zeroing |
| `SCOUT?` | Scanner status: phase, passes, errors |
| `RWR PERF?` | Scan cycle timings, free heap, Remote ID live/recent counts |

**Zeroing** runs at every power-up, and again whenever Betaflight reports a new VTX channel. Anything heard near a learned frequency stays hidden unless it comes back at least **15 dB stronger**: a quad flying right next to you still breaks through.

## Try it without a quad

Open [`tools/analog-osd-simulator.html`](tools/analog-osd-simulator.html) (also `rfwr-osd-simulator.html` in each [release](../../releases)) in Chrome or Edge. Version 3 is the flashed layout.

- **Simulated:** pick a situation (clear band, analog VTX, everything at once) and see exactly what the goggles would show, horizon bars included.
- **Live:** with the C5 on USB, press **Connect C5 (live)** to see its real OSD lines without a flight controller.

## Troubleshooting

| You see | Try |
|---|---|
| `CUSTOM_MSG1`-`4` in the goggles | Betaflight isn't getting text: check TX→RX and RX→TX, and that MSP is on for that UART |
| Text cut off at the screen edge | Move the fields one column in (`osd-place.ps1 -Column`) |
| `NOVTX` | Set your channel with `RWR OWN <mhz> A` |
| A contact that isn't there (often near your own channel) | Your own VTX's stray emissions: power-cycle to zero again with only your own gear on |
| `RC ELRS` with only your own radio on | Zeroing missed your link: turn the radio on before the battery, or send `RWR ZERO` |
| Flashing fails with "Write timeout" | The C5 is running; put it in download mode (BOOT + RST) first |
| `Access is denied` on the COM port | Another program holds it, such as the Betaflight Configurator or RGB software |

## Limits

- **Detections are best guesses**, not verified identities. One contact can be two transmitters.
- **One radio, one band at a time.** Analog, digital and RC are scanned every ~4 s pass; Remote ID listens on every 4th pass (that pass takes ~8 s), so new video and RC signals show within about 4 s and Remote ID within about 20 s.
- **Your own VTX is very close and very loud.** Signals right next to your channel stay hidden, and zeroing hides anything that happened to be on while it learned. Another pilot's ELRS is hidden once yours is learned, because ELRS hops channels.
- **Not flight-tested.** The effect of your own VTX at full power in flight is unmeasured. Keep the antennas apart.

## More in this repository

| Path | What |
|---|---|
| [`quad/`](quad/) | The firmware above (FPV Scout's scanner, built headless with `CONFIG_SCOUT_QUAD`) |
| [`docs/quad-hookup.md`](docs/quad-hookup.md) | Detailed hookup for analog and digital VTXs, UART budget, own-link rules |
| [`docs/performance-validation.md`](docs/performance-validation.md) | Bench measurements: cycle timing, heap, analog confirmation and Remote ID clearing |
| [`dist/RF-WR.html`](dist/RF-WR.html) | Offline browser HUD with an F/A-18-style scope. Download and open it in Chrome; **Connect C5** reads the bench scanner below |
| [`firmware/`](firmware/) | A small passive Wi-Fi and Remote ID bench scanner for the XIAO ESP32-C5 (`idf.py -C firmware set-target esp32c5 build flash`) |
| [`tools/bf-msp/`](tools/bf-msp/) | Betaflight MSP helper scripts (OSD placement, UART passthrough) |

### Rust port (in progress)

The firmware is moving to Rust one module at a time, on the same ESP-IDF stack, so every step stays flashable. Espressif's Wi-Fi, BLE and PHY code is closed and stays as their binaries; everything RF-WR owns becomes Rust. Status, order and rules: [`docs/rust-port.md`](docs/rust-port.md).

Each ported module is checked against the C it replaced, on the same seeded inputs:

```sh
cargo test --release --manifest-path quad/parity/Cargo.toml        # C reference vs Rust port
cargo test --manifest-path quad/rust-scout/Cargo.toml              # Rust unit tests
cd quad && python3 -m unittest $(ls tests/test_*.py | sed 's#/#.#;s#\.py$##')   # needs cargo + cc; links the Rust core
```

### Developing the browser HUD

Python 3 and Node.js 18+ are enough; no third-party packages are needed.

```sh
python scripts/build.py          # rebuild dist/RF-WR.html after changing src/
node tests/model.test.cjs
node tests/browser.test.mjs      # needs Google Chrome; set CHROME_PATH if it's elsewhere
```

## Attribution and license

RF-WR is maintained by **Vale Remote Solutions** and is licensed under **GPL-3.0-only**.

`quad/` contains the FPV Scout firmware source with its notices retained (see [quad/SOURCES-FPV-Scout.md](quad/SOURCES-FPV-Scout.md), [quad/LICENSE](quad/LICENSE), [quad/NOTICE](quad/NOTICE)). The radio backend, FFT and capture engine derive from [ESPsoup](https://github.com/pit711/espsoup-firmware) by Peter Holzhauser and contributors, based on [ESPARGOS ESP-SDR](https://github.com/ESPARGOS/esp-sdr) (GPL-3.0-or-later). The analog video detection adapts **C5VRX by Twotoz and the C5VRX contributors** (upstream commit `8b60fef0f43f43a5305d941568c5975386867fc0`): [canonical source](https://github.com/Twotoz/C5VRX), [official website and Discord invite](https://twotoz.github.io/C5VRX/). This derivative is not an official C5VRX release; see [the C5VRX branding terms](quad/licenses/C5VRX-branding.md). RF-WR's changes are the headless display stubs (`quad/components/cyd_c5/cyd_quad.c`), the MSP/OSD layer (`quad/main/families/c5_c6_c61/scout_quad.h`) and the `CONFIG_SCOUT_QUAD` hooks in `cyd_ui.h`. Digital-video and Remote ID detection mirror [SignalScout](https://github.com/VALE-SOLUTIONS/SignalScout) 1.25.0; its drone name and serial prefix lists come from [Fieldwatch](https://github.com/OffGridPete/Fieldwatch) by Off Grid Pete LLC, [MIT](quad/licenses/Fieldwatch-LICENSE.txt). It derives from [FPV Scout](https://github.com/VALE-SOLUTIONS/FPV-Scout); see [NOTICE](NOTICE) and [LICENSE](LICENSE). This repository contains the simulator and RF-WR prototype, not the Scout hardware firmware or fpvOS binaries. It is an independent project, not an official Caddx or fpvOS release.
