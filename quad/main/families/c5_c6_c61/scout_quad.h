/* SPDX-License-Identifier: GPL-3.0-only
 * RF-WR quad: FPV Scout's all-signal scan, reported into the Betaflight OSD.
 *
 * Betaflight 4.5+ shows four 16-character "Custom message" OSD elements set by
 * MSP2_SET_TEXT (0x3007, text types 7..10; RAM only, never saved). The scanner
 * also polls MSP_VTX_CONFIG (88) for the quad's own video link so its own VTX,
 * inches away, is skipped instead of reported as a contact. A manual own link
 * (USB console "RWR OWN ...", kept in NVS) overrides the FC for VTXs that do
 * not report a frequency, such as DJI O3/O4 or a button-set analog VTX.
 */
#pragma once
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/uart.h"
#include "esp_timer.h"
#include "nvs.h"

#define QUAD_UART UART_NUM_1
#define QUAD_RID_EVERY 4          /* Remote ID listens (4.1 s) on every 4th pass: other passes take ~4 s, not ~8 s */
extern bool rust_rfwr_rid_due(unsigned pass, unsigned every);
#define QUAD_SEND_US 250000LL     /* changed lines go out at most 4x a second */
#define QUAD_REFRESH_US 2000000LL /* unchanged lines are re-sent: the FC forgets them on reboot */
#define QUAD_VTX_POLL_US 2000000LL
#define QUAD_VTX_STALE_US 10000000LL
#define QUAD_ANALOG_GUARD_MHZ 10  /* nearest preset channels sit 5-6 MHz apart */
/* Bench, 2026-11-27: an own analog VTX a few cm from the C5 still showed video sync with
 * the C5 tuned 13 and 27 MHz away (gone with the VTX off), so its default skip is wider. */
#define QUAD_OWN_ANALOG_SKIP_MHZ 30
#define QUAD_ANALOG_WIDTH 20
#define QUAD_DIGITAL_WIDTH 40     /* DJI O4 / Walksnail / HDZero widest common mode */
#define QUAD_VTXDEV_MSP 5         /* Betaflight vtxDevType_e: MSP VTX = HDZero, Walksnail */

/* The quad's own video link; mhz 0 = unknown. skip = analog-sweep skip, +- MHz. */
typedef struct { uint16_t mhz; uint8_t width; bool digital; uint8_t skip; } quad_own_t;
static quad_own_t quad_fc, quad_manual;

static quad_own_t quad_own(void) { return quad_manual.mhz ? quad_manual : quad_fc; }

/* What one OSD frame says; filled from the scout state, formatted by quad_lines(). */
typedef struct {
    quad_own_t own;
    const char *analog_name; unsigned analog_mhz;  /* analog video lock, NULL = none */
    int32_t analog_strength;                        /* peak over floor, 0.01 dB; INT32_MIN = unknown */
    unsigned digital_kind, digital_mhz, digital_width_khz;
    uint32_t digital_contrast;                      /* 0.01 dB, 0 = unknown */
    bool elrs, dji;
    unsigned rid;
    bool zeroing;                                   /* startup zeroing: show only that */
    unsigned zero_left;                             /* seconds left while zeroing */
} quad_view_t;

static unsigned quad_distance(unsigned a, unsigned b) { return (unsigned)abs((int)a - (int)b); }

/* Occupied bands touch; overlap does not prove interference. */
static bool quad_overlaps(quad_own_t own, unsigned mhz, unsigned width_mhz) {
    return own.mhz && mhz && quad_distance(own.mhz, mhz) * 2 < own.width + width_mhz;
}

static unsigned quad_max(unsigned a, unsigned b) { return a > b ? a : b; }

/* Analog sweep. A digital own link cannot fake video sync, so only its centre is skipped
 * (a wider skip would hide an analog intruder next to it). An own analog VTX leaks sync
 * into neighbouring channels at close range, so it gets its configurable skip. */
static bool quad_skip_analog_link(quad_own_t own, unsigned mhz) {
    return own.mhz && quad_distance(own.mhz, mhz) <= quad_max(own.skip, QUAD_ANALOG_GUARD_MHZ);
}

/* The wideband digital probe sees the whole own link, including an own analog FM carrier. */
static bool quad_skip_digital_link(quad_own_t own, unsigned mhz) {
    const unsigned guard = quad_max(quad_max(own.skip, own.width / 2), QUAD_ANALOG_GUARD_MHZ);
    return own.mhz && quad_distance(own.mhz, mhz) <= guard;
}

static quad_own_t quad_own_link(unsigned mhz, bool digital, unsigned width, unsigned skip) {
    return (quad_own_t){mhz, width ? width : (digital ? QUAD_DIGITAL_WIDTH : QUAD_ANALOG_WIDTH), digital,
                        skip ? skip : (digital ? QUAD_ANALOG_GUARD_MHZ : QUAD_OWN_ANALOG_SKIP_MHZ)};
}

static bool quad_skip_analog(unsigned mhz) { return quad_skip_analog_link(quad_own(), mhz); }
static bool quad_skip_digital(unsigned mhz) { return quad_skip_digital_link(quad_own(), mhz); }

/* Betaflight keeps 16 characters per custom message; longer text is clipped here. */
static void quad_line(char out[17], const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(out, 17, fmt, args);
    va_end(args);
    /* An empty custom message shows the literal "CUSTOM_MSGn", so blank with a space. */
    if (!out[0]) strcpy(out, " ");
}

/* Strength as Betaflight draws RSSI: SYM_RSSI (0x01, the antenna glyph; custom messages are copied to the OSD
 * unfiltered) and a number. The number is dB over the noise floor from contrast in 0.01 dB, not dBm: the C5 is
 * not calibrated for absolute power. Returns 0 for unknown, else 1-99. */
#define QUAD_SYM_RSSI '\x01'
static unsigned quad_db(int32_t contrast) {
    if (contrast == INT32_MIN || contrast < 100) return 0;
    return contrast >= 9900 ? 99 : (unsigned)contrast / 100;
}

/* One name per frequency. The scanner's channel list holds every band, so one VTX could show as A4 (5805)
 * on one pass and R5 (5806) on the next. Pick by fixed band priority (Raceband, Fatshark, A, B, E) among
 * channels within 3 MHz, and show that channel's frequency, so a VTX keeps one name. */
static void quad_channel(unsigned mhz, char name[3], unsigned *shown_mhz) {
    static const char bands[] = "RFABE";
    static const uint16_t table[5][8] = {
        {5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917},   /* R */
        {5740, 5760, 5780, 5800, 5820, 5840, 5860, 5880},   /* F */
        {5865, 5845, 5825, 5805, 5785, 5765, 5745, 5725},   /* A */
        {5733, 5752, 5771, 5790, 5809, 5828, 5847, 5866},   /* B */
        {5705, 5685, 5665, 5645, 5885, 5905, 5925, 5945},   /* E */
    };
    for (unsigned b = 0; b < 5; b++)
        for (unsigned c = 0; c < 8; c++)
            if (quad_distance(table[b][c], mhz) <= 3) {
                name[0] = bands[b]; name[1] = (char)('1' + c); name[2] = '\0';
                *shown_mhz = table[b][c];
                return;
            }
    strcpy(name, "?"); *shown_mhz = mhz;
}
/* OSD block: custom messages 1-4 at column 22, rows 3-6, right of Betaflight's horizon sidebar (bar at column 21,
 * rows 3-9 for the default sidebar position 14,6), so lines are at most QUAD_COLS characters; DETECTED (8) runs
 * into column 29. While zeroing: RFWR, ZEROING and the seconds left. Then line 1 is RFWR ON (line 2 NOVTX,
 * steady, when the own channel is unknown and nothing is detected). Contacts take lines 2-3, most urgent first: a video contact is "AV R3" then
 * "5732<RSSI>21"; else RC and RID one line each. Contacts stay visible; only DETECTED on line 4 blinks.
 * What does not fit is dropped. */
#define QUAD_COLS 7
#define QUAD_BLINK_ON_US 1000000LL    /* slow blink, easy to read: 1 s on, 0.5 s off */
#define QUAD_BLINK_PERIOD_US 1500000LL
static void quad_lines(const quad_view_t *v, bool blink_off, char out[4][17]) {
    unsigned db, k = 0;
    char rows[2][17];
    if (v->zeroing) {
        quad_line(out[0], "RFWR");
        quad_line(out[1], "ZEROING");
        quad_line(out[2], "%u", v->zero_left);
        quad_line(out[3], "");
        return;
    }
    quad_line(out[0], "RFWR ON");
    if (v->analog_name) {
        char name[3];
        unsigned mhz;
        quad_channel(v->analog_mhz, name, &mhz);
        quad_line(rows[k++], "AV %s", name);
        db = quad_db(v->analog_strength);
        if (db) quad_line(rows[k++], "%u%c%u", mhz, QUAD_SYM_RSSI, db);
        else quad_line(rows[k++], "%u", mhz);
    }
    if (v->digital_kind && !k) {
        quad_line(rows[k++], "DV %s", v->digital_kind == SCOUT_RF_O4 ? "O4" : v->digital_kind == SCOUT_RF_AVATAR ? "WS" :
                                      v->digital_kind == SCOUT_RF_DJI ? "DJI" : "?");
        db = quad_db(v->digital_contrast > INT32_MAX ? INT32_MAX : (int32_t)v->digital_contrast);
        if (db) quad_line(rows[k++], "%u%c%u", v->digital_mhz, QUAD_SYM_RSSI, db);
        else quad_line(rows[k++], "%u", v->digital_mhz);
    }
    /* RC fits 7 characters only for one type; both show as RC 2. */
    if ((v->elrs || v->dji) && k < 2) quad_line(rows[k++], v->elrs && v->dji ? "RC 2" : v->elrs ? "RC ELRS" : "RC DJI");
    /* Remote ID counts recent reports, not aircraft: one drone broadcasts many. */
    if (v->rid && k < 2) quad_line(rows[k++], "RID %u", v->rid > 9 ? 9 : v->rid);
    if (!k && !v->own.mhz) quad_line(rows[0], "NOVTX");   /* steady: the own-channel skip is off */
    for (unsigned i = 0; i < 2; i++) {
        if (!k && !v->own.mhz && !i) strcpy(out[1], rows[0]);
        else if (i < k) strcpy(out[1 + i], rows[i]);
        else quad_line(out[1 + i], "");
    }
    quad_line(out[3], k && !blink_off ? "DETECTED" : "");
}
/* Keep a new contact visible for a full on-period, regardless of blink phase. */
typedef struct { uint64_t contacts; int64_t visible_until; } quad_blink_t;
static bool quad_blink_off(quad_blink_t *blink, const quad_view_t *v, int64_t now) {
    const uint64_t contacts = v->zeroing ? 0 : (uint64_t)v->analog_mhz |
        ((uint64_t)v->digital_mhz << 13) | ((uint64_t)v->digital_kind << 26) |
        ((uint64_t)v->elrs << 29) | ((uint64_t)v->dji << 30) | ((uint64_t)v->rid << 31);
    if (contacts != blink->contacts) {
        blink->contacts = contacts;
        blink->visible_until = contacts ? now + QUAD_BLINK_ON_US : 0;
    }
    return now >= blink->visible_until && now % QUAD_BLINK_PERIOD_US >= QUAD_BLINK_ON_US;
}

/* Bench timing only: no allocations, radio changes or periodic console traffic. */
typedef struct {
    int64_t phase_since, cycle_since, ui_at;
    uint32_t phase_last[4], cycle_last, cycle_max, cycles, ui_gap_max;
} quad_perf_t;
static quad_perf_t quad_perf;
static bool quad_analog_debug;
static void quad_perf_phase(unsigned before, unsigned after, int64_t now) {
    if (!quad_perf.phase_since) quad_perf.phase_since = quad_perf.cycle_since = now;
    if (before == after) return;
    quad_perf.phase_last[before] = (uint32_t)(now - quad_perf.phase_since);
    quad_perf.phase_since = now;
    if (after == 0) {
        quad_perf.cycle_last = (uint32_t)(now - quad_perf.cycle_since);
        if (quad_perf.cycle_last > quad_perf.cycle_max) quad_perf.cycle_max = quad_perf.cycle_last;
        quad_perf.cycle_since = now;
        quad_perf.cycles++;
    }
}
static void quad_perf_ui(int64_t now) {
    if (quad_perf.ui_at && now - quad_perf.ui_at > quad_perf.ui_gap_max)
        quad_perf.ui_gap_max = (uint32_t)(now - quad_perf.ui_at);
    quad_perf.ui_at = now;
}

/* Startup zeroing. For QUAD_ZERO_US after boot (and after the FC reports a new VTX channel, or "RWR ZERO")
 * every detection is learned instead of shown: the own VTX's spurious emissions (bench: analog locks and an
 * "O4" 150 MHz below an own VTX on 5880, which the +-30 MHz own-channel skip cannot reach) and the quad's own
 * ELRS. Afterwards a hit within QUAD_ZERO_NEAR_MHZ of a learned spot stays hidden unless it is QUAD_ZERO_MARGIN
 * stronger, and control-link types seen while zeroing stay hidden. Limit: a real transmitter on during
 * zeroing is learned too, and other ELRS pilots are hidden once our own ELRS is (ELRS hops, no frequency). */
#define QUAD_ZERO_US 10000000LL   /* ~one scan pass: enough since every shortlisted channel is learned; ELRS may need another */
#define QUAD_ZERO_NEAR_MHZ 10
#define QUAD_ZERO_MARGIN 1500     /* 0.01 dB: 15 dB; one ghost swung 6-27 dB between locks (bench) */
#define QUAD_ZERO_SPOTS 12
typedef struct { uint16_t mhz; int32_t strength; } quad_spot_t;
typedef struct {
    int64_t until;
    quad_spot_t spot[QUAD_ZERO_SPOTS];
    unsigned spots;
    bool elrs, dji;
} quad_zero_t;
static quad_zero_t quad_zero;

static void quad_zero_start(quad_zero_t *z, int64_t now) { *z = (quad_zero_t){.until = now + QUAD_ZERO_US}; }

static void quad_zero_learn(quad_zero_t *z, unsigned mhz, int32_t strength) {
    for (unsigned i = 0; i < z->spots; i++)
        if (quad_distance(z->spot[i].mhz, mhz) <= QUAD_ZERO_NEAR_MHZ) {
            if (strength > z->spot[i].strength) z->spot[i].strength = strength;
            return;
        }
    if (z->spots < QUAD_ZERO_SPOTS) z->spot[z->spots++] = (quad_spot_t){(uint16_t)mhz, strength};
}

/* True when a hit should stay hidden. Unknown strength (INT32_MIN) cannot prove it got stronger. */
static bool quad_zero_masks(const quad_zero_t *z, unsigned mhz, int32_t strength) {
    for (unsigned i = 0; i < z->spots; i++) {
        if (quad_distance(z->spot[i].mhz, mhz) > QUAD_ZERO_NEAR_MHZ) continue;
        if (strength == INT32_MIN || z->spot[i].strength == INT32_MIN) return true;
        if (strength < z->spot[i].strength + QUAD_ZERO_MARGIN) return true;
    }
    return false;
}
static void quad_selftest(void) {
    const quad_own_t analog = quad_own_link(5806, false, 0, 0), digital = quad_own_link(5800, true, 0, 0);
    quad_blink_t blink = {0};
    quad_view_t contact = {.rid = 1};
    assert(!quad_blink_off(&blink, &contact, 1250000)); /* first seen during blink-off */
    assert(!quad_blink_off(&blink, &contact, 2249999));
    assert(quad_blink_off(&blink, &contact, 2750000)); /* unchanged contacts still blink */
    contact.rid = 0;
    (void)quad_blink_off(&blink, &contact, 2800000);
    contact.rid = 1;
    assert(!quad_blink_off(&blink, &contact, 2800001)); /* reacquisition */
    char l[4][17];
    assert(analog.width == 20 && analog.skip == 30 && digital.width == 40 && digital.skip == 10);
    quad_lines(&(quad_view_t){.own = analog}, false, l);
    assert(!strcmp(l[0], "RFWR ON") && !strcmp(l[1], " ") && !strcmp(l[3], " "));
    quad_lines(&(quad_view_t){0}, false, l);
    assert(!strcmp(l[0], "RFWR ON") && !strcmp(l[1], "NOVTX") && !strcmp(l[3], " "));
    quad_lines(&(quad_view_t){.own = analog, .zeroing = true, .zero_left = 4, .elrs = true}, false, l);
    assert(!strcmp(l[0], "RFWR") && !strcmp(l[1], "ZEROING") && !strcmp(l[2], "4") && !strcmp(l[3], " "));
    quad_lines(&(quad_view_t){.own = analog, .analog_name = "R3", .analog_mhz = 5732, .analog_strength = 2150, .rid = 2}, false, l);
    assert(!strcmp(l[0], "RFWR ON") && !strcmp(l[1], "AV R3") && !strcmp(l[2], "5732\x01" "21") && !strcmp(l[3], "DETECTED"));
    quad_lines(&(quad_view_t){.own = analog, .analog_name = "R3", .analog_mhz = 5732, .analog_strength = 2150, .rid = 2}, true, l);
    assert(!strcmp(l[0], "RFWR ON") && !strcmp(l[1], "AV R3") && !strcmp(l[2], "5732\x01" "21") && !strcmp(l[3], " "));   /* only DETECTED blinks */
    /* One video contact fills lines 2-3; DV, RC and RID are dropped. Unknown strength = no number. */
    quad_lines(&(quad_view_t){.own = analog, .analog_name = "F1", .analog_mhz = 5740, .analog_strength = INT32_MIN,
                              .digital_kind = SCOUT_RF_AVATAR, .digital_mhz = 5795, .digital_contrast = 3500,
                              .rid = 12, .elrs = true}, false, l);
    assert(!strcmp(l[1], "AV F1") && !strcmp(l[2], "5740") && !strcmp(l[3], "DETECTED"));
    quad_lines(&(quad_view_t){.own = analog, .digital_kind = SCOUT_RF_O4, .digital_mhz = 5795, .digital_contrast = 1400}, false, l);
    assert(!strcmp(l[1], "DV O4") && !strcmp(l[2], "5795\x01" "14"));
    quad_lines(&(quad_view_t){.own = analog, .digital_kind = SCOUT_RF_DJI, .digital_mhz = 5790, .digital_contrast = 1400}, false, l);
    assert(!strcmp(l[1], "DV DJI") && !strcmp(l[2], "5790\x01" "14"));   /* SignalScout's DJI-like link */
    quad_lines(&(quad_view_t){.own = analog, .rid = 12, .elrs = true, .dji = true}, false, l);
    assert(!strcmp(l[1], "RC 2") && !strcmp(l[2], "RID 9") && !strcmp(l[3], "DETECTED"));
    for (unsigned i = 0; i < 3; i++) assert(strlen(l[i]) <= QUAD_COLS);
    char ch[3]; unsigned chm;
    quad_channel(5805, ch, &chm); assert(!strcmp(ch, "R5") && chm == 5806);   /* A4 and R5 read the same */
    quad_channel(5806, ch, &chm); assert(!strcmp(ch, "R5") && chm == 5806);
    quad_channel(5740, ch, &chm); assert(!strcmp(ch, "F1") && chm == 5740);
    quad_channel(5733, ch, &chm); assert(!strcmp(ch, "R3") && chm == 5732);   /* R3 beats B1 */
    quad_channel(5725, ch, &chm); assert(!strcmp(ch, "A8") && chm == 5725);
    quad_channel(5600, ch, &chm); assert(!strcmp(ch, "?") && chm == 5600);    quad_zero_t z;
    quad_zero_start(&z, 0);
    assert(z.until == QUAD_ZERO_US && z.spots == 0);
    quad_zero_learn(&z, 5725, 1500);
    quad_zero_learn(&z, 5733, 2500);              /* same spot: keeps the stronger reading */
    quad_zero_learn(&z, 5640, INT32_MIN);
    assert(z.spots == 2 && z.spot[0].strength == 2500);
    assert(quad_zero_masks(&z, 5728, 3999) && !quad_zero_masks(&z, 5728, 4000));   /* +15 dB breaks through */
    assert(quad_zero_masks(&z, 5728, INT32_MIN) && !quad_zero_masks(&z, 5740, 100));
    assert(quad_zero_masks(&z, 5645, 9000));      /* learned with unknown strength: always hidden */
    assert(quad_db(INT32_MIN) == 0 && quad_db(99) == 0 && quad_db(100) == 1 && quad_db(2080) == 20 && quad_db(12000) == 99);
    /* Overlap uses both widths: 20 + 20 MHz, then 40 + 20 MHz around a digital own link. */
    assert(quad_overlaps(analog, 5825, 20) && !quad_overlaps(analog, 5826, 20));
    assert(quad_overlaps(digital, 5829, 20) && !quad_overlaps(digital, 5830, 20));
    assert(!quad_overlaps((quad_own_t){0}, 5800, 20));
    /* Analog sweep: +-30 around an own analog VTX (or its set skip), +-10 around a digital one. */
    assert(quad_skip_analog_link(analog, 5836) && !quad_skip_analog_link(analog, 5837));
    assert(quad_skip_analog_link(digital, 5810) && !quad_skip_analog_link(digital, 5811));
    const quad_own_t narrow = quad_own_link(5806, false, 0, 15);
    assert(quad_skip_analog_link(narrow, 5821) && !quad_skip_analog_link(narrow, 5822));
    /* Digital probe: the wider of the skip and half the width; +-30 analog, +-20 digital. */
    assert(quad_skip_digital_link(analog, 5776) && !quad_skip_digital_link(analog, 5775));
    assert(quad_skip_digital_link(digital, 5780) && !quad_skip_digital_link(digital, 5779));
    assert(!quad_skip_analog_link((quad_own_t){0}, 5800) && !quad_skip_digital_link((quad_own_t){0}, 5800));
    printf("RWR quad selftest OK\n");
}

static void quad_own_describe(char out[24], quad_own_t own) {
    if (own.mhz) snprintf(out, 24, "%u %c%u skip%u", own.mhz, own.digital ? 'D' : 'A', own.width, own.skip);
    else strcpy(out, "none");
}

static void quad_own_load(void) {
    nvs_handle_t nvs;
    size_t size = sizeof quad_manual;
    if (nvs_open("rfwr", NVS_READONLY, &nvs) != ESP_OK) return;
    if (nvs_get_blob(nvs, "own", &quad_manual, &size) != ESP_OK || size != sizeof quad_manual)
        quad_manual = (quad_own_t){0};
    nvs_close(nvs);
}

static bool quad_own_save(void) {
    nvs_handle_t nvs;
    if (nvs_open("rfwr", NVS_READWRITE, &nvs) != ESP_OK) return false;
    esp_err_t err = quad_manual.mhz ? nvs_set_blob(nvs, "own", &quad_manual, sizeof quad_manual)
                                    : nvs_erase_key(nvs, "own");
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    return err == ESP_OK;
}

/* USB console: RWR OWN <mhz> A [skip] | RWR OWN <mhz> D [width] | RWR OWN OFF | RWR OWN? */
static bool quad_command(const char *line) {
    char answer[240], kind, extra, manual[32], fc[32], used[32];
    unsigned mhz, value = 0;
    if (!strcmp(line, "RWR OWN?")) {
        quad_own_describe(manual, quad_manual);
        quad_own_describe(fc, quad_fc);
        quad_own_describe(used, quad_own());
        snprintf(answer, sizeof answer, "RWR OWN using=%s manual=%s fc=%s\n", used, manual, fc);
        reply(answer);
        return true;
    }
    if (!strcmp(line, "RWR AV DEBUG ON") || !strcmp(line, "RWR AV DEBUG OFF")) {
        quad_analog_debug = !strcmp(line, "RWR AV DEBUG ON");
        reply("OK\n");
        return true;
    }
    if (!strcmp(line, "RWR PERF?")) {
        char answer[320];
        snprintf(answer, sizeof answer,
                 "RWRPERF cycles=%lu cycle_us=%lu max_cycle_us=%lu analog_us=%lu digital_us=%lu control_us=%lu rid_us=%lu ui_gap_max_us=%lu heap_min=%u rid_live=%u rid_history=%u\n",
                 (unsigned long)quad_perf.cycles, (unsigned long)quad_perf.cycle_last,
                 (unsigned long)quad_perf.cycle_max, (unsigned long)quad_perf.phase_last[0],
                 (unsigned long)quad_perf.phase_last[1], (unsigned long)quad_perf.phase_last[2],
                 (unsigned long)quad_perf.phase_last[3], (unsigned long)quad_perf.ui_gap_max,
                 (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 scout_rid_live(esp_timer_get_time()), scout_rid_recent(esp_timer_get_time()));
        reply(answer);
        return true;
    }
    if (!strcmp(line, "RWR ZERO")) {
        quad_zero_start(&quad_zero, esp_timer_get_time());
        reply("OK zeroing 10 s\n");
        return true;
    }
    if (!strcmp(line, "RWR ZERO?")) {
        char spots[160] = "";
        size_t at = 0;
        for (unsigned i = 0; i < quad_zero.spots && at < sizeof spots - 16; i++)
            at += (size_t)snprintf(spots + at, sizeof spots - at, " %u/%ld", quad_zero.spot[i].mhz, (long)quad_zero.spot[i].strength);
        snprintf(answer, sizeof answer, "RWR ZERO %s spots=%u%s elrs=%u dji=%u\n", esp_timer_get_time() < quad_zero.until ? "active" : "done",
                 quad_zero.spots, spots, quad_zero.elrs, quad_zero.dji);
        reply(answer);
        return true;
    }
    if (!strcmp(line, "RWR OWN OFF")) {
        quad_manual = (quad_own_t){0};
        reply(quad_own_save() ? "OK\n" : "ERR own_save\n");
        return true;
    }
    if (strncmp(line, "RWR OWN ", 8)) return false;
    const int fields = sscanf(line + 8, "%u %c %u %c", &mhz, &kind, &value, &extra);
    const bool digital = kind == 'D';
    /* 4900-6400 covers Ascent's band; a link outside what the C5 scans just clears NOVTX and skips nothing */
    if (fields < 2 || fields > 3 || mhz < 4900 || mhz > 6400 || (kind != 'A' && kind != 'D') ||
        (fields == 3 && (value < 10 || value > 60))) {
        reply("ERR own_args (RWR OWN <4900-6400> A [skip 10-60] | D [width 10-60] | OFF | ?)\n");
        return true;
    }
    if (fields < 3) value = 0;
    quad_manual = quad_own_link(mhz, digital, digital ? value : 0, digital ? 0 : value);
    reply(quad_own_save() ? "OK\n" : "ERR own_save\n");
    return true;
}

static uint8_t quad_crc8(uint8_t crc, const uint8_t *p, size_t n) {
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) crc = crc & 0x80 ? (uint8_t)((crc << 1) ^ 0xD5) : (uint8_t)(crc << 1);
    }
    return crc;
}

static void quad_msp2_send(uint16_t cmd, const uint8_t *payload, uint16_t size) {
    uint8_t f[8 + 32 + 1] = {'$', 'X', '<', 0, cmd & 255, cmd >> 8, size & 255, size >> 8};
    if (size > 32) return;
    memcpy(f + 8, payload, size);
    f[8 + size] = quad_crc8(0, f + 3, 5 + size);
    uart_write_bytes(QUAD_UART, f, 9 + size);
}

static void quad_set_text(unsigned slot, const char *text) {
    uint8_t p[2 + 16] = {7 + slot, (uint8_t)strlen(text)};
    memcpy(p + 2, text, p[1]);
    quad_msp2_send(0x3007, p, 2 + p[1]);
}

/* Read MSP v1 replies; only MSP_VTX_CONFIG is used. */
static void quad_msp_poll(int64_t now) {
    static uint8_t frame[64];
    static unsigned have;
    static int64_t vtx_at;
    uint8_t in[64];
    int n = uart_read_bytes(QUAD_UART, in, sizeof in, 0);
    for (int i = 0; i < n; i++) {
        const uint8_t b = in[i];
        if (have == 0 && b != '$') continue;
        if ((have == 1 && b != 'M') || (have == 2 && b != '>')) { have = b == '$'; continue; }
        frame[have++] = b;
        if (have < 5) continue;
        const unsigned size = frame[3];
        if (size > sizeof frame - 6) { have = 0; continue; }
        if (have < 6 + size) continue;
        uint8_t crc = 0;
        for (unsigned k = 3; k < 5 + size; k++) crc ^= frame[k];
        if (crc == frame[5 + size] && frame[4] == 88 && size >= 7) {
            /* Payload: type, band, channel, power, pitmode, freq (u16 LE), ... */
            const bool digital = frame[5] == QUAD_VTXDEV_MSP;
            quad_fc = quad_own_link(frame[10] | frame[11] << 8, digital, 0, 0);
            vtx_at = now;
        }
        have = 0;
    }
    if (vtx_at && now - vtx_at > QUAD_VTX_STALE_US) quad_fc = (quad_own_t){0}, vtx_at = 0;
}

static void quad_init(void) {
    quad_selftest();
    quad_zero_start(&quad_zero, esp_timer_get_time());
    quad_own_load();
    const uart_config_t cfg = {.baud_rate = CONFIG_SCOUT_QUAD_MSP_BAUD, .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT};
    if (uart_driver_install(QUAD_UART, 256, 512, 0, NULL, 0) != ESP_OK ||
        uart_param_config(QUAD_UART, &cfg) != ESP_OK ||
        uart_set_pin(QUAD_UART, CONFIG_SCOUT_QUAD_MSP_TX, CONFIG_SCOUT_QUAD_MSP_RX,
                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK)
        printf("RWR quad MSP UART init failed\n");
}
