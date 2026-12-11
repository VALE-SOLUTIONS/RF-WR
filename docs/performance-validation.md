# RF-WR headless performance bench - December 4, 2026

Installed locally on the NiceMCU ESP32-C5HF4 Mini (4 MB flash, no PSRAM), feeding the NeutronRC AT32F435 Mini AIO running Betaflight 2026.6.2. The FC was disarmed before and after. User confirmed `RFWR ON` in the goggles. No FC configuration was changed.

## Changes

- Preserve SignalScout's scan order, dwell times, confirmation thresholds and own-link rules.
- 2026-12-11: digital and Remote ID detection updated to SignalScout 1.25.0 (see AGENTS.md); scan order, dwell times and zeroing unchanged.
- Omit main-menu LCD rendering in the headless build; preserve `last_draw`/`dirty` bookkeeping.
- Hold a new/changed contact set visibly on for one second before normal blinking.
- Keep active RID presence separate from the existing 30-second sighting history. Clear only after a completed appropriate transport/channel listening window without a fresh report.
- Add on-demand `RWR PERF?` diagnostics: phase/cycle durations, maximum UI servicing gap, minimum internal free heap and RID live/history counts. UI gap is not RF detection latency.

## Checks and measurements

- Firmware build and flash verification passed; only the application partition was written, preserving settings and bootloader.
- RID presence/history regression, actual warning blink/timing helper tests and existing HUD model checks passed. Boot self-tests ran before normal operation.
- Two console captures totaled 135 seconds; the final counter reported 31 completed cycles since boot.
- Sampled cycle median: 6.368 s; maximum since boot: 6.427 s.
- Reported capture errors: 0.
- Lowest reported internal free heap: 42464 bytes. The later stability capture retained this minimum without a continuing downward trend.
- Maximum observed UI servicing gap: 69.02 ms.
- FC VTX reads remained 5880 MHz; OSD positions remained 14454/14486/14518/14550.

The previous firmware's analog-lock intervals in the baseline capture were approximately 6.36-6.37 s. The optimized firmware has similar full-cycle timing; these are different measurements and do not establish a whole-cycle speedup. Dedicated radio listening dominates the cycle. No field identification-accuracy improvement is claimed.

## Limits and recovery

The user deferred live RID transmitter on/off testing. Fast onset/clearing is covered by source-level regression tests, but actual RF behavior and packet-loss tolerance remain to be checked. At this initial checkpoint, analog/control age rules and digital confirmation rules were unchanged; later analog changes are recorded below. No flight or long-duration environmental test was performed.

A complete 4 MB pre-update flash image and before/after logs are stored locally under `Documents/RFWR/_local/performance-2026-12-04/`; do not publish the flash backup because it contains device settings.

Installed app SHA-256: `efc7018cf210535f5a60f6c7734f6209f3167ea5585fa690f6d15e998a561006`.

Backup SHA-256: `72e39130400d0985c2020cddad8f0f684879942577fa85cc06712c8ea27c3be7`.

Reproduce the host blink/timing test with `python -m unittest discover -s quad/tests -p test_quad_performance.py -v` after setting `SCOUT_TEST_CC` to a host C compiler (or zig.exe). The RID state test is `quad/tests/scout/test_rid_presence.c` and requires only a host C compiler.

## Analog follow-up - December 4, 2026

The reported analog failure had three contributing observations. The C5 was initially in ROM download mode. After restarting the application it reported R5/5806, but late FC VTX information triggered fresh zeroing while R5 was on; 5806 was then learned as background and hidden. Separately, a source-level regression reproduced learned/masked analog candidates consuming the three-slot shortlist ahead of an external VTX.

The analog fix excludes already-suppressed candidates before shortlist ranking, measuring contrast only on learned frequencies. The existing +15 dB breakthrough, own-channel skip, sync criteria and RID behavior remain. The corrected firmware was built, written to the app partition and hash-verified. Background learning was repeated with the test R5 off. With R5 subsequently on, logs repeatedly show `AV R5`, `5806` and `DETECTED`, with zero capture errors. Hardware receive traces can lock adjacent 5805/5809 channels; the existing display normalization consistently shows R5/5806.

Test correction: the Zig host compiler defines NDEBUG at -O2. Earlier host passes did not establish assertion outcomes. Both Python C harnesses now pass -UNDEBUG explicitly; the RID C test also undefines NDEBUG before including assert.h. With checks enabled, the original shortlist test fails and the corrected code passes. Blink/timing and RID state regressions also pass with assertions enabled. The device firmware independently has CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE=y.

The calibration limitation remains: external transmitters running during ZEROING are learned. Wait for the final RFWR ON after any own-channel update before enabling a test transmitter. This bench result does not establish range or detection accuracy across all channels and power levels.

Analog-fixed app SHA-256: `c6421af0d158b39412b4e2237d59b9d814e588c7897307cd926cc6a09aec90d1`.

## Analog confirmation and display follow-up

Further live failures were traced to missing vertical-sync evidence in short capture windows. The hardware-gain path now gets one fixed-gain retry when evidence is weak. The strongest shortlisted candidate with enough horizontal evidence but no vertical confirmation gets at most 64 captures / 150 ms at bounded fixed gain; gain is restored on all exits. Existing horizontal-plus-vertical confirmation criteria remain unchanged. The winning channel is retuned before measuring strength. A completed analog pass with no confirmed candidate clears the cached analog result instead of waiting for its old 16-second fallback expiry; partial passes do not clear it.

Assertion-enabled host regressions cover gain restore/retry, shortlist filtering, strict vertical confirmation and capture/time bounds, empty-pass clearing, timing and OSD visibility. Four Python harness tests pass. The initial five successful R5 confirmations over 35 seconds are in `analog-verification-fix-on1.log`; the off test stayed clear in `analog-verification-fix-off.log`. After replug, the user reported return under two seconds, then a dropout. The 30-second `analog-verification-fix-on2.log` shows five consecutive successful confirmations and no missing analog status; the OSD blanks matched its intentional half-second blink. These captures reported zero capture errors. They do not establish exact unplug latency or indefinite stability.

The next build therefore keeps contact/channel/strength rows steady and blinks only DETECTED. A regression checks visibility during blink-off and clearing when no contact exists. App partition installation was hash-verified on the identified NiceMCU C5 on COM37. App SHA-256: `14f16b07262a9c40bebde9e7484762d9024b132fad20a05069a2816da8360be7`. Device display and unplug/replug validation of this final presentation change is pending. Background calibration initially learned 5806 again; it was repeated after the user confirmed the test VTX off. No source changes have been pushed.

The user confirmed the steady-detail presentation worked, but return took longer. `steady-contact-on.log` revealed a second selection issue: a learned 5740 MHz self-emission repeatedly beat a fully confirmed R5 candidate on horizontal quality, and was then hidden (or briefly exceeded the learned +15 dB threshold). Candidate selection now prioritizes confirmed candidates outside learned background, while retaining learned-frequency breakthrough when no external candidate confirms. The extra confirmation budget likewise goes to the strongest candidate outside learned background first. Cleaner-adjacent-channel selection respects the same priority. Five assertion-enabled host harnesses pass, including the reproduced selection case, original quality ordering, breakthrough fallback and calibration behavior. NiceMCU build succeeds. Installation and final RF validation of this selection change are pending.
