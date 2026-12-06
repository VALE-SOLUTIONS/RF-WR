"""Bounded analog retry, gain restoration, and clearing only after a finished sweep."""
from pathlib import Path
import os,shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
CC=os.environ.get("SCOUT_TEST_CC") or shutil.which("cc")
class AnalogGain(unittest.TestCase):
 @unittest.skipUnless(CC,"Set SCOUT_TEST_CC to a host C compiler")
 def test_gain_retry_and_freshness(self):
  source=(ROOT/"main/families/c5_c6_c61/cyd_ui.h").read_text(encoding="utf-8")
  reader=source[source.index("static bool scout_read_evidence("):source.index("static void scout_detect_channel(")]
  start=source.index("    case SCOUT_ALL_ANALOG: {",source.index("static void scout_all_step("))
  analog=source[start:source.index("    case SCOUT_ALL_DIGITAL:",start)]
  harness=r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <limits.h>
#include <stdio.h>
#define CONFIG_SCOUT_QUAD 1
#define SCOUT_MENU 0
#define SCOUT_ALL_ANALOG 0
#define SCOUT_ALL_DIGITAL 1
#define GAIN_HARDWARE 0
#define FPV_SCAN 0
#define FPV_LOCK 3
#define FPV_SAMPLES 16380
static uint32_t DUMP_BUF[1];
typedef struct {unsigned h_pairs,v_pairs;int polarity;} fpv_evidence_t;
typedef struct {unsigned phase,analog_channel;int analog_polarity;int64_t analog_at;int32_t analog_strength;} scout_all_t;
static struct {unsigned errors,capture_errors,captures,page,sweeps,channel,spectrum_step;bool comparing;struct {unsigned mode;int polarity;} scan;scout_all_t all;int16_t bins[1];} scout;
static unsigned gain_mode,maximum=40,cap_calls,fail_at,detector_at,forced,restored,forced_code;
static fpv_evidence_t detections[2];
static unsigned gain_max(void){return maximum;}
static void force_rx_gain(unsigned on,unsigned code,unsigned x){(void)on;(void)x;forced++;forced_code=code;}
static void gain_apply(void){restored++;}
static const char *fast_capture(unsigned n,unsigned div,uint32_t *elapsed){(void)n;(void)div;*elapsed=1;return ++cap_calls==fail_at ? "capture failed" : 0;}
static fpv_evidence_t fpv_detect(const uint32_t *w,int16_t *b){(void)w;(void)b;return detections[detector_at++];}
static void reset(void){scout=(typeof(scout)){0};gain_mode=0;maximum=40;cap_calls=fail_at=detector_at=forced=restored=forced_code=0;detections[0]=(fpv_evidence_t){0};detections[1]=(fpv_evidence_t){12,2,-1};}
"""+reader+r"""
static bool completed;
static const struct {unsigned mhz;} scout_channels[]={{5806}};
static void scout_compare_step(int64_t now){(void)now;}
static void scout_sweep_step(int64_t now){(void)now;if(completed)scout.sweeps++;}
static bool winner_tuned;
static void scout_tune(void){winner_tuned=true;}
static int32_t quad_analog_strength(void){assert(winner_tuned);return 2000;}
static void step(void){int64_t now=100;scout_all_t *all=&scout.all;switch(all->phase){
"""+analog+r"""
}}
int main(void){fpv_evidence_t e;
 reset();assert(scout_read_evidence(&e));assert(e.h_pairs==12 && forced==1 && restored==1 && forced_code==30 && cap_calls==2);
 reset();detections[0]=(fpv_evidence_t){6,0,1};assert(scout_read_evidence(&e));assert(forced==0 && cap_calls==1 && e.h_pairs==6);
 reset();fail_at=2;assert(scout_read_evidence(&e));assert(restored==1 && scout.capture_errors==1 && e.h_pairs==0);
 reset();fail_at=1;assert(!scout_read_evidence(&e));assert(forced==0 && scout.capture_errors==1);
 reset();gain_mode=1;assert(scout_read_evidence(&e));assert(cap_calls==1 && forced==0);
 reset();scout.all.phase=2;assert(scout_read_evidence(&e));assert(cap_calls==1 && forced==0);
 reset();maximum=20;assert(scout_read_evidence(&e));assert(forced_code==20 && restored==1);
 reset();scout.all.analog_at=77;completed=false;step();assert(scout.all.analog_at==77 && scout.all.phase==SCOUT_ALL_ANALOG);
 completed=true;step();assert(scout.all.analog_at==0 && scout.all.analog_strength==INT32_MIN && scout.all.phase==SCOUT_ALL_DIGITAL);
 reset();scout.scan.mode=FPV_LOCK;completed=true;step();assert(scout.all.analog_at==100 && scout.all.analog_strength==2000);
}
"""
  with tempfile.TemporaryDirectory() as folder:
   folder=Path(folder);unit=folder/"test.c";binary=folder/"test.exe";unit.write_text(harness,encoding="utf-8")
   cmd=[CC]+(["cc"] if Path(CC).stem=="zig" else [])
   compiled=subprocess.run(cmd+["-std=gnu11","-O2","-UNDEBUG",str(unit),"-o",str(binary)],capture_output=True,text=True)
   self.assertEqual(compiled.returncode,0,compiled.stdout+compiled.stderr)
   result=subprocess.run([str(binary)],capture_output=True,text=True)
   self.assertEqual(result.returncode,0,result.stdout+result.stderr)
if __name__=="__main__":unittest.main()
