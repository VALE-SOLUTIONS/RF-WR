# RF-WR quad: hookup and plan

How the XIAO ESP32-C5 running the `quad/` firmware connects on an analog and a digital quad, and what is still left to do. The firmware and its build are described in the [README](../README.md#rf-wr-quad-warnings-in-the-betaflight-osd-experimental).

## How it works

The XIAO only talks to the flight controller. It never connects to the VTX.

1. The XIAO scans (analog video, digital video, control links, Remote ID).
2. It writes four short text lines to the FC over MSP (`MSP2_SET_TEXT`, Betaflight's Custom message 1–4, 16 characters each).
3. Betaflight treats those lines as normal OSD elements and draws them with whatever OSD system the quad already has.
4. Every 2 s the XIAO asks the FC for its VTX frequency (`MSP_VTX_CONFIG`), so it can skip your own video link and warn when another signal overlaps it.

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
- **Own channel, button-set VTX:** set the band and channel in Betaflight to match the VTX. The XIAO should read that frequency, but this is untested.
- **No frequency:** line 1 shows `RWR CLEAR NOVTX` and overlap warnings are off.

## Digital VTX (DJI O3/O4, Walksnail, HDZero)

```
FC ──UART A: MSP DisplayPort──► Digital VTX (draws the OSD)
 ▲
 └──UART B: plain MSP──── XIAO
```

- **OSD:** the digital VTX draws the OSD itself. The FC sends it the elements over MSP DisplayPort on the VTX's UART. Custom messages are ordinary elements, so they come through that path too.
- **Separate UART:** the XIAO needs its own free UART. It cannot share the VTX's DisplayPort UART. A typical build already uses UARTs for the receiver, the VTX and maybe GPS, so check that one is left.
- **Own channel:** this only works if the VTX reports its channel to Betaflight. HDZero and Walksnail can, through Betaflight's VTX control. DJI O3/O4 probably do not, so expect `NOVTX` and no overlap warning until a manual own channel exists (see the plan below).

## UART budget

| Function | Analog quad | Digital quad |
|---|---|---|
| Receiver (ELRS, CRSF) | 1 UART | 1 UART |
| VTX | SmartAudio/Tramp, 1 UART (optional) | MSP DisplayPort, 1 UART |
| RF-WR XIAO | 1 UART (MSP) | 1 UART (MSP) |
| GPS | 1 UART (optional) | 1 UART (optional) |

## Known problems

- **Own digital link reported as a contact:** the own-VTX skip only covers ±10 MHz around the reported frequency. A digital link is 20–40 MHz wide and sits inches from the C5, so line 3 will likely show your own link (for example `DIG O4 5795`).
- **Desensing on 5.8 GHz:** your own VTX, analog or digital, transmits close to the C5 antenna and will make it less sensitive across 5.8 GHz. How much is unmeasured. Keep the antennas as far apart as the frame allows.
- **Scan time:** the C5 has one radio. A full analog, digital, control and Remote ID pass takes about 8 s on the bench.

## Plan

1. **Wider own-link skip on digital quads.** When the own link is digital, skip the link's full width (about 40 MHz) instead of ±10 MHz, for both the analog sweep and the digital probe.
2. **Manual own channel.** A setting on the XIAO (stored in NVS, set from the USB console) for quads whose VTX does not report a frequency, such as DJI O3/O4 or button-set analog VTXs. It also says whether the own link is analog or digital, which the wider skip in step 1 needs.
3. **Bench test on a real FC.** Confirm the four messages show in the OSD, survive an FC reboot, and that line 1 changes from `NOVTX` to `RWR CLEAR` once the FC reports the VTX frequency.
4. **Analog quad test.** Check `MSP_VTX_CONFIG` with SmartAudio wired and with a button-set VTX plus manual band and channel.
5. **Digital quad test.** Run DisplayPort and the XIAO on separate UARTs. Check whether the own link still shows on line 3 after steps 1 and 2.
6. **Desense measurement.** With the quad's VTX on and off, compare what the XIAO detects from a second transmitter at a fixed distance. Try antenna spacing and orientation.
7. **First flight.** Fly with a known second transmitter on the field and log the USB console (`RWR OSD` lines) alongside the DVR.

Status: the firmware is verified on the bench only (self-check, OSD line output, about 8 s per pass with 0 errors). Steps 3–7 have not been done.
