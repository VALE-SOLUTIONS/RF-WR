"""Host checks of production tuning helpers/parsers; no RF hardware is used."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

MAIN = Path(__file__).resolve().parents[1] / 'main'

# Host stand-ins for the Wi-Fi driver / libphy calls of the ESPsoup C5 TUNEM paths.
C5_WIFI_STUB = r'''
enum { WIFI_SECOND_CHAN_NONE };
static unsigned wifi_channel, wifi_calls, changes, mode11p;
int esp_wifi_set_channel(unsigned char ch, int second){assert(second==WIFI_SECOND_CHAN_NONE);wifi_channel=ch;wifi_calls++;return 0;}
void phy_change_channel(int f,int a,int b,int c){assert(a==1 && !b && !c);pll=f;changes++;}
void phy_11p_set(int on,int b){assert(!b);mode11p=on;}
'''

@unittest.skipUnless(shutil.which('cc'), 'Host C compiler unavailable')
class Tuning(unittest.TestCase):
    def compile_run(self, source):
        with tempfile.TemporaryDirectory() as tmp:
            c = Path(tmp) / 'check.c'
            exe = Path(tmp) / 'check'
            c.write_text(source)
            subprocess.run(['cc', '-std=c11', '-Werror=implicit-function-declaration',
                            '-I'+str(MAIN/'common'), '-I'+str(MAIN), str(c), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

    def test_exact_mhz_reaches_c5_tuning_helper(self):
        stub = r'''
#include <assert.h>
#include <stdbool.h>
#include "rx_tuning.h"
static unsigned calibrated, pll, writes;
unsigned char phy_param[50] = {[49]=2};
void phy_chip_set_chan(unsigned f,unsigned m){assert(m==0);calibrated=pll=f;}
void chip_v7_set_chan(unsigned f,unsigned m){phy_chip_set_chan(f,m);}
void set_chanfreq(unsigned f,unsigned m){phy_chip_set_chan(f,m);}
void phy_set_chanfreq(unsigned f,unsigned m){phy_chip_set_chan(f,m);}
void phy_set_freq(unsigned f,int o){assert(o==0);pll=f;writes++;}
void set_rf_freq_offset(unsigned c,unsigned f,int o){assert(c==0);phy_set_freq(f,o);}
void rom_set_rf_freq_offset(unsigned c,unsigned f,int o){assert(c==0);phy_set_freq(f,o);}
void phy_set_rf_freq_offset(unsigned c,unsigned f,int o){assert(c==phy_param[49]);phy_set_freq(f,o);}
unsigned rtc_clk_xtal_freq_get(void){return 40;}
'''
        # RF-WR builds ESP32-C5 only; TUNEM 0 is the esp-sdr channel path (TUNEM paths: test_c5_tune_methods).
        helpers = {'esp32c5': (C5_WIFI_STUB + '#include "targets/esp32c5/tuning.h"\n', 'c5_tune_method=0,c5_set_chan(f,0)')}
        for target, (helper, call) in helpers.items():
            with self.subTest(target=target):
                self.compile_run(stub+helper+r'''
int main(void){
 assert(!rx_frequency_valid(99) && !rx_frequency_valid(6001));
 for(unsigned f=100;f<=6000;f++){
  assert(rx_frequency_valid(f));
  CALL;
  assert(pll==f);
  bool channel=(f>=2412 && f<=2472 && (f-2412)%5==0)||f==2484;
  assert(calibrated==EXPECTED);
 }
 assert(writes>5800);
}
'''.replace('CALL',call).replace('EXPECTED','(f>3000?5180u:2412u)' if target=='esp32c5' else '(channel?f:2412u)'))

    def test_c5_bandwidth_mode_survives_prepare_and_retuning(self):
        source = (MAIN/'families/c5_c6_c61/receiver.c').read_text()
        prepare = source[source.index('static void prepare_rx(void) {'):source.index('#include "filter_probe.h"')]
        self.compile_run(r'''
#include <assert.h>
#include <stdbool.h>
#define CONFIG_IDF_TARGET_ESP32C5 1
#define CONFIG_IDF_TARGET_ESP32C61 0
#define CONFIG_IDF_TARGET_ESP32C6 0
static unsigned frequency_mhz,rx_channel_mode,calls,calibrated,pll,last_mode;
static bool rx_ready;
static int rx_filter=-1;
unsigned char phy_param[50]={[49]=2};
void phy_set_chanfreq(unsigned f,unsigned m){calibrated=f;last_mode=m;calls++;}
void phy_set_rf_freq_offset(unsigned c,unsigned f,int o){assert(c==2 && o==0);pll=f;}
void phy_stop_tx_tone(unsigned x){assert(x==1);}
void phy_pbus_workmode(void){}
void phy_pbus_xpd_tx_off(void){}
void phy_pbus_xpd_rx_on(unsigned x){assert(x==1);}
void phy_set_rxclk_en(unsigned x){assert(x==1);}
void phy_rx_filter_mode(unsigned x){assert(x==12);}
void gain_apply(void){}
void phy_set_freq(unsigned f,int o){assert(0);}
''' + C5_WIFI_STUB + r'''
#include "targets/esp32c5/tuning.h"
''' + prepare + r'''
int main(void){
 c5_tune_method=0; /* ESPsoup TUNEM 0 = this esp-sdr channel path; the PHY mode applies there */
 for(unsigned mode=0;mode<=1;mode++)for(unsigned f=2300;f<=5500;f+=3200){
  frequency_mhz=f;rx_channel_mode=mode;rx_ready=false;
  unsigned before=calls;prepare_rx();
  assert(calls==before+1 && last_mode==mode && pll==f && rx_ready);
  assert(calibrated==(f>3000?5180u:2412u));
  prepare_rx();assert(calls==before+1);
 }
 rx_filter=12;rx_ready=false;prepare_rx();assert(last_mode==1);
}
''')

    def test_c5_tune_methods(self):
        """ESPsoup TUNEM: auto picks the Wi-Fi driver path above 3 GHz unless a kHz offset is set."""
        self.compile_run(r'''
#include <assert.h>
#include <stdbool.h>
static unsigned calibrated,pll,stock,setfreq;
static int offset_khz;
unsigned char phy_param[50]={[49]=2};
void phy_set_chanfreq(unsigned f,unsigned m){calibrated=f;stock++;}
void phy_set_rf_freq_offset(unsigned c,unsigned f,int o){assert(c==2);pll=f;offset_khz=o;}
void phy_set_freq(unsigned f,int o){assert(o==0);pll=f;setfreq++;}
''' + C5_WIFI_STUB + r'''
#include "targets/esp32c5/tuning.h"
static void reset(void){calibrated=pll=stock=wifi_calls=changes=setfreq=0;wifi_channel=0;}
int main(void){
 assert(c5_tune_method==4 && !c5_tune_method_valid(1) && !c5_tune_method_valid(6) && c5_tune_method_valid(5));
 for(unsigned f=100;f<=6000;f++){
  reset();c5_set_chan(f,1);assert(pll==f);
  if(f>3000) assert(changes==1 && !stock && wifi_channel==140);
  else assert(!changes && stock==1 && calibrated==2412);
 }
 reset();c5_khz_offset=250;c5_set_chan(5800,1);assert(stock==1 && !changes && offset_khz==250 && calibrated==5180);
 c5_khz_offset=0;
 c5_tune_method=2;reset();c5_set_chan(2437,0);assert(changes==1 && wifi_channel==6 && pll==2437);
 c5_tune_method=3;reset();c5_set_chan(5900,0);assert(mode11p==1 && changes==1);
 c5_tune_method=0;reset();c5_set_chan(5900,0);assert(mode11p==0 && stock==1 && pll==5900);
 c5_tune_method=5;reset();c5_set_chan(5800,0);assert(setfreq==1 && wifi_channel==161 && pll==5800 && !changes);
 reset();c5_set_chan(2300,0);assert(setfreq==1 && wifi_channel==1);
}
''')
