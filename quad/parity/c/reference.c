/* SPDX-License-Identifier: GPL-3.0-only */
/* Exports the C detection code under ref_* names so Rust tests can call it. */
#include "scout_digital.h"

bool ref_rf_finish_sweep(scout_rf_track_t *track) { return scout_rf_finish_sweep(track); }
bool ref_rf_near(unsigned a, unsigned b) { return scout_rf_near(a, b); }

#include "quad_reference.h"

quad_own_t ref_quad_own_link(unsigned mhz, bool digital, unsigned width, unsigned skip) { return quad_own_link(mhz, digital, width, skip); }
bool ref_quad_overlaps(quad_own_t own, unsigned mhz, unsigned width) { return quad_overlaps(own, mhz, width); }
bool ref_quad_skip_analog_link(quad_own_t own, unsigned mhz) { return quad_skip_analog_link(own, mhz); }
bool ref_quad_skip_digital_link(quad_own_t own, unsigned mhz) { return quad_skip_digital_link(own, mhz); }
unsigned ref_quad_db(int32_t contrast) { return quad_db(contrast); }
void ref_quad_channel(unsigned mhz, char name[3], unsigned *shown) { quad_channel(mhz, name, shown); }
void ref_quad_lines(const quad_view_t *v, bool blink_off, char out[4][17]) { quad_lines(v, blink_off, out); }
bool ref_quad_blink_off(quad_blink_t *b, const quad_view_t *v, int64_t now) { return quad_blink_off(b, v, now); }
void ref_quad_zero_start(quad_zero_t *z, int64_t now) { quad_zero_start(z, now); }
void ref_quad_zero_learn(quad_zero_t *z, unsigned mhz, int32_t strength) { quad_zero_learn(z, mhz, strength); }
bool ref_quad_zero_masks(const quad_zero_t *z, unsigned mhz, int32_t strength) { return quad_zero_masks(z, mhz, strength); }
uint8_t ref_quad_crc8(uint8_t crc, const uint8_t *p, size_t n) { return quad_crc8(crc, p, n); }
bool ref_quad_msp_bytes(uint8_t frame[64], unsigned *have, const uint8_t *in, int n, quad_own_t *fc) { return quad_msp_bytes(frame, have, in, n, fc); }
bool ref_quad_parse_own(const char *args, quad_own_t *own) { return quad_parse_own(args, own); }
unsigned ref_sizeof_zero(void) { return sizeof(quad_zero_t); }
unsigned ref_sizeof_view(void) { return sizeof(quad_view_t); }
size_t ref_quad_text_frame(unsigned slot, const char *text, uint8_t out[41]) { return quad_text_frame(slot, text, out); }
