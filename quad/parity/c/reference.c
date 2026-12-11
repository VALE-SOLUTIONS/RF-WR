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

#include "rid_reference.h"
void ref_rid_merge(scout_rid_report_t *r, const scout_rid_report_t *old) { scout_rid_merge(r, old); }
void ref_rid_trend_add(scout_rid_entry_t *e, int64_t now) { scout_rid_trend_add(e, now); }
int ref_rid_trend(const scout_rid_entry_t *e, int64_t now) { return scout_rid_trend(e, now); }
void ref_rid_store(scout_rid_entry_t list[SCOUT_RID_CAPACITY], const scout_rid_packet_t *p, int64_t now) { scout_rid_store(list, *p, now); }
unsigned ref_rid_recent(scout_rid_state_t *s, int64_t now) { scout_rid = s; return scout_rid_recent(now); }
unsigned ref_rid_names(scout_rid_state_t *s, int64_t now) { scout_rid = s; return scout_rid_names(now); }
void ref_rid_finish_window(scout_rid_state_t *s, int64_t now) { scout_rid = s; scout_rid_finish_window(now); }
unsigned ref_rid_live(scout_rid_state_t *s, int64_t now) { scout_rid = s; return scout_rid_live(now); }
void ref_rid_record(scout_rid_state_t *s, const scout_rid_packet_t *p, int64_t now) { scout_rid = s; scout_rid_record(*p, now); }
unsigned ref_rid_sizes(unsigned out[3]) { out[0] = sizeof(scout_rid_packet_t); out[1] = sizeof(scout_rid_entry_t); out[2] = sizeof(scout_rid_state_t); return 0; }
void ref_quad_view(quad_step_t *st, quad_zero_t *z, quad_own_t own, const quad_seen_t *seen, int64_t now, quad_view_t *out) {
    quad_view_from(st, z, own, seen, now, out);
}
unsigned ref_sizeof_seen(void) { return sizeof(quad_seen_t); }

#include "scan_reference.h"
uint32_t ref_scan_probe_profiles(unsigned mhz, uint32_t width) { return scan_probe_profiles(mhz, width); }
uint8_t ref_scan_probe_kind(uint32_t match) { return scan_probe_kind(match); }
void ref_scan_probe_take(scout_rf_hit_t *best, unsigned mhz, uint32_t width, uint32_t contrast, uint8_t kind, bool replace) {
    scan_probe_take(best, mhz, (scout_rf_shape_t){0, width, contrast}, kind, replace);
}
void ref_scan_shortlist_insert(scout_candidate_t c[4], unsigned *count, unsigned channel, int32_t strength, int polarity) {
    scan_shortlist_insert(c, count, channel, strength, polarity);
}
int ref_scan_recheck_winner(const scout_candidate_t *c, unsigned count) { return scan_recheck_winner(c, count); }
int ref_scan_compare_winner(const scout_candidate_t *c, unsigned count, const unsigned *mhz, const bool *masked,
                            bool quad, bool zero_on, unsigned *quality) {
    return scan_compare_winner(c, count, mhz, masked, quad, zero_on, quality);
}
unsigned ref_sizeof_candidate(void) { return sizeof(scout_candidate_t); }

#include "spectrum_reference.h"
const int16_t *ref_sin_tab(void) { dsp_init_tables(); return sin_tab; }
const int16_t *ref_db100_lt(void) { (void)db100_u64(1); return db100_lt_ref; }
int32_t ref_db100(uint64_t v) { return db100_u64(v); }
void ref_fft(int32_t *x, unsigned n) { dsp_init_tables(); fft_i32(x, n); }
void ref_spec_power(const uint32_t *samples, unsigned nfft, unsigned navg, int16_t *out, int32_t *x, uint64_t *acc) {
    spec_power(samples, nfft, navg, out, x, acc);
}

#include "dc_reference.h"
void ref_dc_search(const float before[2], const int base[2], bool (*measure)(float *), void (*apply)(int, int), dc_result_t *out) {
    ref_measure = measure; ref_apply = apply; dc_search(before, base, out);
}

#include "capture_reference.h"
void ref_capture_prepare(uint32_t *w, unsigned n) { cap_prepare(w, n); }
unsigned ref_capture_finish(uint32_t *w, unsigned n, bool done, unsigned *lag) { return cap_finish(w, n, done, lag); }
void ref_capture_pack(uint32_t *b, unsigned n, unsigned format) { opt_pack(b, n, format); }
size_t ref_capture_wire(unsigned n, unsigned format) { return opt_wire(n, format); }
