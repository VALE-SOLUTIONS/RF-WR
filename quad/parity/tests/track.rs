// SPDX-License-Identifier: GPL-3.0-only
// scout_rf_finish_sweep (C) vs track::finish_sweep (Rust) on the same sweep sequences.
use rfwr_parity::{reference as c, track::{self, Hit, Track}, Rng};

/// Frequencies cluster so hits land inside and just outside the 5 MHz confirmation window.
fn hit(r: &mut Rng) -> Hit {
    Hit {
        mhz: [5740, 5743, 5745, 5746, 5751, 5800, 0][r.below(7) as usize],
        width_khz: r.below(40_000) as u16,
        contrast: r.below(4000) as u16,
        kind: [0, 0, 1, 2, 3, 4][r.below(6) as usize],
    }
}

#[test]
fn near_matches_c() {
    let mut r = Rng(1);
    for _ in 0..100_000 {
        let (a, b) = (r.below(7000) as u32, r.below(7000) as u32);
        let b = if r.below(2) == 0 { a.wrapping_add(r.below(13) as u32).wrapping_sub(6) } else { b };
        assert_eq!(track::near(a, b), unsafe { c::ref_rf_near(a, b) }, "near({a}, {b})");
    }
}

#[test]
fn finish_sweep_matches_c_over_random_sweeps() {
    for seed in 1..=2000u64 {
        let mut r = Rng(seed);
        let (mut rust, mut cref) = (Track::default(), Track::default());
        for sweep in 0..200 {
            let h = hit(&mut r);
            rust.best = h;
            cref.best = h;
            let changed_rust = track::finish_sweep(&mut rust);
            let changed_c = unsafe { c::ref_rf_finish_sweep(&mut cref) };
            assert_eq!((changed_rust, rust), (changed_c, cref), "seed {seed} sweep {sweep} hit {h:?}");
        }
    }
}

#[test]
fn finish_sweep_matches_c_from_any_state() {
    // Arbitrary starting state too, including counters C only ever reaches by wrapping.
    let mut r = Rng(7);
    for _ in 0..200_000 {
        let mut t = Track {
            best: hit(&mut r), shown: hit(&mut r),
            tracking_mhz: hit(&mut r).mhz,
            seen: r.below(256) as u8, family_checks: r.below(256) as u8,
            family: r.below(5) as u8, missed: r.below(256) as u8,
        };
        let mut u = t;
        let a = track::finish_sweep(&mut t);
        let b = unsafe { c::ref_rf_finish_sweep(&mut u) };
        assert_eq!((a, t), (b, u));
    }
}

#[test]
fn two_sightings_confirm_and_two_misses_clear() {
    // The behaviour the OSD relies on, stated plainly.
    let mut t = Track::default();
    let o4 = Hit { mhz: 5800, width_khz: 10_000, contrast: 2000, kind: 2 };
    t.best = o4;
    assert!(!track::finish_sweep(&mut t));
    t.best = o4;
    assert!(track::finish_sweep(&mut t));
    assert_eq!((t.shown.mhz, t.shown.kind), (5800, track::RF_UNKNOWN));
    t.best = o4;
    track::finish_sweep(&mut t);
    assert_eq!(t.shown.kind, 2, "three family checks name it");
    assert!(!track::finish_sweep(&mut t));
    assert!(track::finish_sweep(&mut t));
    assert_eq!(t.shown, Hit::default());
}
