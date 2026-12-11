/* SPDX-License-Identifier: GPL-3.0-only */
/* Exports the C detection code under ref_* names so Rust tests can call it. */
#include "scout_digital.h"

bool ref_rf_finish_sweep(scout_rf_track_t *track) { return scout_rf_finish_sweep(track); }
bool ref_rf_near(unsigned a, unsigned b) { return scout_rf_near(a, b); }
