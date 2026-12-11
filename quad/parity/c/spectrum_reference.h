/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Frozen C of c5_dsp.h's power spectrum (ESPsoup, Copyright (C) 2026 ESPsoup contributors / Peter Holzhauser)
 * as of 5e25581, before it moved to rust-scout/src/spectrum.rs. Verbatim apart from IRAM_ATTR and the capture
 * (spec_compute's fast_capture/DUMP_BUF become the `samples` argument, the workspace is passed in). */
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int16_t sin_tab[1024];                   /* Q14 sine, cos = sin(x + 256) */
static void dsp_init_tables(void) {
    static bool done;
    if (done) return;
    for (unsigned j = 0; j < 1024; j++) sin_tab[j] = (int16_t)lroundf(16383.0f * sinf(2.0f * (float)M_PI * j / 1024.0f));
    done = true;
}

static void fft_i32(int32_t *x, unsigned n) {
    for (unsigned i = 1, j = 0; i < n; i++) {
        unsigned bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { int32_t t = x[2 * i]; x[2 * i] = x[2 * j]; x[2 * j] = t; t = x[2 * i + 1]; x[2 * i + 1] = x[2 * j + 1]; x[2 * j + 1] = t; }
    }
    for (unsigned len = 2; len <= n; len <<= 1) {
        unsigned step = 1024 / len;
        for (unsigned i = 0; i < n; i += len) {
            for (unsigned k = 0; k < len / 2; k++) {
                int32_t c = sin_tab[(k * step + 256) & 1023], s = -sin_tab[(k * step) & 1023];
                int32_t *a = x + 2 * (i + k), *b = x + 2 * (i + k + len / 2);
                int32_t br = (int32_t)(((int64_t)b[0] * c - (int64_t)b[1] * s) >> 14);
                int32_t bi = (int32_t)(((int64_t)b[0] * s + (int64_t)b[1] * c) >> 14);
                b[0] = a[0] - br; b[1] = a[1] - bi; a[0] += br; a[1] += bi;
            }
        }
    }
}
static int16_t db100_lt_ref[65];
static int32_t db100_u64(uint64_t v) {
    if (!v) return -10000;
    static int16_t lt[65]; static bool init;
    if (!init) { for (int j = 0; j <= 64; j++) lt[j] = (int16_t)lroundf(30103.0f * log2f(1 + j / 64.0f)); init = true;
                 for (int j = 0; j <= 64; j++) db100_lt_ref[j] = lt[j]; }
    int e = 63 - __builtin_clzll(v);
    unsigned frac = e >= 6 ? (unsigned)((v >> (e - 6)) & 63) : (unsigned)((v << (6 - e)) & 63);
    return (int32_t)((e * 30103 + lt[frac]) / 100);   /* 100 * 10*log10(2^e * m) = 3010.3*log2 */
}
static void spec_power(const uint32_t *DUMP_BUF, unsigned nfft, unsigned navg, int16_t *outbins, int32_t *x, uint64_t *acc) {
    dsp_init_tables();
    unsigned n = nfft * navg;
    for (unsigned j = 0; j < nfft; j++) acc[j] = 0;
    int64_t si = 0, sq = 0;
    for (unsigned j = 0; j < n; j++) { uint32_t w = DUMP_BUF[j]; si += ((int32_t)(w << 22)) >> 22; sq += ((int32_t)(w << 12)) >> 22; }
    int32_t mi = (int32_t)(si * 16 / (int64_t)n), mq = (int32_t)(sq * 16 / (int64_t)n);
    for (unsigned a = 0; a < navg; a++) {
        const uint32_t *w = DUMP_BUF + a * nfft;
        for (unsigned j = 0; j < nfft; j++) {
            int32_t win = 16384 - sin_tab[(((j * 1024) / nfft) + 256) & 1023];   /* Hann, Q14 (0..32767) */
            int32_t I = ((((int32_t)(w[j] << 22)) >> 22) * 16 - mi), Q = ((((int32_t)(w[j] << 12)) >> 22) * 16 - mq);
            x[2 * j] = (I * win) >> 15; x[2 * j + 1] = (Q * win) >> 15;
        }
        fft_i32(x, nfft);
        for (unsigned j = 0; j < nfft; j++) acc[j] += (uint64_t)((int64_t)x[2 * j] * x[2 * j]) + (uint64_t)((int64_t)x[2 * j + 1] * x[2 * j + 1]);
    }
    for (unsigned h = 0; h < nfft; h++) {
        unsigned k = (nfft / 2 + nfft - h) % nfft;
        outbins[h] = (int16_t)(db100_u64(acc[k] / navg) - 6000);
    }
}
