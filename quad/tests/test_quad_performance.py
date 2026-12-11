"""Run the actual quad blink/timing helpers on the host, without RF hardware."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CC = os.environ.get("SCOUT_TEST_CC") or shutil.which("cc")

class QuadPerformance(unittest.TestCase):
    @unittest.skipUnless(CC, "Set SCOUT_TEST_CC to a host C compiler")
    def test_contact_onset_and_timing(self):
        source = (ROOT / "main/families/c5_c6_c61/scout_quad.h").read_text(encoding="utf-8")
        own = source[source.index("typedef struct { uint16_t mhz;"):source.index("static quad_own_t quad_fc")]
        start = source.index("typedef struct {\n    quad_own_t own;")
        view = source[start:source.index("} quad_view_t;", start) + len("} quad_view_t;")]
        start = source.index("#define QUAD_BLINK_ON_US")
        constants = source[start:source.index("static void quad_lines", start)]
        start = source.index("static void quad_line(")
        lines = source[start:source.index("/* Keep a new contact visible", start)]
        start = source.index("/* Keep a new contact visible")
        helpers = source[start:source.index("/* Startup zeroing.", start)]
        harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SCOUT_RF_O4 1
#define SCOUT_RF_AVATAR 2
#define SCOUT_RF_DJI 4
static unsigned quad_distance(unsigned a,unsigned b){return (unsigned)abs((int)a-(int)b);}
""" + own + view + "\n" + lines + helpers + r"""
int main(void) {
    char rows[4][17];
    quad_view_t active = {.own={.mhz=5880},.analog_name="R5",.analog_mhz=5806,.analog_strength=3000};
    quad_lines(&active,true,rows);
    assert(!strcmp(rows[1],"AV R5") && !strcmp(rows[2],"5806\x01" "30") && !strcmp(rows[3]," "));
    quad_lines(&active,false,rows);
    assert(!strcmp(rows[1],"AV R5") && !strcmp(rows[3],"DETECTED"));
    active.analog_name=NULL;active.analog_mhz=0;
    quad_lines(&active,false,rows);
    assert(!strcmp(rows[1]," ") && !strcmp(rows[2]," ") && !strcmp(rows[3]," "));
    quad_blink_t blink = {0};
    quad_view_t v = {.rid=1};
    assert(!quad_blink_off(&blink,&v,1250000));
    assert(!quad_blink_off(&blink,&v,2249999));
    assert(quad_blink_off(&blink,&v,2750000));
    v.rid=0;
    (void)quad_blink_off(&blink,&v,2800000);
    v.rid=1;
    assert(!quad_blink_off(&blink,&v,2800001));
    v.zeroing=true;
    (void)quad_blink_off(&blink,&v,2900000);
    assert(blink.contacts==0);
    v.zeroing=false;
    assert(!quad_blink_off(&blink,&v,2900001));
    v.rid=0;v.analog_mhz=5806;
    assert(!quad_blink_off(&blink,&v,4250000));
    assert(quad_blink_off(&blink,&v,5750000));
    v.analog_mhz=5732;
    assert(!quad_blink_off(&blink,&v,5750001));
    quad_perf_phase(0,0,100);
    quad_perf_phase(0,1,1100);
    quad_perf_phase(1,2,3100);
    quad_perf_phase(2,3,6100);
    quad_perf_phase(3,0,10100);
    assert(quad_perf.phase_last[0]==1000 && quad_perf.phase_last[3]==4000);
    assert(quad_perf.cycles==1 && quad_perf.cycle_last==10000 && quad_perf.cycle_max==10000);
    quad_perf_ui(100);quad_perf_ui(350);quad_perf_ui(400);
    assert(quad_perf.ui_gap_max==250);
}
"""
        with tempfile.TemporaryDirectory() as folder:
            folder=Path(folder)
            unit=folder/"test.c"
            binary=folder/"test.exe"
            unit.write_text(harness,encoding="utf-8")
            command=[CC]+(["cc"] if Path(CC).stem=="zig" else [])
            compiled = subprocess.run(command+["-std=c11","-O2","-UNDEBUG",str(unit),"-o",str(binary)],capture_output=True,text=True)
            self.assertEqual(compiled.returncode,0,compiled.stdout+compiled.stderr)
            subprocess.run([str(binary)],check=True,capture_output=True)

if __name__ == "__main__":
    unittest.main()
