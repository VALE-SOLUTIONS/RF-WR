/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Frozen C of the scan-loop decisions in cyd_ui.h as of 2c80abf, before they moved to rust-scout/src/scan.rs.
 * The statements are verbatim; the globals they read (scout, quad_zero, scout_channels) come in as arguments. */
#include <limits.h>
#include <stdlib.h>

enum { FPV_SCAN, FPV_VERIFY, FPV_HIT, FPV_LOCK };
typedef struct {
    unsigned mode, h_bursts, v_bursts;
    int polarity;
    int64_t deadline, last_sync;
} fpv_scan_t;
enum { SCOUT_CONTENDERS=3, SCOUT_COMPARE_ROUNDS=2, SCOUT_COMPARE_DWELL_US=45000 };
enum { SCOUT_COMPARE_VIDEO_US=12000, SCOUT_COMPARE_VIDEO_MIN=4, SCOUT_NEARBY_MHZ=6 };
enum { SCOUT_RECHECK_LQ=81, SCOUT_RECHECK_GAIN=12, SCOUT_RECHECK_MIN_CHECKS=6 };
typedef struct {
    fpv_scan_t sync;
    int32_t strength;
    unsigned channel, h_pairs, observations, valid_h, clean_lines, video_checks;
} scout_candidate_t;

/* scout_rf_probe(): profile choice, family from the timing match, and the best-hit rule. */
static uint32_t scan_probe_profiles(unsigned mhz, uint32_t width_khz) {
    uint32_t profiles = 0;
    if (mhz >= 5725 && mhz <= 5850 && width_khz >= 6250) profiles |= SCOUT_TIMING_O4 | SCOUT_TIMING_DJI_15;
    if (mhz >= 5650 && mhz <= 5925 && width_khz >= 14000 && width_khz <= 24000)
        profiles |= SCOUT_TIMING_AVATAR;
    return profiles;
}
static uint8_t scan_probe_kind(uint32_t match) {
    uint8_t kind = SCOUT_RF_UNKNOWN;
    if (match == SCOUT_TIMING_O4) kind = SCOUT_RF_O4;
    if (match == SCOUT_TIMING_AVATAR) kind = SCOUT_RF_AVATAR;
    if (match == SCOUT_TIMING_DJI_15) kind = SCOUT_RF_DJI;
    return kind;
}
static void scan_probe_take(scout_rf_hit_t *best, unsigned mhz, scout_rf_shape_t shape, uint8_t kind, bool replace) {
    const scout_rf_hit_t hit = {mhz, shape.width_khz, shape.contrast, kind};
    const bool named = kind > SCOUT_RF_UNKNOWN, best_named = best->kind > SCOUT_RF_UNKNOWN;
    if (replace || (named && !best_named) || (named == best_named && shape.contrast > best->contrast)) *best = hit;
}

/* scout_shortlist(): the insertion after the skip, zeroing and strength checks. */
static void scan_shortlist_insert(scout_candidate_t candidates[SCOUT_CONTENDERS + 1], unsigned *candidate_count,
                                  unsigned channel, int32_t strength, int polarity) {
    unsigned index = 0;
    while (index < *candidate_count && strength <= candidates[index].strength)
        index++;
    if (index == SCOUT_CONTENDERS) return;
    if (*candidate_count < SCOUT_CONTENDERS) (*candidate_count)++;
    for (unsigned i = *candidate_count - 1; i > index; i--)
        candidates[i] = candidates[i - 1];
    candidates[index] = (scout_candidate_t){
        .channel = channel, .strength = strength,
        .sync = {.mode=FPV_VERIFY, .polarity=polarity, .deadline=INT64_MAX},
    };
}

static unsigned scout_check_coverage(const scout_candidate_t *candidate) {
    return 100 * candidate->valid_h / candidate->observations;
}
static unsigned scout_check_picture(const scout_candidate_t *candidate) {
    return candidate->video_checks ? 256 * candidate->clean_lines / candidate->video_checks : 0;
}
static int scan_recheck_winner(const scout_candidate_t *candidates, unsigned candidate_count) {
    const unsigned count = candidate_count - 1;
    const scout_candidate_t *current = &candidates[count];
    if (current->observations < SCOUT_RECHECK_MIN_CHECKS) return -1;
    const unsigned current_coverage = scout_check_coverage(current);
    const unsigned current_picture = scout_check_picture(current);
    int best = -1;
    unsigned best_coverage = 0, best_picture = 0;
    for (unsigned i = 0; i < count; ++i) {
        const scout_candidate_t *candidate = &candidates[i];
        if (candidate->sync.mode != FPV_HIT || candidate->observations < SCOUT_RECHECK_MIN_CHECKS)
            continue;
        const unsigned coverage = scout_check_coverage(candidate);
        const unsigned picture = scout_check_picture(candidate);
        const bool comparable_picture = current->video_checks >= SCOUT_COMPARE_VIDEO_MIN &&
                                        candidate->video_checks >= SCOUT_COMPARE_VIDEO_MIN;
        const bool steadier = coverage >= current_coverage + SCOUT_RECHECK_GAIN &&
                              (!comparable_picture || picture + 128 >= current_picture);
        const bool cleaner = comparable_picture && coverage + 5 >= current_coverage &&
                             picture >= current_picture + 256;
        if ((steadier || cleaner) && (best < 0 || coverage > best_coverage ||
            (coverage == best_coverage && picture > best_picture))) {
            best = (int)i;
            best_coverage = coverage;
            best_picture = picture;
        }
    }
    return best;
}

/* scout_finish_comparison(): the winner selection. `zero_on` is now >= quad_zero.until under CONFIG_SCOUT_QUAD;
 * masked(i) stands for quad_zero_masks(&quad_zero, scout_channels[candidate i].mhz, INT32_MIN). */
static int scan_compare_winner(const scout_candidate_t *candidates, unsigned candidate_count, const unsigned *mhz_of,
                               const bool *masked, bool quad, bool zero_on, unsigned *quality_out) {
#define masks_of(i) masked[i]
    int best = -1;
    unsigned best_quality = 0;
    for (unsigned i = 0; i < candidate_count; i++) {
        const scout_candidate_t *c = &candidates[i];
        if (c->sync.mode != FPV_HIT || !c->observations) continue;
        const unsigned quality = 256 * c->h_pairs / c->observations;
        bool prefer;
        if (quad) {
            const bool learned = zero_on && masks_of(i);
            const bool best_learned = best >= 0 && zero_on && masks_of(best);
            prefer = best < 0 || (learned != best_learned ? !learned : quality > best_quality);
        } else prefer = best < 0 || quality > best_quality;
        if (prefer) {
            best = (int)i;
            best_quality = quality;
        }
    }
    if (best >= 0 && candidates[best].video_checks >= SCOUT_COMPARE_VIDEO_MIN) {
        const int reference = best;
        const int mhz = mhz_of[reference];
        unsigned clean = 256 * candidates[reference].clean_lines / candidates[reference].video_checks;
        const unsigned minimum = clean + 256;
        for (unsigned i = 0; i < candidate_count; ++i) {
            const scout_candidate_t *c = &candidates[i];
            if ((int)i == reference || c->sync.mode != FPV_HIT || !c->observations ||
                c->video_checks < SCOUT_COMPARE_VIDEO_MIN ||
                abs((int)mhz_of[i] - mhz) > SCOUT_NEARBY_MHZ) continue;
            if (quad && zero_on && !masks_of(best) && masks_of(i)) continue;
            const unsigned score = 256 * c->clean_lines / c->video_checks;
            if (score >= minimum && score > clean) {
                best = (int)i;
                clean = score;
                best_quality = 256 * c->h_pairs / c->observations;
            }
        }
    }
#undef masks_of
    *quality_out = best_quality;
    return best;
}
