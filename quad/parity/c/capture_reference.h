/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Frozen C of c5_engine.h's capture bookkeeping (Copyright (C) 2026 ESPsoup contributors / Peter Holzhauser)
 * as of ea6c1bf, before it moved to rust-scout/src/capture.rs. fast_capture() split at the hardware calls:
 * the statements before dump_arm and after dump_halt are verbatim, with DUMP_WORDS/DUMP_BUF as a parameter. */
#include <string.h>
#define CAP_HALF_WORDS 16384u
#define FLIP_MARGIN 64u
#define SENTINEL 0xa5a0055au
static void cap_prepare(volatile uint32_t *w, unsigned n) {
    bool big = n > CAP_HALF_WORDS - 4;
    if (big) { for (unsigned j = 0; j < 2 * CAP_HALF_WORDS; j++) w[j] = SENTINEL; }
    else {
        for (unsigned j = 0; j < n; j++) w[j] = SENTINEL;
        for (unsigned j = 0; j < 4; j++) w[n + j] = 0x5a5aa5a5u ^ j;
    }
}
/* 0 ok, 1 "ERR capture_timeout", 2 "ERR capture_overrun", 3 "ERR capture_flip" */
static unsigned cap_finish(uint32_t *DUMP_BUF, unsigned n, bool done, unsigned *opt_last_lag) {
    volatile uint32_t *w = DUMP_BUF;
    bool big = n > CAP_HALF_WORDS - 4;
    *opt_last_lag = 0;
    if (!done) return 1;
    if (!big) {
        for (unsigned j = 0; j < n; j++) if (w[j] == SENTINEL) return 1;
        for (unsigned j = 0; j < 4; j++) if (w[n + j] != (0x5a5aa5a5u ^ j)) return 2;
        return 0;
    }
    unsigned L = 0;
    while (L < FLIP_MARGIN + 1 && w[CAP_HALF_WORDS + L] == SENTINEL) L++;
    *opt_last_lag = L;
    if (L > FLIP_MARGIN) return 3;
    uint32_t tmp[FLIP_MARGIN];
    for (unsigned j = 0; j < L; j++) tmp[j] = w[j];
    memmove(DUMP_BUF, DUMP_BUF + L, (CAP_HALF_WORDS - L) * 4);
    for (unsigned j = 0; j < L; j++) DUMP_BUF[CAP_HALF_WORDS - L + j] = tmp[j];
    memmove(DUMP_BUF + CAP_HALF_WORDS, DUMP_BUF + CAP_HALF_WORDS + L, (n - CAP_HALF_WORDS) * 4);
    for (unsigned j = 0; j < n; j++) if (DUMP_BUF[j] == SENTINEL) return 1;
    return 0;
}
static void opt_pack(uint32_t *b, unsigned n, unsigned format) {
    uint8_t *p = (uint8_t *)b;
    if (format == 16) {
        for (unsigned j = 0; j < n; j++) { uint32_t x = b[j]; p[2 * j] = (x >> 2) & 255; p[2 * j + 1] = (x >> 12) & 255; }
    } else if (format == 20) {
        for (unsigned j = 0; j < n; j += 2, p += 5) {
            uint32_t a = b[j] & 0xfffffu, c = j + 1 < n ? b[j + 1] & 0xfffffu : 0;
            p[0] = a; p[1] = a >> 8; p[2] = (a >> 16) | (c << 4);
            if (j + 1 < n) { p[3] = c >> 4; p[4] = c >> 12; }
        }
    }
}
static size_t opt_wire(unsigned n, unsigned format) {
    return format == 16 ? n * 2 : format == 20 ? (n * 20u + 7u) / 8u : n * 4;
}
