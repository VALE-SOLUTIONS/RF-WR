/* SPDX-License-Identifier: GPL-3.0-only */
/* scout_video.h (SignalScout-shared, unmodified) on the host; ref_video_quality wraps scout_video_quality.
 * Only the LCD hooks are stubbed: the quality path never draws. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define HALF_WORDS 16384u
static uint32_t bank[2 * HALF_WORDS];
#define DUMP_BUF bank
static int64_t opt_last_t0;
static uint8_t picture[320 * 180];
enum { MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2 };
static void *heap_caps_malloc(size_t n, unsigned caps) { (void)n; (void)caps; return picture; }
static const char *fast_capture(unsigned n, unsigned div, uint32_t *elapsed) { (void)n; (void)div; *elapsed = 0; return "no capture"; }
static int64_t esp_timer_get_time(void) { return 0; }
#include "scout_video.h"
static uint16_t band[CYD_MAX_W * CYD_BAND_LINES];
bool cyd_landscape(void) { return false; }
uint16_t *cyd_band(void) { return band; }
void cyd_blit(int x, int y, int w, int h, const uint16_t *px) { (void)x; (void)y; (void)w; (void)h; (void)px; }
void cyd_label_overlay_row(uint16_t *pixels, int row_x, int row_y, int width, int x, int y, const char *text,
                           uint16_t color, cyd_font_t font) {
    (void)pixels; (void)row_x; (void)row_y; (void)width; (void)x; (void)y; (void)text; (void)color; (void)font;
}

/* Runs the C on samples[0..sv_SNAP) and copies out its scratch (unwrapped phase, levels, pulses). */
unsigned ref_video_quality(const uint32_t *samples, int polarity, int32_t *u2, int32_t *lv, sv_pulse_t *p, unsigned *np) {
    static bool ready;
    if (!ready) { scout_video_init(); ready = true; }
    memcpy(bank, samples, sv_SNAP * sizeof *samples);
    const unsigned clean = scout_video_quality(polarity);
    memcpy(u2, sv_s_u2, sv_U2N * sizeof *u2);
    memcpy(lv, sv_s_lv, sv_LN * sizeof *lv);
    memcpy(p, sv_s_p, sv_MAXP * sizeof *p);
    *np = sv_s_np;
    return clean;
}

/* sv_active_video_quality on a given unwrapped phase; != sv_LINE_REJECTED means the line counts. */
unsigned ref_active_video_quality(const int32_t *u2, int polarity, int32_t edge, int32_t porch, int32_t depth, bool pal) {
    static bool ready;
    if (!ready) { scout_video_init(); ready = true; }
    memcpy(sv_s_u2, u2, sv_U2N * sizeof *u2);
    const int previous = sv_v.pol;
    sv_v.pol = polarity;
    const unsigned q = sv_active_video_quality(edge, porch, depth, pal);
    sv_v.pol = previous;
    return q;
}
