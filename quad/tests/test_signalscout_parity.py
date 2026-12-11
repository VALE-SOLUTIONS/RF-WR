"""RF-WR's detection mirrors SignalScout 1.25.0 (VALE-SOLUTIONS/SignalScout firmware-src).

Gate: runs the real scout_rf_probe() from cyd_ui.h on the host with stubbed RF, and checks
SignalScout's digital rules plus RF-WR's zeroing applied the SignalScout way.
Parity: with SIGNALSCOUT_SRC pointing at a SignalScout checkout's firmware-src, the shared
detection files must be byte-identical.
"""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

from tests.rust_core import link_args

ROOT = Path(__file__).resolve().parents[1]
CC = os.environ.get("SCOUT_TEST_CC") or shutil.which("cc")
SIGNALSCOUT = os.environ.get("SIGNALSCOUT_SRC")
FAMILY = "main/families/c5_c6_c61"
# Files copied verbatim from SignalScout; RF-WR changes go elsewhere (scout_quad.h, CONFIG_SCOUT_QUAD blocks).
IDENTICAL = [
    f"{FAMILY}/scout_digital.h", f"{FAMILY}/scout_video.h", f"{FAMILY}/fpv_detect.h",
    "rust-scout/src/remote_id.rs", "rust-scout/src/digital.rs", "rust-scout/src/composite.rs",
    "tests/scout/test_digital.c", "tests/scout/test_remote_id.c",
]


def run_c(test, source):
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        unit, binary = folder / "test.c", folder / "test.exe"
        unit.write_text(source, encoding="utf-8")
        command = [CC] + (["cc"] if Path(CC).stem == "zig" else [])
        compiled = subprocess.run(command + ["-std=c11", "-O2", "-UNDEBUG", f"-I{ROOT / FAMILY}", str(unit), "-o", str(binary)] + link_args(),
                                  capture_output=True, text=True)
        test.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
        run = subprocess.run([str(binary)], capture_output=True, text=True)
        test.assertEqual(run.returncode, 0, run.stdout + run.stderr)


class SignalScoutParity(unittest.TestCase):
    @unittest.skipUnless(CC, "Set SCOUT_TEST_CC to a host C compiler")
    def test_digital_probe_follows_signalscout(self):
        ui = (ROOT / FAMILY / "cyd_ui.h").read_text(encoding="utf-8")
        quad = (ROOT / FAMILY / "scout_quad.h").read_text(encoding="utf-8")
        start = ui.index("static void scout_rf_probe(")
        probe = ui[start:ui.index("\n}\n", start) + 3]
        zero = quad[quad.index("#define QUAD_ZERO_US"):quad.index("static void quad_selftest(")]
        harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "scout_digital.h"
#define CONFIG_SCOUT_QUAD 1
#define FPV_SAMPLES 16380
#define SCOUT_ALL_ANALOG_AGE_US 16000000LL
enum { SCOUT_MENU, SCOUT_SCAN_PAGE, SCOUT_SIGNAL_CAL };
enum { SCOUT_CAL_DIGITAL = 2 };
enum { SCOUT_CAL_CHECK = 3 };
enum { FPV_SCAN };
static int64_t clock_us = 100000000;
static int64_t esp_timer_get_time(void) { return clock_us; }
static unsigned quad_distance(unsigned a, unsigned b) { return (unsigned)abs((int)a - (int)b); }
""" + zero + r"""
static int16_t spec_bins[256];
static uint32_t DUMP_BUF[FPV_SAMPLES];
static unsigned frequency_mhz;
static bool rx_ready;
static scout_rf_shape_t next_shape;
static unsigned target_mhz;   /* the emitter stays put while the receiver retunes */
static uint32_t timing, profiles_seen;
static bool analog_sync;
static const struct { const char *name; unsigned mhz; } scout_channels[] = {{"R5", 5806}, {"F1", 5740}};
static struct {
    unsigned page, channel, candidate_count;
    bool manual, comparing;
    struct { unsigned mode; } scan;
    struct { unsigned tool, stage; int16_t quiet_plot[1]; } cal;
    int16_t spectrum_work[1];
    struct { unsigned analog_channel; int64_t analog_at; scout_rf_track_t digital; } all;
    scout_rf_track_t digital;
} scout;
static void scout_rf_shape(const int16_t *bins, scout_rf_shape_t *shape) {
    (void)bins; *shape = next_shape; shape->offset_khz = ((int)target_mhz - (int)frequency_mhz) * 1000;
}
static uint32_t scout_rf_timing(const uint32_t *s, size_t n, uint32_t profiles, scout_rf_quality_t *q) {
    (void)s; (void)n; (void)q; profiles_seen = profiles; return timing & profiles;
}
static void prepare_rx(void) {}
static int spec_compute(int a, int b, int c, int16_t *bins, uint32_t *elapsed) { (void)a; (void)b; (void)c; (void)bins; *elapsed = 0; return 0; }
static int fast_capture(unsigned n, unsigned k, uint32_t *elapsed) { (void)n; (void)k; *elapsed = 0; return 0; }
static bool scout_cal_analog_sync(unsigned mhz) { (void)mhz; return analog_sync; }
static bool scout_cal_peak_rise(const int16_t *a, const int16_t *b, int lo, int hi) { (void)a; (void)b; (void)lo; (void)hi; return true; }
static int scout_frequency_x(int khz) { return khz; }
#define scout_current_channel() scout_channels[0]
static bool quad_skip_digital(unsigned mhz) { return abs((int)mhz - 5880) <= 10; }
""" + probe + r"""
static scout_rf_hit_t probe(unsigned mhz, uint32_t width, uint32_t contrast, uint32_t match) {
    scout.all.digital.best = (scout_rf_hit_t){0};
    next_shape = (scout_rf_shape_t){0, width, contrast};
    frequency_mhz = target_mhz = mhz;
    timing = match;
    scout_rf_probe(mhz);
    return scout.all.digital.best;
}
int main(void) {
    quad_zero.until = 0;
    /* DJI-like link: 15 kHz OFDM is tried with O4 from 5725 to 5850 MHz and names SCOUT_RF_DJI. */
    scout_rf_hit_t hit = probe(5790, 10000, 2000, SCOUT_TIMING_DJI_15);
    assert(hit.kind == SCOUT_RF_DJI && hit.mhz == 5790);
    assert(profiles_seen == (SCOUT_TIMING_O4 | SCOUT_TIMING_DJI_15));
    assert(probe(5790, 10000, 2000, SCOUT_TIMING_O4).kind == SCOUT_RF_O4);
    assert(probe(5700, 18000, 2000, SCOUT_TIMING_DJI_15 | SCOUT_TIMING_AVATAR).kind == SCOUT_RF_AVATAR);  /* below 5725: no DJI */
    /* Analog video on a recently locked channel is not reported as digital (within 25 MHz). */
    scout.all.analog_channel = 0; scout.all.analog_at = clock_us - 1000000;
    assert(probe(5831, 10000, 2000, SCOUT_TIMING_O4).kind == 0);
    assert(probe(5832, 10000, 2000, SCOUT_TIMING_O4).kind == SCOUT_RF_O4);
    scout.all.analog_at = clock_us - SCOUT_ALL_ANALOG_AGE_US;   /* an old lock no longer hides it */
    assert(probe(5806, 10000, 2000, SCOUT_TIMING_O4).kind == SCOUT_RF_O4);
    scout.all.analog_at = 0;
    /* An unconfirmed wideband hit that carries analog sync is dropped outside calibration too. */
    analog_sync = true;
    assert(probe(5790, 10000, 2000, 0).kind == 0);
    assert(probe(5790, 10000, 2000, SCOUT_TIMING_O4).kind == SCOUT_RF_O4);   /* a confirmed family stays */
    analog_sync = false;
    assert(probe(5790, 10000, 2000, 0).kind == SCOUT_RF_UNKNOWN);
    /* The own link stays skipped. */
    assert(probe(5880, 10000, 2000, SCOUT_TIMING_O4).kind == 0);
    /* SignalScout's friendly rule on RF-WR zeroing: a learned spot never fills or holds the slot. */
    quad_zero_learn(&quad_zero, 5740, 2000);
    assert(probe(5740, 10000, 2000, SCOUT_TIMING_O4).kind == 0);
    assert(probe(5740, 10000, 3500, SCOUT_TIMING_O4).kind == SCOUT_RF_O4);  /* +15 dB breaks through */
    scout.all.digital.best = (scout_rf_hit_t){5740, 10000, 2600, SCOUT_RF_O4};
    next_shape = (scout_rf_shape_t){0, 10000, 900}; timing = 0;
    frequency_mhz = target_mhz = 5800;
    scout_rf_probe(5800);   /* weaker and unnamed, yet replaces the masked self-emission */
    assert(scout.all.digital.best.mhz == 5800 && scout.all.digital.best.kind == SCOUT_RF_UNKNOWN);
    quad_zero.until = clock_us + 1;   /* while zeroing nothing is filtered, so quad_step() learns it */
    assert(probe(5740, 10000, 2000, SCOUT_TIMING_O4).kind == SCOUT_RF_O4);
    return 0;
}
"""
        run_c(self, harness)

    @unittest.skipUnless(SIGNALSCOUT, "Set SIGNALSCOUT_SRC to SignalScout's firmware-src")
    def test_shared_files_match_signalscout(self):
        source = Path(SIGNALSCOUT)
        for name in IDENTICAL:
            with self.subTest(name=name):
                self.assertEqual((ROOT / name).read_bytes(), (source / name).read_bytes(), name)


if __name__ == "__main__":
    unittest.main()
