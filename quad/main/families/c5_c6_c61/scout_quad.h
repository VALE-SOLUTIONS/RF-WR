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
#include "nvs.h"

#define QUAD_UART UART_NUM_1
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
    unsigned digital_kind, digital_mhz, digital_width_khz;
    bool elrs, dji;
    unsigned rid;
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

/* Threat list (version 3 in tools/analog-osd-simulator.html): one signal per line, most urgent first,
 * into custom messages 1-4 top-down; unused lines are blanked. blink_off hides the overlap line, which
 * the caller toggles at 2 Hz (Betaflight cannot blink a custom message itself). */
static void quad_lines(const quad_view_t *v, bool blink_off, char out[4][17]) {
    const unsigned digital_w = (v->digital_width_khz + 999) / 1000;
    const bool hazard = (v->analog_name && quad_overlaps(v->own, v->analog_mhz, QUAD_ANALOG_WIDTH)) ||
                        (v->digital_kind && quad_overlaps(v->own, v->digital_mhz, digital_w));
    unsigned n = 0;
    if (hazard) {
        if (blink_off) quad_line(out[n++], "");
        else quad_line(out[n++], "!OVERLAP %u", v->own.mhz);
    }
    if (v->analog_name) quad_line(out[n++], "ANA %s %u", v->analog_name, v->analog_mhz);
    if (v->digital_kind)
        quad_line(out[n++], "DIG %s %u", v->digital_kind == SCOUT_RF_O4 ? "O4" :
                  v->digital_kind == SCOUT_RF_AVATAR ? "AVT" : "?", v->digital_mhz);
    if ((v->elrs || v->dji) && n < 4) quad_line(out[n++], "RC%s%s", v->elrs ? " ELRS" : "", v->dji ? " DJI" : "");
    /* Remote ID counts recent reports, not aircraft: one drone broadcasts many. */
    if (v->rid && n < 4) quad_line(out[n++], "RID %u REPORT%s", v->rid > 9 ? 9 : v->rid, v->rid == 1 ? "" : "S");
    if (!n) quad_line(out[n++], v->own.mhz ? "RWR CLR" : "RWR CLR NOVTX");
    while (n < 4) quad_line(out[n++], "");
}
static void quad_selftest(void) {
    const quad_own_t analog = quad_own_link(5806, false, 0, 0), digital = quad_own_link(5800, true, 0, 0);
    char l[4][17];
    assert(analog.width == 20 && analog.skip == 30 && digital.width == 40 && digital.skip == 10);
    quad_lines(&(quad_view_t){.own = analog, .elrs = true}, false, l);
    assert(!strcmp(l[0], "RC ELRS") && !strcmp(l[1], " ") && !strcmp(l[3], " "));
    quad_lines(&(quad_view_t){.own = analog}, false, l);
    assert(!strcmp(l[0], "RWR CLR") && !strcmp(l[1], " ") && !strcmp(l[3], " "));
    quad_lines(&(quad_view_t){0}, false, l);
    assert(!strcmp(l[0], "RWR CLR NOVTX"));
    quad_lines(&(quad_view_t){.own = analog, .analog_name = "A1", .analog_mhz = 5865, .rid = 1}, false, l);
    assert(!strcmp(l[0], "ANA A1 5865") && !strcmp(l[1], "RID 1 REPORT") && !strcmp(l[2], " "));
    /* Most urgent first; a fifth item (Remote ID here) does not fit and is dropped. */
    const quad_view_t busy = {.own = analog, .analog_name = "F5", .analog_mhz = 5820, .digital_kind = SCOUT_RF_O4,
                              .digital_mhz = 5795, .digital_width_khz = 20000, .rid = 12, .elrs = true, .dji = true};
    quad_lines(&busy, false, l);
    assert(!strcmp(l[0], "!OVERLAP 5806") && !strcmp(l[1], "ANA F5 5820") && !strcmp(l[2], "DIG O4 5795") &&
           !strcmp(l[3], "RC ELRS DJI"));
    quad_lines(&busy, true, l);
    assert(!strcmp(l[0], " ") && !strcmp(l[1], "ANA F5 5820"));
    quad_lines(&(quad_view_t){.own = analog, .rid = 12}, false, l);
    assert(!strcmp(l[0], "RID 9 REPORTS"));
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
    char answer[120], kind, extra, manual[32], fc[32], used[32];
    unsigned mhz, value = 0;
    if (!strcmp(line, "RWR OWN?")) {
        quad_own_describe(manual, quad_manual);
        quad_own_describe(fc, quad_fc);
        quad_own_describe(used, quad_own());
        snprintf(answer, sizeof answer, "RWR OWN using=%s manual=%s fc=%s\n", used, manual, fc);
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
    if (fields < 2 || fields > 3 || mhz < 5300 || mhz > 5950 || (kind != 'A' && kind != 'D') ||
        (fields == 3 && (value < 10 || value > 60))) {
        reply("ERR own_args (RWR OWN <5300-5950> A [skip 10-60] | D [width 10-60] | OFF | ?)\n");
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
