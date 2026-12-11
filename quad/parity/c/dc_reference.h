/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Frozen C of dc_cal.h's search (Copyright (C) 2026 ESP-SDR contributors (ESPARGOS), ESPsoup contributors /
 * Peter Holzhauser) as of ea6c1bf, before it moved to rust-scout/src/dc.rs. The statements from `int best[2]`
 * to the final latch are verbatim; dc_measure/dc_apply are the caller's callbacks. */
#include <math.h>
#include <string.h>
typedef struct { float after[2], jac[4]; int best[2]; unsigned steps; } dc_result_t;
static bool (*ref_measure)(float m[2]);
static void (*ref_apply)(int i, int q);
static bool dc_measure(float m[2]) { return ref_measure(m); }
static void dc_apply(int i, int q) { ref_apply(i, q); }
static int dc_clamp(int v) { return v < 0 ? 0 : v > 511 ? 511 : v; }
static float dc_cost(const float m[2]) { return m[0] * m[0] + m[1] * m[1]; }
static void dc_search(const float dc_before[2], const int base[2], dc_result_t *out) {
    float dc_after[2], dc_jac[4] = {0};
    unsigned dc_steps = 0;
    int dc_best[2] = {-1, -1};
    memcpy(dc_after, dc_before, sizeof(dc_after));
#define FINISH() do { memcpy(out->after, dc_after, 8); memcpy(out->jac, dc_jac, 16); \
                      out->best[0] = dc_best[0]; out->best[1] = dc_best[1]; out->steps = dc_steps; } while (0)
    int best[2] = {base[0], base[1]};
    float best_cost = dc_cost(dc_before);
    int di = base[0] > 495 ? -16 : 16, dq = base[1] > 495 ? -16 : 16;
    float mi[2], mq[2], obs[2];
    dc_apply(base[0] + di, base[1]);
    if (!dc_measure(mi)) { dc_apply(base[0], base[1]); FINISH(); return; }
    dc_apply(base[0], base[1] + dq);
    if (!dc_measure(mq)) { dc_apply(base[0], base[1]); FINISH(); return; }
    float a = (mi[0] - dc_before[0]) / di, b = (mq[0] - dc_before[0]) / dq;
    float c = (mi[1] - dc_before[1]) / di, d = (mq[1] - dc_before[1]) / dq;
    dc_jac[0] = a; dc_jac[1] = b; dc_jac[2] = c; dc_jac[3] = d;
    float det = a * d - b * c;
    if (fabsf(det) < .002f || fabsf(a) > 4 || fabsf(b) > 4 || fabsf(c) > 4 || fabsf(d) > 4) { dc_apply(base[0], base[1]); FINISH(); return; }
    for (unsigned step = 0; step < 5 && best_cost > .25f; step++) {
        float delta[2] = {(-d * dc_after[0] + b * dc_after[1]) / det, (c * dc_after[0] - a * dc_after[1]) / det};
        bool improved = false;
        for (unsigned trial = 0; trial < 3; trial++) {
            int next[2];
            for (unsigned axis = 0; axis < 2; axis++) {
                float change = fmaxf(-32.f, fminf(32.f, delta[axis])) / (float)(1u << trial);
                next[axis] = dc_clamp(best[axis] + (int)roundf(change));
                if (next[axis] < base[axis] - 96) next[axis] = base[axis] - 96;
                if (next[axis] > base[axis] + 96) next[axis] = base[axis] + 96;
            }
            if (next[0] == best[0] && next[1] == best[1]) break;
            dc_apply(next[0], next[1]);
            dc_steps++;
            if (dc_measure(obs) && dc_cost(obs) < best_cost) {
                best_cost = dc_cost(obs); best[0] = next[0]; best[1] = next[1];
                memcpy(dc_after, obs, sizeof(obs)); improved = true; break;
            }
        }
        if (!improved) break;
    }
    dc_apply(best[0], best[1]);      /* the last trial may be worse: latch the best measured codes */
    dc_best[0] = best[0]; dc_best[1] = best[1];
    FINISH();
#undef FINISH
}
