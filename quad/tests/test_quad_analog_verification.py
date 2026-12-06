"""Strict analog confirmation burst is bounded and always restores the configured gain."""
from pathlib import Path
import os,shutil,subprocess,tempfile,unittest
ROOT=Path(__file__).resolve().parents[1]
CC=os.environ.get("SCOUT_TEST_CC") or shutil.which("cc")
class AnalogVerification(unittest.TestCase):
 @unittest.skipUnless(CC,"Set SCOUT_TEST_CC to a host C compiler")
 def test_vertical_confirmation_and_bounds(self):
  source=(ROOT/"main/families/c5_c6_c61/cyd_ui.h").read_text(encoding="utf-8")
  start=source.index("static void quad_verify_analog(")
  helper=source[start:source.index("\n#endif",start)]
  scan=(ROOT/"main/families/c5_c6_c61/fpv_scan.h").read_text()
  types=scan[scan.index("enum { FPV_SCAN"):scan.index("#ifdef SCOUT_RUST_CORE")]
  observer=scan[scan.index("static void fpv_resume("):scan.rindex("#endif")]
  harness=r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#define GAIN_HARDWARE 0
#define FPV_SAMPLES 16380
typedef struct {unsigned h_pairs,v_pairs;int polarity;} fpv_evidence_t;
"""+types+observer+r"""
typedef struct {fpv_scan_t sync;unsigned channel,observations,h_pairs,valid_h;} scout_candidate_t;
static struct {unsigned channel,captures,capture_errors;bool tuned;int16_t bins[1];} scout;
static uint32_t DUMP_BUF[1];
static unsigned gain_mode,restored,calls,vertical_at=5,fail_at;
static int64_t clock_us=1;
static int64_t esp_timer_get_time(void){return clock_us;}
static unsigned gain_max(void){return 40;}
static void scout_tune(void){scout.tuned=true;}
static void force_rx_gain(unsigned on,unsigned code,unsigned unused){assert(on==1 && code==30);(void)unused;}
static void gain_apply(void){restored++;}
static void vTaskDelay(unsigned ticks){clock_us+=ticks*1000;}
static const char *fast_capture(unsigned n,unsigned div,uint32_t *elapsed){assert(n==16380 && div==2);*elapsed=819;calls++;clock_us+=1000;return calls==fail_at ? "failed" : 0;}
static fpv_evidence_t fpv_detect(const uint32_t *w,int16_t *b){(void)w;(void)b;return (fpv_evidence_t){12,calls==vertical_at?2:0,-1};}
"""+helper+r"""
int main(void){
 scout_candidate_t c={.channel=4,.sync={.mode=FPV_VERIFY,.h_bursts=3,.polarity=-1,.deadline=INT64_MAX}};
 quad_verify_analog(&c);assert(c.sync.mode==FPV_HIT && calls==5 && restored==1 && scout.channel==4);
 c.sync=(fpv_scan_t){.mode=FPV_VERIFY,.h_bursts=3,.polarity=-1,.deadline=INT64_MAX};
 calls=0;vertical_at=1000;quad_verify_analog(&c);assert(c.sync.mode!=FPV_HIT && calls<=64 && restored==2);
 calls=0;fail_at=1;quad_verify_analog(&c);assert(calls==1 && restored==3 && scout.capture_errors==1);
 calls=0;gain_mode=1;quad_verify_analog(&c);assert(calls==0 && restored==3);
}
"""
  with tempfile.TemporaryDirectory() as folder:
   folder=Path(folder);unit=folder/"test.c";binary=folder/"test.exe";unit.write_text(harness,encoding="utf-8")
   cmd=[CC]+(["cc"] if Path(CC).stem=="zig" else [])
   compiled=subprocess.run(cmd+["-std=c11","-O2","-UNDEBUG",str(unit),"-o",str(binary)],capture_output=True,text=True)
   self.assertEqual(compiled.returncode,0,compiled.stdout+compiled.stderr)
   result=subprocess.run([str(binary)],capture_output=True,text=True)
   self.assertEqual(result.returncode,0,result.stdout+result.stderr)
if __name__=="__main__":unittest.main()
