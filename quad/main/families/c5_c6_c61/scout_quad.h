/* SPDX-License-Identifier: GPL-3.0-only
 * RF-WR quad: FPV Scout's all-signal scan, reported into the Betaflight OSD.
 *
 * Betaflight 4.5+ shows four 16-character "Custom message" OSD elements set by
 * MSP2_SET_TEXT (0x3007, text types 7..10; RAM only, never saved). The scanner
 * also polls MSP_VTX_CONFIG (88) for the quad's own video frequency so its own
 * VTX, inches away, is skipped instead of reported as a contact.
 */
#pragma once
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/uart.h"

#define QUAD_UART UART_NUM_1
#define QUAD_SEND_US 250000LL     /* changed lines go out at most 4x a second */
#define QUAD_REFRESH_US 2000000LL /* unchanged lines are re-sent: the FC forgets them on reboot */
#define QUAD_VTX_POLL_US 2000000LL
#define QUAD_VTX_STALE_US 10000000LL
#define QUAD_OWN_GUARD_MHZ 10

static unsigned quad_own_mhz; /* 0 = FC has not reported a VTX frequency */

/* What one OSD frame says; filled from the scout state, formatted by quad_lines(). */
typedef struct {
    unsigned own_mhz;
    const char *analog_name; unsigned analog_mhz;  /* analog video lock, NULL = none */
    unsigned digital_kind, digital_mhz, digital_width_khz;
    bool elrs, dji;
    unsigned rid;
} quad_view_t;

static bool quad_overlaps(unsigned own, unsigned mhz, unsigned width_mhz) {
    /* Own analog channel assumed 20 MHz wide; overlap does not prove interference. */
    return own && mhz && (unsigned)abs((int)own - (int)mhz) * 2 < 20 + width_mhz;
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

static void quad_lines(const quad_view_t *v, char out[4][17]) {
    const unsigned digital_w = (v->digital_width_khz + 999) / 1000;
    const bool hazard = (v->analog_name && quad_overlaps(v->own_mhz, v->analog_mhz, 20)) ||
                        (v->digital_kind && quad_overlaps(v->own_mhz, v->digital_mhz, digital_w));
    const unsigned contacts = (v->analog_name != NULL) + (v->digital_kind != 0) + v->elrs + v->dji + v->rid;
    if (hazard) quad_line(out[0], "!RF OVERLAP %u", v->own_mhz);
    else if (contacts) quad_line(out[0], "RWR %u CONTACT%s", contacts, contacts == 1 ? "" : "S");
    else quad_line(out[0], v->own_mhz ? "RWR CLEAR" : "RWR CLEAR NOVTX");
    if (v->analog_name) quad_line(out[1], "ANA %s %u", v->analog_name, v->analog_mhz);
    else quad_line(out[1], "");
    if (v->digital_kind)
        quad_line(out[2], "DIG %s %u", v->digital_kind == SCOUT_RF_O4 ? "O4" :
                  v->digital_kind == SCOUT_RF_AVATAR ? "AVT" : "?", v->digital_mhz);
    else quad_line(out[2], "");
    quad_line(out[3], "%s%s%s%.0u", v->elrs ? "ELRS " : "", v->dji ? "DJI " : "", v->rid ? "RID" : "",
              v->rid > 9 ? 9 : v->rid);
}

static void quad_selftest(void) {
    char l[4][17];
    quad_lines(&(quad_view_t){.own_mhz = 5806}, l);
    assert(!strcmp(l[0], "RWR CLEAR") && !strcmp(l[1], " ") && !strcmp(l[3], " "));
    quad_lines(&(quad_view_t){.own_mhz = 5806, .analog_name = "A1", .analog_mhz = 5865}, l);
    assert(!strcmp(l[0], "RWR 1 CONTACT") && !strcmp(l[1], "ANA A1 5865"));
    quad_lines(&(quad_view_t){.own_mhz = 5806, .digital_kind = SCOUT_RF_O4, .digital_mhz = 5795,
                              .digital_width_khz = 20000, .rid = 2, .elrs = true}, l);
    assert(!strcmp(l[0], "!RF OVERLAP 5806") && !strcmp(l[2], "DIG O4 5795") && !strcmp(l[3], "ELRS RID2"));
    assert(quad_overlaps(5800, 5819, 20) && !quad_overlaps(5800, 5820, 20) && !quad_overlaps(0, 5800, 20));
    printf("RWR quad selftest OK\n");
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
            quad_own_mhz = frame[10] | frame[11] << 8;
            vtx_at = now;
        }
        have = 0;
    }
    if (vtx_at && now - vtx_at > QUAD_VTX_STALE_US) quad_own_mhz = 0, vtx_at = 0;
}

static void quad_init(void) {
    quad_selftest();
    const uart_config_t cfg = {.baud_rate = CONFIG_SCOUT_QUAD_MSP_BAUD, .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT};
    if (uart_driver_install(QUAD_UART, 256, 512, 0, NULL, 0) != ESP_OK ||
        uart_param_config(QUAD_UART, &cfg) != ESP_OK ||
        uart_set_pin(QUAD_UART, CONFIG_SCOUT_QUAD_MSP_TX, CONFIG_SCOUT_QUAD_MSP_RX,
                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK)
        printf("RWR quad MSP UART init failed\n");
}

/* The quad's own VTX must never be shortlisted or probed as someone else's. */
static bool quad_is_own(unsigned mhz) {
    return quad_own_mhz && (unsigned)abs((int)mhz - (int)quad_own_mhz) <= QUAD_OWN_GUARD_MHZ;
}
