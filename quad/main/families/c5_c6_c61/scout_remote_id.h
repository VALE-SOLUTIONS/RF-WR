/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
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

#if defined(SCOUT_RUST_CORE)
#include "freertos/queue.h"
#include <stdatomic.h>
#if CONFIG_BT_NIMBLE_ENABLED
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#endif
extern uint8_t rust_scout_rid_wifi(const uint8_t *, size_t, scout_rid_report_t *);
extern const char *rust_scout_name_wifi(const uint8_t *, size_t, scout_rid_report_t *);
static QueueHandle_t scout_rid_inbox;
static atomic_uint scout_rid_wifi_frames;
static wifi_promiscuous_filter_t scout_rid_saved_filter;
static wifi_band_mode_t scout_rid_saved_band;
static bool scout_rid_wifi_saved;

#if CONFIG_BT_NIMBLE_ENABLED
extern bool rust_scout_rid_ble(const uint8_t *, size_t, scout_rid_report_t *);
extern const char *rust_scout_name_ble(const uint8_t *, size_t, scout_rid_report_t *);
static atomic_bool scout_rid_ble_ready;
static atomic_uint scout_rid_ble_reports;

static int scout_rid_ble_receive(struct ble_gap_event *event, void *arg) {
    (void)arg;
    const uint8_t *data, *address;
    size_t size;
    int8_t rssi;
    if (event->type == BLE_GAP_EVENT_EXT_DISC) {
        const struct ble_gap_ext_disc_desc *report = &event->ext_disc;
        if (report->data_status != BLE_GAP_EXT_ADV_DATA_STATUS_COMPLETE) return 0;
        data = report->data;
        size = report->length_data;
        address = report->addr.val;
        rssi = report->rssi;
    } else if (event->type == BLE_GAP_EVENT_DISC) {
        const struct ble_gap_disc_desc *report = &event->disc;
        data = report->data;
        size = report->length_data;
        address = report->addr.val;
        rssi = report->rssi;
    } else return 0;
    atomic_fetch_add_explicit(&scout_rid_ble_reports, 1, memory_order_relaxed);
    scout_rid_packet_t packet = {.transport = 3, .rssi = rssi};
    if (rust_scout_rid_ble(data, size, &packet.report) ||
        (packet.title = rust_scout_name_ble(data, size, &packet.report))) {
        memcpy(packet.source, address, sizeof(packet.source));
        (void)xQueueSend(scout_rid_inbox, &packet, 0);
    }
    return 0;
}

static void scout_rid_ble_synced(void) {
    atomic_store_explicit(&scout_rid_ble_ready, true, memory_order_release);
}

static void scout_rid_ble_task(void *arg) {
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static bool scout_rid_ble_init(void) {
    atomic_store_explicit(&scout_rid_ble_ready, false, memory_order_relaxed);
    atomic_store_explicit(&scout_rid_ble_reports, 0, memory_order_relaxed);
    if (nimble_port_init() != ESP_OK) return false;
    ble_hs_cfg.sync_cb = scout_rid_ble_synced;
    nimble_port_freertos_init(scout_rid_ble_task);
    return true;
}

static bool scout_rid_ble_listen(void) {
    if (!atomic_load_explicit(&scout_rid_ble_ready, memory_order_acquire)) return false;
    const struct ble_gap_ext_disc_params passive = {.itvl = 160, .window = 160, .passive = 1};
    return ble_gap_ext_disc(BLE_OWN_ADDR_PUBLIC, 0, 0, 0, 0, 0, &passive, &passive,
                            scout_rid_ble_receive, NULL) == 0;
}

static void scout_rid_ble_pause(void) {
    if (ble_gap_disc_active()) (void)ble_gap_disc_cancel();
}

static void scout_rid_ble_close(void) {
    scout_rid_ble_pause();
    if (nimble_port_stop() == 0) (void)nimble_port_deinit();
}

static unsigned scout_rid_ble_frames(void) {
    return atomic_load_explicit(&scout_rid_ble_reports, memory_order_relaxed);
}
#else
static bool scout_rid_ble_init(void) { return false; }
static bool scout_rid_ble_listen(void) { return false; }
static void scout_rid_ble_pause(void) {}
static void scout_rid_ble_close(void) {}
static unsigned scout_rid_ble_frames(void) { return 0; }
#endif

static void scout_rid_wifi_receive(void *buf, wifi_promiscuous_pkt_type_t type) {
    if (type != WIFI_PKT_MGMT) return;
    const wifi_promiscuous_pkt_t *frame = buf;
    if (frame->rx_ctrl.rx_state || frame->rx_ctrl.sig_len < 28) return;
    atomic_fetch_add_explicit(&scout_rid_wifi_frames, 1, memory_order_relaxed);
    scout_rid_packet_t packet = {0};
    packet.transport = rust_scout_rid_wifi(frame->payload, frame->rx_ctrl.sig_len - 4, &packet.report);
    if (!packet.transport) {
        packet.title = rust_scout_name_wifi(frame->payload, frame->rx_ctrl.sig_len - 4, &packet.report);
        /* A busy named network must not crowd Remote ID out of the queue. */
        if (!packet.title || uxQueueSpacesAvailable(scout_rid_inbox) < 4) return;
        packet.transport = 1;
    }
    memcpy(packet.source, frame->payload + 10, sizeof(packet.source));
    packet.rssi = frame->rx_ctrl.rssi;
    packet.channel = frame->rx_ctrl.channel;
    (void)xQueueSend(scout_rid_inbox, &packet, 0);
}

static void scout_rid_suspend(void) {
    if (scout_rid_wifi_saved) {
        (void)esp_wifi_set_promiscuous(false);
        if (scout_rid && scout_rid->ble_enabled) scout_rid_ble_close();
        (void)esp_wifi_set_promiscuous_rx_cb(NULL);
        (void)esp_wifi_set_promiscuous_filter(&scout_rid_saved_filter);
        (void)esp_wifi_set_band_mode(scout_rid_saved_band);
        (void)esp_wifi_set_promiscuous(true);
        scout_rid_wifi_saved = false;
        rx_ready = false;
    }
}

static void scout_rid_stop(void) {
    scout_rid_suspend();
    free(scout_rid);
    scout_rid = NULL;
}

static void scout_rid_start(void) {
    if (scout_rid_wifi_saved) return;
    if (!scout_rid)
        scout_rid = heap_caps_calloc(1, sizeof(*scout_rid), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    /* Boards without PSRAM (NiceMCU C5 Mini, Waveshare ESP32-C5-LCD-1.47): the ~1 KB state fits internal RAM. */
    if (!scout_rid)
        scout_rid = heap_caps_calloc(1, sizeof(*scout_rid), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!scout_rid) return;
    if (!scout_rid_inbox) scout_rid_inbox = xQueueCreate(12, sizeof(scout_rid_packet_t));
    if (!scout_rid_inbox || esp_wifi_get_promiscuous_filter(&scout_rid_saved_filter) ||
        esp_wifi_get_band_mode(&scout_rid_saved_band)) {
        scout_rid_stop();
        return;
    }
    xQueueReset(scout_rid_inbox);
    atomic_store_explicit(&scout_rid_wifi_frames, 0, memory_order_relaxed);
    scout_rid_wifi_saved = true;
    const wifi_promiscuous_filter_t filter = {.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT};
    if (esp_wifi_set_band_mode(WIFI_BAND_MODE_AUTO) ||
        esp_wifi_set_channel(6, WIFI_SECOND_CHAN_NONE) ||
        esp_wifi_set_promiscuous_filter(&filter) ||
        esp_wifi_set_promiscuous_rx_cb(scout_rid_wifi_receive)) {
        scout_rid_stop();
        return;
    }
    scout_rid->ble_enabled = scout_rid_ble_init();
    scout_rid->ble_window = false;
    scout_rid->channel_until = 0;
    scout_rid->listen_since = 0;
    scout_rid->window_until = esp_timer_get_time() + 2000000;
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

static void scout_rid_poll(int64_t now) {
    if (!scout_rid) return;
    scout_rid_packet_t packet;
    for (unsigned i = 0; i < 12 && xQueueReceive(scout_rid_inbox, &packet, 0); ++i)
        scout_rid_record(packet, now);
    scout_rid_finish_window(now);
    static const uint8_t channels[] = {6,149,1,11,6,149,36,44,6,149,153,157,
                                       6,149,161,165,2,3,4,5,7,8,9,10,12,13,40,48};
    /* The C5 has one RF path. Give Wi-Fi and Bluetooth dedicated listening windows. */
    if (scout_rid->ble_enabled && now >= scout_rid->window_until) {
        if (scout_rid->ble_window) {
            scout_rid_ble_pause();
            (void)esp_wifi_set_promiscuous(true);
            scout_rid->ble_window = false;
            scout_rid->listen_since = 0;
            scout_rid->channel_until = 0;
        } else if (esp_wifi_set_promiscuous(false) == ESP_OK) {
            scout_rid->ble_window = scout_rid_ble_listen();
            if (scout_rid->ble_window) scout_rid->listen_since = now;
            else {
                (void)esp_wifi_set_promiscuous(true);
                scout_rid->listen_since = 0;
                scout_rid->channel_until = 0;
            }
        }
        scout_rid->window_until = now + 2000000;
    }
    if (!scout_rid->ble_window && now >= scout_rid->channel_until) {
        for (unsigned i = 0; i < sizeof(channels); ++i) {
            const uint8_t channel = channels[scout_rid->next_channel];
            scout_rid->next_channel = (scout_rid->next_channel + 1) % sizeof(channels);
            if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) continue;
            scout_rid->channel = channel;
            scout_rid->listen_since = now;
            scout_rid->channel_until = now + (channel == 6 || channel == 149 ? 477000 : 231000);
            break;
        }
        if (now >= scout_rid->channel_until) {
            scout_rid_stop();
            return;
        }
    }
}

static unsigned scout_rid_frames(void) {
    return atomic_load_explicit(&scout_rid_wifi_frames, memory_order_relaxed);
}
#else
static void scout_rid_start(void) {}
static void scout_rid_suspend(void) {}
static void scout_rid_stop(void) {}
static void scout_rid_poll(int64_t now) { (void)now; }
static unsigned scout_rid_frames(void) { return 0; }
static unsigned scout_rid_ble_frames(void) { return 0; }
#endif
