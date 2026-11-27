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

Development priorities are to refine the cockpit UX, define an observation feed from Scout, measure scan timing and false alerts on hardware, and integrate the display into fpvOS. There is currently no hardware input, radar detection, direction finding, automatic channel switching, or frequency hopping.

## Attribution and license

RF-WR is maintained by **Vale Remote Solutions** and is licensed under **GPL-3.0-only**. It derives from [FPV Scout](https://github.com/VALE-SOLUTIONS/FPV-Scout); see [NOTICE](NOTICE) and [LICENSE](LICENSE). This repository contains the simulator and RF-WR prototype, not the Scout hardware firmware or fpvOS binaries. It is an independent project, not an official Caddx or fpvOS release.
