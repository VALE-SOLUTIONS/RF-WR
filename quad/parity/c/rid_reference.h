/* SPDX-License-Identifier: GPL-3.0-or-later
 * FROZEN C reference: scout_remote_id.h's bookkeeping as of 883ad8a, before the Rust port (rid.rs).
 * Verbatim: the file up to its radio code, then scout_rid_record. Do not edit to make a test pass. */
/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* ---- verbatim ---- */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define SCOUT_RID_CAPACITY 4
#define SCOUT_RID_EXPIRY_US 30000000LL

/* Which fields a report holds; the last two mark that the message carrying them arrived. */
enum {
    SCOUT_RID_POSITION = 1, SCOUT_RID_ALTITUDE = 2, SCOUT_RID_HEIGHT = 4, SCOUT_RID_SPEED = 8,
    SCOUT_RID_HEADING = 16, SCOUT_RID_PILOT = 32, SCOUT_RID_LOCATION_MSG = 64, SCOUT_RID_SYSTEM_MSG = 128
};

/* Filled by rust-scout/src/remote_id.rs. Coordinates are degrees times 10^7. */
typedef struct {
    int32_t lat, lon, pilot_lat, pilot_lon;
    int16_t altitude_m, height_m;
    uint16_t speed_cms, heading;
    uint8_t fields;
    char id[21];
    bool takeoff;   /* the pilot position is the takeoff point, not a live fix */
    uint8_t status;
    bool serial;    /* the ID is a serial number, so its prefix names the maker */
} scout_rid_report_t;
_Static_assert(sizeof(scout_rid_report_t) == 52, "must match the Rust Report");
enum { SCOUT_RID_EMERGENCY = 3 };   /* scout_rid_report_t.status */
extern const char *rust_scout_rid_maker(const scout_rid_report_t *);

typedef struct {
    uint8_t source[6], transport, channel;   /* transport: 1 beacon, 2 NAN, 3 Bluetooth */
    int8_t rssi;
    const char *title;   /* set for a name match, which is not Remote ID; the name is report.id */
    scout_rid_report_t report;
} scout_rid_packet_t;

typedef struct {
    scout_rid_packet_t packet;
    int64_t seen;
    int64_t trend_from, trend_at;
    int32_t fast, slow;   /* signal strength averages, 1/256 dB */
    bool trend_ble;
    bool live;            /* OSD presence; the 30 s history keeps its own age (RF-WR) */
} scout_rid_entry_t;

/* Bluetooth sends one message per packet: keep what an earlier one said until its kind repeats. */
static inline void scout_rid_merge(scout_rid_report_t *report, const scout_rid_report_t *old) {
    if (!report->id[0]) {
        memcpy(report->id, old->id, sizeof(report->id));
        report->serial = old->serial;
    }
    if (!(report->fields & SCOUT_RID_LOCATION_MSG)) {
        report->status = old->status;
        report->lat = old->lat;
        report->lon = old->lon;
        report->altitude_m = old->altitude_m;
        report->height_m = old->height_m;
        report->speed_cms = old->speed_cms;
        report->heading = old->heading;
        report->fields |= old->fields & (SCOUT_RID_POSITION | SCOUT_RID_ALTITUDE | SCOUT_RID_HEIGHT |
                                         SCOUT_RID_SPEED | SCOUT_RID_HEADING);
    }
    if (!(report->fields & SCOUT_RID_SYSTEM_MSG)) {
        report->pilot_lat = old->pilot_lat;
        report->pilot_lon = old->pilot_lon;
        report->takeoff = old->takeoff;
        report->fields |= old->fields & SCOUT_RID_PILOT;
    }
}

/* Two running averages: the signal is approaching while the quick one is 3 dB above the slow one.
 * Wi-Fi and Bluetooth levels differ, so only one of them is followed at a time. */
static inline void scout_rid_trend_add(scout_rid_entry_t *e, int64_t now) {
    const bool ble = e->packet.transport == 3;
    const int32_t level = e->packet.rssi * 256;
    const int64_t gap = now - e->trend_at;
    if (!e->trend_at || gap > 15000000 || (ble != e->trend_ble && gap > 8000000)) {
        e->fast = e->slow = level;
        e->trend_from = e->trend_at = now;
        e->trend_ble = ble;
    } else if (ble == e->trend_ble) {
        /* One packet after a listening gap must not swing the average: count at most a second. */
        const int32_t ms = gap > 1000000 ? 1000 : (int32_t)(gap / 1000);
        e->fast += (level - e->fast) * ms / (3000 + ms);
        e->slow += (level - e->slow) * ms / (12000 + ms);
        e->trend_at = now;
    }
}

/* 1 closer, -1 further, 0 steady or not enough packets yet. */
static inline int scout_rid_trend(const scout_rid_entry_t *e, int64_t now) {
    if (e->trend_at - e->trend_from < 6000000 || now - e->trend_at > 10000000) return 0;
    const int32_t change = e->fast - e->slow;
    return change >= 3 * 256 ? 1 : change <= -3 * 256 ? -1 : 0;
}

static inline bool scout_rid_fresh(const scout_rid_entry_t *e, int64_t now) {
    return e->seen && now - e->seen < SCOUT_RID_EXPIRY_US;
}

static inline bool scout_rid_same_radio(const scout_rid_packet_t *a, const scout_rid_packet_t *b) {
    return (a->transport == 3) == (b->transport == 3) && !memcmp(a->source, b->source, sizeof(a->source));
}

/* Update the matching entry, or replace the oldest one. */
static inline void scout_rid_store(scout_rid_entry_t list[SCOUT_RID_CAPACITY], scout_rid_packet_t packet, int64_t now) {
    unsigned slot = 0;
    bool known = false;
    for (unsigned i = 0; i < SCOUT_RID_CAPACITY && !known; ++i) {
        const scout_rid_packet_t *previous = &list[i].packet;
        if (scout_rid_fresh(&list[i], now) && (scout_rid_same_radio(previous, &packet) ||
            (previous->report.id[0] && !strcmp(previous->report.id, packet.report.id)))) {
            slot = i;
            known = true;
            scout_rid_merge(&packet.report, &previous->report);
        } else if (list[i].seen < list[slot].seen) slot = i;
    }
    if (!known) list[slot] = (scout_rid_entry_t){0};
    list[slot].packet = packet;
    list[slot].seen = now;
    list[slot].live = true;
    scout_rid_trend_add(&list[slot], now);
}

typedef struct {
    unsigned matches, ble_matches, name_matches;
    uint8_t next_channel, channel;
    uint8_t latest_wifi_channel, latest_name_channel;
    int8_t latest_wifi_rssi, latest_ble_rssi, latest_name_rssi;
    bool ble_enabled, ble_window;
    int64_t channel_until, window_until, listen_since;
    /* Remote ID reports, and separately radios whose name looks like a drone. */
    scout_rid_entry_t aircraft[SCOUT_RID_CAPACITY], names[SCOUT_RID_CAPACITY];
} scout_rid_state_t;
/* Static data must stay below the RF capture bank. */
static scout_rid_state_t *scout_rid;

static unsigned scout_rid_recent(int64_t now) {
    unsigned count = 0;
    for (unsigned i = 0; scout_rid && i < SCOUT_RID_CAPACITY; ++i)
        if (scout_rid_fresh(&scout_rid->aircraft[i], now)) ++count;
    return count;
}

static unsigned scout_rid_names(int64_t now) {
    unsigned count = 0;
    for (unsigned i = 0; scout_rid && i < SCOUT_RID_CAPACITY; ++i)
        if (scout_rid_fresh(&scout_rid->names[i], now)) ++count;
    return count;
}

/* RF-WR: clear OSD presence only after a complete listening opportunity for the report's
 * transport/channel. Time spent sweeping other bands, or an interrupted dwell, is not a missed report. */
static void scout_rid_finish_window(int64_t now) {
    if (!scout_rid || !scout_rid->listen_since) return;
    const int64_t until = scout_rid->ble_window ? scout_rid->window_until : scout_rid->channel_until;
    if (now < until) return;
    scout_rid_entry_t *const lists[] = {scout_rid->aircraft, scout_rid->names};
    for (unsigned l = 0; l < 2; ++l)
        for (unsigned i = 0; i < SCOUT_RID_CAPACITY; ++i) {
            scout_rid_entry_t *e = &lists[l][i];
            const bool covered = scout_rid->ble_window ? e->packet.transport == 3 :
                                 e->packet.transport != 3 && e->packet.channel == scout_rid->channel;
            if (covered && e->seen < scout_rid->listen_since) e->live = false;
        }
    scout_rid->listen_since = 0;
}

/* OSD presence: live Remote ID aircraft plus live drone-name matches (both are SignalScout Remote ID cards). */
static unsigned scout_rid_live(int64_t now) {
    unsigned count = 0;
    for (unsigned i = 0; scout_rid && i < SCOUT_RID_CAPACITY; ++i) {
        if (scout_rid->aircraft[i].live && scout_rid_fresh(&scout_rid->aircraft[i], now)) ++count;
        if (scout_rid->names[i].live && scout_rid_fresh(&scout_rid->names[i], now)) ++count;
    }
    return count;
}

static void scout_rid_record(scout_rid_packet_t packet, int64_t now) {
    if (packet.title) {
        /* A radio that also sends Remote ID already has its card. */
        for (unsigned i = 0; i < SCOUT_RID_CAPACITY; ++i)
            if (scout_rid_fresh(&scout_rid->aircraft[i], now) &&
                scout_rid_same_radio(&scout_rid->aircraft[i].packet, &packet)) return;
        scout_rid_store(scout_rid->names, packet, now);
        scout_rid->name_matches++;
        scout_rid->latest_name_rssi = packet.rssi;
        scout_rid->latest_name_channel = packet.channel;
        return;
    }
    scout_rid_store(scout_rid->aircraft, packet, now);
    scout_rid->matches++;
    if (packet.transport == 3) {
        scout_rid->ble_matches++;
        scout_rid->latest_ble_rssi = packet.rssi;
    } else {
        scout_rid->latest_wifi_rssi = packet.rssi;
        scout_rid->latest_wifi_channel = packet.channel;
    }
}

/* ---- end verbatim ---- */
