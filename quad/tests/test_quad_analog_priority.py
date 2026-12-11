"""Learned self-emissions must not displace a confirmed external video contact."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

from tests.rust_core import link_args
ROOT=Path(__file__).resolve().parents[1]
CC=os.environ.get("SCOUT_TEST_CC") or shutil.which("cc")
class AnalogPriority(unittest.TestCase):
    @unittest.skipUnless(CC,"Set SCOUT_TEST_CC to a host C compiler")
    def test_external_contact_before_background(self):
        ui=(ROOT/"main/families/c5_c6_c61/cyd_ui.h").read_text(encoding="utf-8")
        quad=(ROOT/"main/families/c5_c6_c61/scout_quad.h").read_text(encoding="utf-8")
        body=ui[ui.index("static void scout_finish_comparison("):ui.index("static void scout_compare_step(")]
        verify=body[body.index("    if (scout.candidate_count) {"):body.index("    now = esp_timer_get_time();")]
        selection=body[body.index("    /* Winner:"):body.index("    scout.last_compared = scout.candidate_count;",body.index("    /* Winner:"))]
        scan=(ROOT/"main/families/c5_c6_c61/fpv_scan.h").read_text(encoding="utf-8")
        scan_types=scan[scan.index("typedef struct {"):scan.index("#ifdef SCOUT_RUST_CORE")]
        start=ui.index("typedef struct {\n    fpv_scan_t sync;")
        candidate=ui[start:ui.index("} scout_candidate_t;",start)+len("} scout_candidate_t;")]+"\n"
        zero=quad[quad.index("#define QUAD_ZERO_US"):quad.index("static void quad_selftest(")]
        harness=r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <limits.h>
#include <stdlib.h>
#define CONFIG_SCOUT_QUAD 1
#define FPV_HIT 2
#define FPV_VERIFY 1
#define SCOUT_COMPARE_VIDEO_MIN 2
#define SCOUT_NEARBY_MHZ 10
static unsigned quad_distance(unsigned a,unsigned b){return abs((int)a-(int)b);}
"""+zero+r"""
#define SCOUT_CONTENDERS 3
"""+scan_types+candidate+r"""
static const struct {unsigned mhz;} scout_channels[]={{5740},{5806},{5745}};
static struct {unsigned candidate_count; scout_candidate_t candidates[SCOUT_CONTENDERS + 1];} scout;
static int checked;
static void quad_verify_analog(scout_candidate_t *c){checked=(int)(c-scout.candidates);}
static int choose(int64_t now){
"""+verify+selection+r"""
return best;
}
int main(void){
    quad_zero_learn(&quad_zero,5740,1000);
    scout.candidate_count=2;
    scout.candidates[0]=(scout_candidate_t){.sync.mode=FPV_HIT,.channel=0,.h_pairs=240,.observations=20};
    scout.candidates[1]=(scout_candidate_t){.sync.mode=FPV_HIT,.channel=1,.h_pairs=100,.observations=20};
    assert(choose(20000000)==1 && checked==1);
    scout.candidates[1].sync.mode=FPV_VERIFY;
    assert(choose(20000000)==0); /* qualified breakthrough remains available */
    scout.candidates[1].sync.mode=FPV_HIT;
    scout.candidates[1].channel=2; /* both learned: retain quality ordering */
    assert(choose(20000000)==0 && checked==0);
    quad_zero.spots=0;
    assert(choose(20000000)==0 && checked==0);
    quad_zero_learn(&quad_zero,5740,1000);
    scout.candidates[1].channel=1;
    quad_zero.until=30000000;
    assert(choose(20000000)==0 && checked==0); /* calibration preserves original ordering */
    scout.candidate_count=0;
    assert(choose(40000000)==-1);
}
"""
        with tempfile.TemporaryDirectory() as folder:
            folder=Path(folder);unit=folder/"test.c";binary=folder/"test.exe"
            unit.write_text(harness,encoding="utf-8")
            command=[CC]+(["cc"] if Path(CC).stem=="zig" else [])
            result=subprocess.run(command+["-std=c11","-O2","-UNDEBUG",str(unit),"-o",str(binary)] + link_args(),capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            subprocess.run([str(binary)],check=True,capture_output=True)
