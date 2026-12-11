/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#undef SCOUT_RUST_CORE   /* the radio half needs ESP-IDF */
#include "../../main/families/c5_c6_c61/scout_remote_id.h"

extern uint8_t rust_scout_rid_wifi(const uint8_t *, size_t, scout_rid_report_t *);
extern bool rust_scout_rid_ble(const uint8_t *, size_t, scout_rid_report_t *);

static void put32(uint8_t *at, int32_t value) {
    for (unsigned i = 0; i < 4; ++i) at[i] = (uint8_t)((uint32_t)value >> (8 * i));
}

/* One legacy Bluetooth advertisement carrying a single message. */
static scout_rid_report_t ble_message(const uint8_t message[25]) {
    uint8_t packet[31] = {30,0x16,0xfa,0xff,0x0d,7};
    memcpy(packet+6,message,25);
    scout_rid_report_t report;
    assert(rust_scout_rid_ble(packet,sizeof(packet),&report));
    return report;
}

extern const char *rust_scout_name_wifi(const uint8_t *, size_t, scout_rid_report_t *);
extern const char *rust_scout_name_ble(const uint8_t *, size_t, scout_rid_report_t *);

static const char *wifi_name(const char *name, bool dji_tag, scout_rid_report_t *report) {
    uint8_t frame[96] = {0x80};
    size_t at = 36;
    frame[at++] = 0;
    frame[at++] = (uint8_t)strlen(name);
    memcpy(frame+at,name,strlen(name));
    at += strlen(name);
    if (dji_tag) {
        const uint8_t tag[] = {221,5,0x26,0x37,0x12,0x58,0x62};
        memcpy(frame+at,tag,sizeof(tag));
        at += sizeof(tag);
    }
    return rust_scout_name_wifi(frame,at,report);
}

static const char *ble_name(const char *name, scout_rid_report_t *report) {
    uint8_t data[40] = {2,1,6,(uint8_t)(strlen(name)+1),9};
    memcpy(data+5,name,strlen(name));
    return rust_scout_name_ble(data,5+strlen(name),report);
}

static void test_names(void) {
    scout_rid_report_t r;
    assert(!strcmp(wifi_name("TELLO-1234",false,&r),"Possible Tello") && !strcmp(r.id,"TELLO-1234"));
    assert(!strcmp(wifi_name("dji-mini-abc",false,&r),"Possible DJI"));
    assert(!strcmp(wifi_name("ExpressLRS TX",false,&r),"ExpressLRS setup"));
    assert(!strcmp(wifi_name("Potensic_0123456789_0123456789",false,&r),"Possible Potensic") && strlen(r.id)==20);
    assert(!wifi_name("HomeNetwork",false,&r) && !wifi_name("",false,&r) && !wifi_name("My TELLO",false,&r));
    assert(!wifi_name("DJIbouti Cafe",false,&r) && wifi_name("DJI",false,&r));
    /* The older DJI beacon counts under any name, or none. */
    assert(!strcmp(wifi_name("Renamed",true,&r),"DJI DroneID beacon") && !strcmp(r.id,"Renamed"));
    assert(!strcmp(wifi_name("",true,&r),"DJI DroneID beacon") && !strcmp(r.id,"Hidden network"));
    assert(!strcmp(ble_name("Skydio X10",&r),"Possible Skydio"));
    assert(!ble_name("DJI Mic 2",&r) && !ble_name("DJI Power 1000",&r) && !ble_name("Headphones",&r));
    const uint8_t cut[] = {20,9,'D','J','I'};
    for (size_t i = 0; i <= sizeof(cut); ++i) assert(!rust_scout_name_ble(cut,i,&r));
    uint8_t frame[46] = {0x80};
    frame[37]=200; memcpy(frame+38,"TELLO-12",8);
    for (size_t i = 0; i <= sizeof(frame); ++i) assert(!rust_scout_name_wifi(frame,i,&r));

    /* Only a serial number names a maker. */
    scout_rid_report_t id = {.id="1581F4TEST",.serial=true};
    assert(!strcmp(rust_scout_rid_maker(&id),"DJI"));
    id.serial = false;
    assert(!rust_scout_rid_maker(&id));
    id = (scout_rid_report_t){.id="9999TEST",.serial=true};
    assert(!rust_scout_rid_maker(&id));
}

/* Feed 2 s of packets every 4 s, as the shared radio hears them, and return the trend. */
static int trend_after(int start, int tenth_db_per_s, bool noisy) {
    scout_rid_entry_t list[SCOUT_RID_CAPACITY] = {0};
    scout_rid_packet_t p = {.source={1},.transport=3,.report={.id="T"}};
    int64_t now = 1000000;
    int worst = 0;
    for (unsigned i = 0; i < 300; ++i, now += 200000) {
        if (i % 20 >= 10) continue;
        p.rssi = (int8_t)(start + tenth_db_per_s * (int)i / 50 + (noisy ? (int)(i * 7 % 9) - 4 : 0));
        scout_rid_store(list,p,now);
        const int trend = scout_rid_trend(&list[0],now);
        if (trend) worst = trend;
    }
    assert(scout_rid_trend(&list[0],now + 11000000) == 0);
    return worst;
}

static void test_trend(void) {
    assert(trend_after(-70,0,false) == 0 && trend_after(-70,0,true) == 0);
    assert(trend_after(-90,6,false) == 1 && trend_after(-90,6,true) == 1);
    assert(trend_after(-50,-6,false) == -1);
    /* The same aircraft on Wi-Fi is louder: that alone is not movement. */
    scout_rid_entry_t list[SCOUT_RID_CAPACITY] = {0};
    for (unsigned i = 0; i < 100; ++i) {
        scout_rid_packet_t p = {.source={1},.transport=i & 1 ? 3 : 1,.rssi=i & 1 ? -80 : -50,.report={.id="T"}};
        scout_rid_store(list,p,1000000 + i * 200000);
        assert(scout_rid_trend(&list[0],1000000 + i * 200000) == 0);
    }
    assert(list[0].seen && !list[1].seen);
    /* A fifth aircraft replaces the oldest and starts a new trend. */
    for (uint8_t i = 2; i < 6; ++i) {
        scout_rid_packet_t p = {.source={i},.transport=1,.rssi=-60};
        scout_rid_store(list,p,30000000 + i);
    }
    for (unsigned i = 0; i < 4; ++i) assert(!list[i].packet.report.id[0] && list[i].trend_from == list[i].trend_at);
}

static void test_details(void) {
    /* Heading 270 (90 + west), 12.5 m/s, barometer 100 m, GPS 120.5 m, height 45 m. */
    uint8_t location[25] = {0x12,0x22,90,50};
    put32(location+5,377749000);
    put32(location+9,-1224194000);
    location[13]=0x98; location[14]=0x08;
    location[15]=0xc1; location[16]=0x08;
    location[17]=0x2a; location[18]=0x08;
    uint8_t system[25] = {0x42,1};
    put32(system+2,377750000);
    put32(system+6,-1224200000);

    scout_rid_report_t r = ble_message(location);
    assert(r.fields == (SCOUT_RID_POSITION|SCOUT_RID_ALTITUDE|SCOUT_RID_HEIGHT|SCOUT_RID_SPEED|
                        SCOUT_RID_HEADING|SCOUT_RID_LOCATION_MSG));
    assert(r.lat==377749000 && r.lon==-1224194000 && r.altitude_m==120 && r.height_m==45);
    assert(r.speed_cms==1250 && r.heading==270 && r.status==2);
    const scout_rid_report_t pilot = ble_message(system);
    assert(pilot.fields==(SCOUT_RID_PILOT|SCOUT_RID_SYSTEM_MSG));
    assert(pilot.pilot_lat==377750000 && pilot.pilot_lon==-1224200000 && !pilot.takeoff);
    system[1]=0;
    assert(ble_message(system).takeoff);

    /* Separate packets add up, in either order, and keep the ID. */
    scout_rid_report_t both = pilot;
    strcpy(r.id,"TEST-RID");
    scout_rid_merge(&both,&r);
    assert(both.lat==377749000 && both.pilot_lat==377750000 && both.heading==270 && !strcmp(both.id,"TEST-RID"));
    assert((both.fields & (SCOUT_RID_POSITION|SCOUT_RID_PILOT))==(SCOUT_RID_POSITION|SCOUT_RID_PILOT));

    /* Every "unknown" value stays unknown, and a lost fix clears the old position. */
    uint8_t unknown[25] = {0x12,0x03,181,255};
    scout_rid_report_t lost = ble_message(unknown);
    assert(lost.fields==SCOUT_RID_LOCATION_MSG);
    scout_rid_merge(&lost,&both);
    assert(!(lost.fields & SCOUT_RID_POSITION) && (lost.fields & SCOUT_RID_PILOT));
    put32(system+2,900000001);
    assert(ble_message(system).fields==SCOUT_RID_SYSTEM_MSG);

    location[1]=0x01; location[3]=100;   /* the fast speed scale */
    location[15]=location[16]=0;         /* no GPS altitude: barometer */
    r = ble_message(location);
    assert(r.speed_cms==13875 && r.heading==90 && r.altitude_m==100);

    /* A message pack fills everything at once. */
    uint8_t packed[87] = {2,1,6,83,0x16,0xfa,0xff,0x0d,8,0xf2,25,3,0x02,0x12,'T','E','S','T'};
    memcpy(packed+37,location,25);
    put32(system+2,377750000);
    memcpy(packed+62,system,25);
    assert(rust_scout_rid_ble(packed,sizeof(packed),&r) && !strcmp(r.id,"TEST"));
    assert((r.fields & (SCOUT_RID_POSITION|SCOUT_RID_PILOT))==(SCOUT_RID_POSITION|SCOUT_RID_PILOT));
}

int main(void) {
    const uint8_t pack[28] = {0xf2,25,1,0x02,0x12,'T','E','S','T','-','R','I','D'};
    uint8_t beacon[71] = {0x80};
    const uint8_t vendor[] = {221,33,0xfa,0x0b,0xbc,0x0d,0};
    memcpy(beacon+36,vendor,sizeof(vendor));
    memcpy(beacon+43,pack,sizeof(pack));
    test_details();
    test_names();
    test_trend();
    scout_rid_report_t report;
    assert(rust_scout_rid_wifi(beacon,sizeof(beacon),&report)==1 && !strcmp(report.id,"TEST-RID"));
    for (size_t i=0;i<sizeof(beacon);++i) assert(!rust_scout_rid_wifi(beacon,i,&report));
    beacon[45]=9;
    assert(!rust_scout_rid_wifi(beacon,sizeof(beacon),&report));
    beacon[45]=1;
    beacon[41]=0;
    assert(!rust_scout_rid_wifi(beacon,sizeof(beacon),&report));

    uint8_t nan[72] = {0xd0};
    const uint8_t header[] = {0x04,0x09,0x50,0x6f,0x9a,0x13,3,39,0,
                              0x88,0x69,0x19,0x9d,0x92,0x09,1,0,0x10,29,0};
    memcpy(nan+24,header,sizeof(header));
    memcpy(nan+44,pack,sizeof(pack));
    assert(rust_scout_rid_wifi(nan,sizeof(nan),&report)==2 && !strcmp(report.id,"TEST-RID"));
    nan[42]=28;
    assert(!rust_scout_rid_wifi(nan,sizeof(nan),&report));
    nan[42]=29;
    nan[47]=0x12; /* A valid Location message without Basic ID. */
    assert(rust_scout_rid_wifi(nan,sizeof(nan),&report)==2 && report.id[0]==0);

    uint8_t legacy[31] = {30,0x16,0xfa,0xff,0x0d,7};
    memcpy(legacy+6,pack+3,25);
    assert(rust_scout_rid_ble(legacy,sizeof(legacy),&report) && !strcmp(report.id,"TEST-RID"));
    for (size_t i=0;i<sizeof(legacy);++i) assert(!rust_scout_rid_ble(legacy,i,&report));
    legacy[4]=0x0e;
    assert(!rust_scout_rid_ble(legacy,sizeof(legacy),&report));

    uint8_t extended[37] = {2,1,6,33,0x16,0xfa,0xff,0x0d,8};
    memcpy(extended+9,pack,sizeof(pack));
    assert(rust_scout_rid_ble(extended,sizeof(extended),&report) && !strcmp(report.id,"TEST-RID"));
    extended[11]=2;
    assert(!rust_scout_rid_ble(extended,sizeof(extended),&report));
    puts("PASS: Wi-Fi Beacon, Wi-Fi NAN, legacy and extended Bluetooth Remote ID, flight details, pilot position, merging, drone names, makers, signal trend, and malformed input rejection");
}
