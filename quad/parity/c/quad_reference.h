/* SPDX-License-Identifier: GPL-3.0-only
 * FROZEN C reference: RF-WR's quad layer exactly as scout_quad.h had it at 883ad8a, before the Rust port.
 * Only the parity tests use it. Do not edit to make a test pass: the Rust must match this.
 * Everything between the markers is verbatim, less quad_skip_analog/digital (they read the live own link). After them: quad_msp_poll's frame loop and quad_command's
 * sscanf branch, unchanged except that UART reads, statics and replies became parameters and return values. */
#pragma once
#include <limits.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scout_digital.h"
/* ---- verbatim ---- */
#define QUAD_ANALOG_GUARD_MHZ 10  /* nearest preset channels sit 5-6 MHz apart */
/* Bench, 2026-11-27: an own analog VTX a few cm from the C5 still showed video sync with
 * the C5 tuned 13 and 27 MHz away (gone with the VTX off), so its default skip is wider. */
#define QUAD_OWN_ANALOG_SKIP_MHZ 30
#define QUAD_ANALOG_WIDTH 20
#define QUAD_DIGITAL_WIDTH 40     /* DJI O4 / Walksnail / HDZero widest common mode */
#define QUAD_VTXDEV_MSP 5         /* Betaflight vtxDevType_e: MSP VTX = HDZero, Walksnail */

/* The quad's own video link; mhz 0 = unknown. skip = analog-sweep skip, +- MHz. */
typedef struct { uint16_t mhz; uint8_t width; bool digital; uint8_t skip; } quad_own_t;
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
static uint8_t quad_crc8(uint8_t crc, const uint8_t *p, size_t n) {
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) crc = crc & 0x80 ? (uint8_t)((crc << 1) ^ 0xD5) : (uint8_t)(crc << 1);
    }
    return crc;
}

/* ---- end verbatim ---- */

/* quad_msp_poll's frame loop over bytes already read; returns true when a VTX_CONFIG set *fc. */
static bool quad_msp_bytes(uint8_t frame[64], unsigned *have_p, const uint8_t *in, int n, quad_own_t *fc) {
    unsigned have = *have_p;
    bool got = false;
    for (int i = 0; i < n; i++) {
        const uint8_t b = in[i];
        if (have == 0 && b != '$') continue;
        if ((have == 1 && b != 'M') || (have == 2 && b != '>')) { have = b == '$'; continue; }
        frame[have++] = b;
        if (have < 5) continue;
        const unsigned size = frame[3];
        if (size > 64 - 6) { have = 0; continue; }
        if (have < 6 + size) continue;
        uint8_t crc = 0;
        for (unsigned k = 3; k < 5 + size; k++) crc ^= frame[k];
        if (crc == frame[5 + size] && frame[4] == 88 && size >= 7) {
            const bool digital = frame[5] == QUAD_VTXDEV_MSP;
            *fc = quad_own_link(frame[10] | frame[11] << 8, digital, 0, 0);
            got = true;
        }
        have = 0;
    }
    *have_p = have;
    return got;
}

/* quad_command's "RWR OWN <args>" branch; args = line + 8. false = ERR own_args. */
static bool quad_parse_own(const char *args, quad_own_t *own) {
    char kind, extra;
    unsigned mhz, value = 0;
    const int fields = sscanf(args, "%u %c %u %c", &mhz, &kind, &value, &extra);
    const bool digital = kind == 'D';
    if (fields < 2 || fields > 3 || mhz < 4900 || mhz > 6400 || (kind != 'A' && kind != 'D') ||
        (fields == 3 && (value < 10 || value > 60)))
        return false;
    if (fields < 3) value = 0;
    *own = quad_own_link(mhz, digital, digital ? value : 0, digital ? 0 : value);
    return true;
}

/* quad_msp2_send with the UART write replaced by a copy into out; returns the bytes it would send. */
static size_t quad_msp2_frame(uint16_t cmd, const uint8_t *payload, uint16_t size, uint8_t out[41]) {
    uint8_t f[8 + 32 + 1] = {'$', 'X', '<', 0, cmd & 255, cmd >> 8, size & 255, size >> 8};
    if (size > 32) return 0;
    memcpy(f + 8, payload, size);
    f[8 + size] = quad_crc8(0, f + 3, 5 + size);
    memcpy(out, f, 9 + size);
    return 9 + size;
}
/* quad_set_text, same substitution. */
static size_t quad_text_frame(unsigned slot, const char *text, uint8_t out[41]) {
    uint8_t p[2 + 16] = {7 + slot, (uint8_t)strlen(text)};
    memcpy(p + 2, text, p[1]);
    return quad_msp2_frame(0x3007, p, 2 + p[1], out);
}

/* quad_step()'s view building from cyd_ui.h (883ad8a), verbatim except that the scout state it read
 * (scout.all.*, scout.control.*, scout_rid_live(), its statics, the global quad_zero) arrives as parameters. */
typedef struct {
    int64_t analog_at, analog_age_us;
    const char *analog_name; unsigned analog_mhz;
    int32_t analog_strength;
    scout_rf_hit_t digital;
    unsigned elrs_hops, dji_matches;
    int64_t elrs_at, dji_at;
    unsigned rid_live;
} quad_seen_t;
typedef struct { int64_t learned_analog_at; uint16_t zeroed_own; } quad_step_t;
static void quad_view_from(quad_step_t *st, quad_zero_t *zero, quad_own_t own, const quad_seen_t *seen, int64_t now, quad_view_t *out) {
#define quad_zero (*zero)
#define zeroed_own st->zeroed_own
#define learned_analog_at st->learned_analog_at
    quad_view_t v = {.own = own};
    /* A new own channel from the FC means a new VTX picture: zero again. */
    if (v.own.mhz != zeroed_own) { zeroed_own = v.own.mhz; quad_zero_start(&quad_zero, now); }
    const bool zeroing = now < quad_zero.until;
    /* Re-check here too: the own link may have been set after the detection was made. */
    if (seen->analog_at && now - seen->analog_at < seen->analog_age_us) {
        const unsigned ch_mhz = seen->analog_mhz;
        const int32_t strength = seen->analog_strength;
        if (zeroing && seen->analog_at != learned_analog_at) {
            quad_zero_learn(&quad_zero, ch_mhz, strength);
            learned_analog_at = seen->analog_at;
        }
        if (!quad_skip_analog_link(own, ch_mhz) && !quad_zero_masks(&quad_zero, ch_mhz, strength))
            v.analog_name = seen->analog_name, v.analog_mhz = ch_mhz, v.analog_strength = strength;
    }
    const scout_rf_hit_t rf = seen->digital;
    if (rf.kind && rf.mhz) {
        const int32_t contrast = (int32_t)rf.contrast;
        if (zeroing) quad_zero_learn(&quad_zero, rf.mhz, contrast);
        if (!quad_skip_digital_link(own, rf.mhz) && !quad_zero_masks(&quad_zero, rf.mhz, contrast))
            v.digital_kind = rf.kind, v.digital_mhz = rf.mhz, v.digital_width_khz = rf.width_khz, v.digital_contrast = rf.contrast;
    }
    const bool elrs = seen->elrs_hops >= 2 && now - seen->elrs_at < 8000000;
    const bool dji = seen->dji_matches >= 2 && now - seen->dji_at < 8000000;
    if (zeroing) quad_zero.elrs |= elrs, quad_zero.dji |= dji;
    v.elrs = elrs && !quad_zero.elrs;
    v.dji = dji && !quad_zero.dji;
    v.rid = seen->rid_live;   /* OSD presence, not the 30 s sighting history. */
    v.zeroing = zeroing;
    v.zero_left = zeroing ? (unsigned)((quad_zero.until - now + 999999) / 1000000) : 0;
    *out = v;
#undef quad_zero
#undef zeroed_own
#undef learned_analog_at
}
