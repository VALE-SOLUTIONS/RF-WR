/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../../main/families/c5_c6_c61/scout_remote_id.h"

static void observe(unsigned slot, uint8_t transport, uint8_t channel, int64_t now) {
    scout_rid->aircraft[slot].packet.transport = transport;
    scout_rid->aircraft[slot].packet.channel = channel;
    scout_rid->aircraft[slot].seen = now;
    scout_rid->aircraft[slot].live = true;
}
static void listen(bool ble, uint8_t channel, int64_t start, int64_t end) {
    scout_rid->ble_window = ble;
    scout_rid->channel = channel;
    scout_rid->listen_since = start;
    if (ble) scout_rid->window_until = end;
    else scout_rid->channel_until = end;
}
int main(void) {
    assert(scout_rid_recent(1) == 0 && scout_rid_live(1) == 0);
    scout_rid_finish_window(1);
    scout_rid_state_t state = {0};
    scout_rid = &state;
    observe(0, 1, 6, 100);
    observe(1, 2, 149, 100);
    observe(2, 3, 0, 100);
    assert(scout_rid_live(200) == 3);
    /* Do not age a source out merely because other scanner phases take time. */
    scout_rid_finish_window(1000000);
    assert(scout_rid_live(1000000) == 3);
    listen(false, 6, 1000000, 1477000);
    observe(0, 1, 6, 1100000);
    scout_rid_finish_window(1477000);
    assert(scout_rid_live(1477000) == 3); /* refreshed source stays live */
    listen(false, 6, 2000000, 2477000);
    scout_rid_finish_window(2476999);
    assert(scout_rid_live(2476999) == 3); /* incomplete dwell is not absence */
    scout_rid_finish_window(2477000);
    assert(!state.aircraft[0].live && state.aircraft[1].live && state.aircraft[2].live);
    assert(scout_rid_live(2477000) == 2 && scout_rid_recent(2477000) == 3);
    /* BLE absence clears BLE only, not a source on an unvisited Wi-Fi channel. */
    listen(true, 0, 3000000, 5000000);
    scout_rid_finish_window(5000000);
    assert(!state.aircraft[2].live && state.aircraft[1].live);
    observe(2, 3, 0, 5100000);
    assert(scout_rid_live(5100000) == 2); /* reacquisition is immediate */
    observe(3, 3, 0, 5200000);
    listen(true, 0, 6000000, 8000000);
    observe(2, 3, 0, 6100000);
    scout_rid_finish_window(8000000);
    assert(state.aircraft[2].live && !state.aircraft[3].live);
    /* Interrupting a Wi-Fi dwell for BLE must not clear that Wi-Fi source. */
    listen(false, 149, 9000000, 9477000);
    scout_rid_finish_window(9100000);
    listen(true, 0, 9100000, 11100000);
    scout_rid_finish_window(11100000);
    assert(state.aircraft[1].live);
    listen(false, 149, 12000000, 12477000);
    scout_rid_finish_window(12477000);
    assert(!state.aircraft[1].live && scout_rid_live(12477000) == 0);
    assert(scout_rid_recent(12477000) == 4); /* retain history, not the warning */
    observe(1, 2, 149, 13000000);
    assert(scout_rid_live(13000000) == 1);
    assert(scout_rid_live(43000000) == 0); /* bounded even if listening stops */
    assert(scout_rid_recent(43000000) == 0);
    /* SignalScout drone-name matches (no Remote ID) count toward OSD presence and age the same way. */
    scout_rid_state_t names = {0};
    scout_rid = &names;
    scout_rid_packet_t named = {.source = {1, 2, 3, 4, 5, 6}, .transport = 1, .channel = 6, .rssi = -60,
                                .title = "Possible DJI"};
    scout_rid_store(names.names, named, 100);
    assert(scout_rid_names(200) == 1 && scout_rid_recent(200) == 0 && scout_rid_live(200) == 1);
    listen(false, 6, 1000000, 1477000);
    scout_rid_finish_window(1477000);
    assert(scout_rid_live(1477000) == 0 && scout_rid_names(1477000) == 1);
    scout_rid_store(names.names, named, 1500000);   /* same radio: one entry, live again */
    assert(scout_rid_names(1500000) == 1 && scout_rid_live(1500000) == 1);
    /* Bluetooth sends one message per packet: an earlier ID and position survive a later partial one. */
    scout_rid_packet_t id = {.source = {9}, .transport = 3, .report = {.id = "1581F-TEST", .serial = true}};
    scout_rid_packet_t where = {.source = {9}, .transport = 3,
                                .report = {.lat = 1, .lon = 2, .fields = SCOUT_RID_POSITION | SCOUT_RID_LOCATION_MSG}};
    scout_rid_store(names.aircraft, id, 2000000);
    scout_rid_store(names.aircraft, where, 2100000);
    assert(scout_rid_recent(2100000) == 1 && !strcmp(names.aircraft[0].packet.report.id, "1581F-TEST"));
    assert(names.aircraft[0].packet.report.fields & SCOUT_RID_POSITION && scout_rid_live(2100000) == 2);
    puts("PASS: RID onset, refresh, per-channel/transport absence, partial windows, reacquisition, history isolation, name matches and report merge");
}
