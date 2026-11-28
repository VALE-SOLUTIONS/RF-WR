# RF-WR quad: hookup and plan

How the XIAO ESP32-C5 running the `quad/` firmware connects on an analog and a digital quad, and what is still left to do. The firmware and its build are described in the [README](../README.md#rf-wr-quad-warnings-in-the-betaflight-osd-experimental).

## How it works

The XIAO only talks to the flight controller. It never connects to the VTX.

1. The XIAO scans (analog video, digital video, control links, Remote ID).
2. It writes four short text lines to the FC over MSP (`MSP2_SET_TEXT`, Betaflight's Custom message 1–4, 16 characters each).
3. Betaflight treats those lines as normal OSD elements and draws them with whatever OSD system the quad already has.
4. Every 2 s the XIAO asks the FC for its VTX frequency and type (`MSP_VTX_CONFIG`), so it can skip your own video link and warn when another signal overlaps it. A manual own link, set once from the USB console, overrides the FC (see [Own link](#own-link)).

The firmware and the XIAO wiring are the same on every quad. Only the FC setup differs.

## XIAO wiring (all quads)

| XIAO | FC |
|---|---|
| D6 (GPIO11, TX) | RX pad of a free UART |
| D7 (GPIO12, RX) | TX pad of the same UART |
| 5V | 5V pad |
| GND | GND |

Leave D0, D1, D8, D9 and D10 unconnected: the radio capture drives them as outputs.

**Betaflight 4.5 or later:**

- **Ports tab:** enable **MSP** on that UART at 115200.
- **OSD tab:** place **Custom message 1–4**. They have no CLI position settings, so place them in the Configurator.

The messages live in FC RAM and are never saved. The XIAO re-sends them every 2 s, so they come back after an FC reboot.

## Analog VTX

```
Camera ──video──► FC (AT7456E OSD chip) ──video + OSD──► Analog VTX
                    ▲        │
       XIAO ──MSP───┘        └──SmartAudio / Tramp──► VTX control
```

- **OSD:** the FC's OSD chip overlays the text onto the camera picture before it reaches the VTX. Custom messages draw the same way as battery voltage or the timer.
- **Own channel, VTX control wired:** connect the VTX's SmartAudio or Tramp wire to its own FC UART. Betaflight then knows the band and channel.
- **Own channel, button-set VTX:** either set the band and channel in Betaflight to match the VTX (untested), or set it on the XIAO: `RWR OWN <mhz> A`.
- **No frequency:** line 1 shows `RWR CLEAR NOVTX` and overlap warnings are off.

## Digital VTX (DJI O3/O4, Walksnail, HDZero)

```
FC ──UART A: MSP DisplayPort──► Digital VTX (draws the OSD)
 ▲
 └──UART B: plain MSP──── XIAO
```

- **OSD:** the digital VTX draws the OSD itself. The FC sends it the elements over MSP DisplayPort on the VTX's UART. Custom messages are ordinary elements, so they come through that path too.
- **Separate UART:** the XIAO needs its own free UART. It cannot share the VTX's DisplayPort UART. A typical build already uses UARTs for the receiver, the VTX and maybe GPS, so check that one is left.
- **Own channel:** HDZero and Walksnail report their channel to Betaflight through VTX control, and the XIAO picks it up as a digital link. DJI O3/O4 probably do not, so set it by hand: `RWR OWN <mhz> D` (see [Own link](#own-link)).

## Own link

The XIAO needs to know your own video link: its frequency, whether it is analog or digital, and how wide it is. It uses, in order:

1. **Manual own link**, if set. It is stored on the XIAO and survives reboots.
2. **The FC's report** (`MSP_VTX_CONFIG`). Betaflight VTX type 5 (MSP: HDZero, Walksnail) counts as digital, 40 MHz wide. SmartAudio, Tramp and RTC6705 count as analog, 20 MHz wide.
3. **Nothing:** line 1 shows `RWR CLEAR NOVTX` and overlap warnings are off.

Set it on the USB console (any serial terminal at 115200, lines end with a newline):

| Command | Meaning |
|---|---|
| `RWR OWN 5806 A` | Analog own link on 5806 MHz (20 MHz wide) |
| `RWR OWN 5795 D` | Digital own link on 5795 MHz, 40 MHz wide |
| `RWR OWN 5795 D 20` | Digital own link, 20 MHz wide (10–60) |
| `RWR OWN OFF` | Clear the manual setting and use the FC again |
| `RWR OWN?` | Show `using=`, `manual=` and `fc=` |

Use the manual setting for DJI O3/O4 (the FC doesn't get their channel) and for button-set analog VTXs. Update it whenever you change channel.

What the own link does:

- **Analog sweep:** skips ±10 MHz around the own frequency, for both link types. Analog detection needs real video sync, which a digital link cannot fake, so a wider skip would only hide a real analog intruder next to your digital channel.
- **Digital probe:** skips half the own link's width (at least ±10 MHz; ±20 MHz for a 40 MHz digital link). This is the detector your own link actually trips, including an analog own VTX's FM carrier.
- **Overlap warning:** fires when a contact's band touches the own link's band, using both widths. For example, an analog contact within 30 MHz of a 40 MHz digital own link.

## UART budget

| Function | Analog quad | Digital quad |
|---|---|---|
| Receiver (ELRS, CRSF) | 1 UART | 1 UART |
| VTX | SmartAudio/Tramp, 1 UART (optional) | MSP DisplayPort, 1 UART |
| RF-WR XIAO | 1 UART (MSP) | 1 UART (MSP) |
| GPS | 1 UART (optional) | 1 UART (optional) |

## Known problems

- **Own digital link reported as a contact:** fixed in firmware by the width-aware skip, but not yet tested against a real digital VTX. If line 3 still shows your own link, widen it (`RWR OWN <mhz> D 60`) and report it.
- **Flashing:** connecting esptool to the running app can fail with "Write timeout" and leave the USB port refusing writes. Hold BOOT, tap RESET, release BOOT, then flash with `--after watchdog-reset`. A reset from the RTS line drops the C5 back into download mode.
- **Stuck after RESET:** a plain RESET can also come up in ROM download mode. The USB port accepts writes, but nothing answers and the OSD stops updating. To boot the app without touching the board, run `python -m esptool --chip esp32c5 -p COMx --before no-reset --after watchdog-reset chip-id`.
- **Desensing on 5.8 GHz:** your own VTX, analog or digital, transmits close to the C5 antenna and will make it less sensitive across 5.8 GHz. How much is unmeasured. Keep the antennas as far apart as the frame allows.
- **Scan time:** the C5 has one radio. A full analog, digital, control and Remote ID pass takes about 8 s on the bench.

## Plan

1. **Wider own-link skip on digital quads.** Done in firmware. The digital probe skips half the own link's width. The analog sweep deliberately keeps ±10 MHz (see [Own link](#own-link)). The boot self-check covers the boundaries, but it has not been tested against a real digital VTX.
2. **Manual own channel.** Done and checked on the XIAO: `RWR OWN ...` on the USB console sets, queries and rejects bad input, and OSD line 1 follows it straight away. The setting is stored in NVS, survives a reboot and overrides the FC.
3. **Bench test on a real FC.** Confirm the four messages show in the OSD, survive an FC reboot, and that line 1 changes from `NOVTX` to `RWR CLEAR` once the FC reports the VTX frequency.
4. **Analog quad test.** Check `MSP_VTX_CONFIG` with SmartAudio wired and with a button-set VTX plus manual band and channel.
5. **Digital quad test.** Run DisplayPort and the XIAO on separate UARTs. Check whether the own link still shows on line 3 after steps 1 and 2.
6. **Desense measurement.** With the quad's VTX on and off, compare what the XIAO detects from a second transmitter at a fixed distance. Try antenna spacing and orientation.
7. **First flight.** Fly with a known second transmitter on the field and log the USB console (`RWR OSD` lines) alongside the DVR.

Status: the firmware is verified on the bench only (self-check, OSD line output, about 8 s per pass with 0 errors). Steps 1–2 are in firmware; steps 3–7 have not been done.
