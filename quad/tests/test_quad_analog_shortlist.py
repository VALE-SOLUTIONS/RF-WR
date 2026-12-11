"""Masked self-emission candidates must not crowd out an external analog VTX."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

from tests.rust_core import link_args

ROOT=Path(__file__).resolve().parents[1]
CC=os.environ.get("SCOUT_TEST_CC") or shutil.which("cc")

class AnalogShortlist(unittest.TestCase):
    @unittest.skipUnless(CC,"Set SCOUT_TEST_CC to a host C compiler")
    def test_masked_candidates_do_not_consume_shortlist(self):
        ui=(ROOT/"main/families/c5_c6_c61/cyd_ui.h").read_text(encoding="utf-8")
        quad=(ROOT/"main/families/c5_c6_c61/scout_quad.h").read_text(encoding="utf-8")
        shortlist=ui[ui.index("static void scout_shortlist("):ui.index("static void scout_complete_recheck(")]
        zero=quad[quad.index("#define QUAD_ZERO_US"):quad.index("static void quad_selftest(")]
        scan=(ROOT/"main/families/c5_c6_c61/fpv_scan.h").read_text(encoding="utf-8")
        scan_types=scan[scan.index("typedef struct {"):scan.index("#ifdef SCOUT_RUST_CORE")]
        start=ui.index("typedef struct {\n    fpv_scan_t sync;")
        candidate=ui[start:ui.index("} scout_candidate_t;",start)+len("} scout_candidate_t;")]+"\n"
        harness=r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#define CONFIG_SCOUT_QUAD 1
#define SCOUT_CONTENDERS 3
#define FPV_VERIFY 1
static int64_t clock_us=20000000;
static int64_t esp_timer_get_time(void){return clock_us;}
static unsigned quad_distance(unsigned a,unsigned b){return (unsigned)abs((int)a-(int)b);}
"""+zero+r"""
typedef struct {unsigned h_pairs,v_pairs;int polarity;} fpv_evidence_t;
"""+scan_types+candidate+r"""
static const struct {unsigned mhz;} scout_channels[]={{5725},{5740},{5705},{5806},{5880}};
static struct {unsigned channel,skipped_mhz,recheck_channel,candidate_count;bool rechecking;scout_candidate_t candidates[4];} scout;
static int32_t contrast=3000;
static int32_t scout_measure_signal(void){return scout.channel==3 ? 100 : 1000;}
static int32_t quad_analog_strength(void){return contrast;}
static bool quad_skip_analog(unsigned mhz){return abs((int)mhz-5880)<=30;}
"""+shortlist+r"""
int main(void){
    const fpv_evidence_t valid={.h_pairs=6,.v_pairs=2,.polarity=1};
    quad_zero_learn(&quad_zero,5725,3000);
    quad_zero_learn(&quad_zero,5740,3000);
    quad_zero_learn(&quad_zero,5705,3000);
    for(scout.channel=0;scout.channel<4;scout.channel++) scout_shortlist(valid);
    assert(scout.candidate_count==1 && scout.candidates[0].channel==3);
    scout.candidate_count=0;
    scout.channel=0;contrast=4499;
    scout_shortlist(valid);assert(scout.candidate_count==0);
    contrast=4500;
    scout_shortlist(valid);assert(scout.candidate_count==1);
    scout.candidate_count=0;scout.channel=4;
    scout_shortlist(valid);assert(scout.candidate_count==0);
    scout.channel=3;
    scout_shortlist((fpv_evidence_t){0});assert(scout.candidate_count==0);
    quad_zero_start(&quad_zero,clock_us);
    contrast=2500;scout_shortlist(valid);
    assert(scout.candidate_count==1 && quad_zero.spots==1 && quad_zero.spot[0].mhz==5806);
}
"""
        with tempfile.TemporaryDirectory() as folder:
            folder=Path(folder);unit=folder/"test.c";binary=folder/"test.exe"
            unit.write_text(harness,encoding="utf-8")
            command=[CC]+(["cc"] if Path(CC).stem=="zig" else [])
            compiled=subprocess.run(command+["-std=c11","-O2","-UNDEBUG",str(unit),"-o",str(binary)] + link_args(),capture_output=True,text=True)
            self.assertEqual(compiled.returncode,0,compiled.stdout+compiled.stderr)
            run=subprocess.run([str(binary)],capture_output=True,text=True)
            self.assertEqual(run.returncode,0,run.stdout+run.stderr)

if __name__=="__main__":
    unittest.main()
