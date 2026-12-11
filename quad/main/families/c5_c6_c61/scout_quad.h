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
/* Own-link widths and skips (analog: 20 MHz, skip +-30, because an own VTX a few cm away leaked sync 13 and
 * 27 MHz off on the bench; digital: 40 MHz, +-10) are in rust-scout/src/quad.rs. */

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

/* Logic below lives in rust-scout/src/quad.rs; quad/parity checks it against the C it replaced. */
extern quad_own_t rust_quad_own_link(unsigned mhz, bool digital, unsigned width, unsigned skip);
extern bool rust_quad_overlaps(quad_own_t own, unsigned mhz, unsigned width_mhz);
extern bool rust_quad_skip_analog_link(quad_own_t own, unsigned mhz);
extern bool rust_quad_skip_digital_link(quad_own_t own, unsigned mhz);
_Static_assert(sizeof(quad_own_t) == 6, "quad_own_t is shared with rust-scout");

static unsigned quad_distance(unsigned a, unsigned b) { return (unsigned)abs((int)a - (int)b); }
/* Occupied bands touch; overlap does not prove interference. */
static bool quad_overlaps(quad_own_t own, unsigned mhz, unsigned width_mhz) { return rust_quad_overlaps(own, mhz, width_mhz); }
/* Analog sweep: +-skip around an own analog VTX (it leaks sync), +-10 around a digital one. */
static bool quad_skip_analog_link(quad_own_t own, unsigned mhz) { return rust_quad_skip_analog_link(own, mhz); }
/* The wideband digital probe sees the whole own link: max(skip, width/2, 10). */
static bool quad_skip_digital_link(quad_own_t own, unsigned mhz) { return rust_quad_skip_digital_link(own, mhz); }
static quad_own_t quad_own_link(unsigned mhz, bool digital, unsigned width, unsigned skip) {
    return rust_quad_own_link(mhz, digital, width, skip);
}

static bool quad_skip_analog(unsigned mhz) { return quad_skip_analog_link(quad_own(), mhz); }
static bool quad_skip_digital(unsigned mhz) { return quad_skip_digital_link(quad_own(), mhz); }

/* OSD block: custom messages 1-4 at column 22, rows 3-6, right of Betaflight's horizon sidebar, so lines are at
 * most QUAD_COLS characters; DETECTED (8) runs into column 29. Text is built by rust-scout (quad.rs: lines()):
 * zeroing shows RFWR / ZEROING / seconds left; then RFWR ON, contacts on lines 2-3 ("AV R3" + "5732<RSSI>21",
 * else DV, RC, RID), NOVTX when the own channel is unknown, and DETECTED on line 4, the only part that blinks.
 * Strength = SYM_RSSI (0x01) + dB over the noise floor (not dBm). */
#define QUAD_COLS 7
#define QUAD_SYM_RSSI '\x01'
typedef struct { uint64_t contacts; int64_t visible_until; } quad_blink_t;
extern unsigned rust_quad_db(int32_t contrast);
extern void rust_quad_channel(unsigned mhz, char name[3], unsigned *shown_mhz);
extern void rust_quad_lines(const quad_view_t *v, bool blink_off, char out[4][17]);
extern bool rust_quad_blink_off(quad_blink_t *blink, const quad_view_t *v, int64_t now);
static unsigned quad_db(int32_t contrast) { return rust_quad_db(contrast); }
/* One name per frequency (band priority R F A B E within 3 MHz), so a VTX never flips between A4 and R5. */
static void quad_channel(unsigned mhz, char name[3], unsigned *shown_mhz) { rust_quad_channel(mhz, name, shown_mhz); }
static void quad_lines(const quad_view_t *v, bool blink_off, char out[4][17]) { rust_quad_lines(v, blink_off, out); }
/* Keep a new contact visible for a full on-period (1 s on, 0.5 s off), regardless of blink phase. */
static bool quad_blink_off(quad_blink_t *blink, const quad_view_t *v, int64_t now) { return rust_quad_blink_off(blink, v, now); }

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
/* QUAD_ZERO_NEAR_MHZ = 10 and QUAD_ZERO_MARGIN = 15 dB (one ghost swung 6-27 dB between locks) live in quad.rs. */
#define QUAD_ZERO_SPOTS 12
typedef struct { uint16_t mhz; int32_t strength; } quad_spot_t;
typedef struct {
    int64_t until;
    quad_spot_t spot[QUAD_ZERO_SPOTS];
    unsigned spots;
    bool elrs, dji;
} quad_zero_t;
_Static_assert(sizeof(quad_zero_t) == 112, "quad_zero_t is shared with rust-scout");
static quad_zero_t quad_zero;
extern void rust_quad_zero_start(quad_zero_t *z, int64_t now);
extern void rust_quad_zero_learn(quad_zero_t *z, unsigned mhz, int32_t strength);
extern bool rust_quad_zero_masks(const quad_zero_t *z, unsigned mhz, int32_t strength);

static void quad_zero_start(quad_zero_t *z, int64_t now) { rust_quad_zero_start(z, now); }
/* Learns a spot, or raises the one within QUAD_ZERO_NEAR_MHZ to the stronger reading. */
static void quad_zero_learn(quad_zero_t *z, unsigned mhz, int32_t strength) { rust_quad_zero_learn(z, mhz, strength); }
/* True when a hit should stay hidden. Unknown strength (INT32_MIN) cannot prove it got stronger. */
static bool quad_zero_masks(const quad_zero_t *z, unsigned mhz, int32_t strength) { return rust_quad_zero_masks(z, mhz, strength); }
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
extern bool rust_quad_parse_own(const char *args, quad_own_t *own);
static bool quad_command(const char *line) {
    char answer[240], manual[32], fc[32], used[32];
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
    quad_own_t own;
    /* 4900-6400 covers Ascent's band; a link outside what the C5 scans just clears NOVTX and skips nothing */
    if (!rust_quad_parse_own(line + 8, &own)) {
        reply("ERR own_args (RWR OWN <4900-6400> A [skip 10-60] | D [width 10-60] | OFF | ?)\n");
        return true;
    }
    quad_manual = own;
    reply(quad_own_save() ? "OK\n" : "ERR own_save\n");
    return true;
}

extern size_t rust_quad_text_frame(unsigned slot, const char *text, uint8_t out[41]);
/* MSP2_SET_TEXT (0x3007), text type 7 + slot = Betaflight custom message slot + 1. */
static void quad_set_text(unsigned slot, const char *text) {
    uint8_t f[41];
    const size_t n = rust_quad_text_frame(slot, text, f);
    if (n) uart_write_bytes(QUAD_UART, f, n);
}

/* Read MSP v1 replies; only MSP_VTX_CONFIG is used. */
typedef struct { uint8_t frame[64]; unsigned have; } quad_msp_t;
extern bool rust_quad_msp_feed(quad_msp_t *m, const uint8_t *bytes, size_t n, quad_own_t *own);
static void quad_msp_poll(int64_t now) {
    static quad_msp_t msp;
    static int64_t vtx_at;
    uint8_t in[64];
    const int n = uart_read_bytes(QUAD_UART, in, sizeof in, 0);
    if (n > 0 && rust_quad_msp_feed(&msp, in, (size_t)n, &quad_fc)) vtx_at = now;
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
