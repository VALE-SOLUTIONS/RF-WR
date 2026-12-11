// SPDX-License-Identifier: GPL-3.0-only
// dc_cal.h DC DAC search (C, frozen in c/dc_reference.h) vs rust-scout/src/dc.rs, both driving the same
// simulated DACs: DC = J * (codes - target) (+ noise), measured through the same callbacks.
use rfwr_parity::{dc::{self, Dc}, reference as c, Rng};
use std::cell::RefCell;

struct Plant { j: [f32; 4], target: [f32; 2], codes: [i32; 2], rng: Rng, noise: f32, fail: u64, log: Vec<(i32, i32)> }
thread_local!(static PLANT: RefCell<Option<Plant>> = const { RefCell::new(None) });

extern "C" fn measure(m: *mut f32) -> bool {
    PLANT.with(|p| {
        let mut p = p.borrow_mut(); let p = p.as_mut().unwrap();
        if p.fail != 0 && p.rng.below(p.fail) == 0 { return false; }
        let (x, y) = (p.codes[0] as f32 - p.target[0], p.codes[1] as f32 - p.target[1]);
        let n0 = (p.rng.below(2001) as f32 - 1000.0) / 1000.0 * p.noise;
        let n1 = (p.rng.below(2001) as f32 - 1000.0) / 1000.0 * p.noise;
        unsafe { *m = p.j[0] * x + p.j[1] * y + n0; *m.add(1) = p.j[2] * x + p.j[3] * y + n1; }
        true
    })
}
extern "C" fn apply(i: i32, q: i32) {
    PLANT.with(|p| { let mut p = p.borrow_mut(); let p = p.as_mut().unwrap(); p.codes = [i, q]; p.log.push((i, q)); })
}

fn plant(seed: u64) -> (Plant, [f32; 2], [i32; 2]) {
    let mut r = Rng(seed);
    let f = |r: &mut Rng, s: f32| (r.below(2001) as f32 - 1000.0) / 1000.0 * s;
    // Mostly sane responses; one in eight up to +-6 per code so the |J| > 4 rejection is reached.
    let k = if r.below(8) == 0 { 6.0 } else { 1.0 };
    let off = if k > 1.0 { k } else { 0.3 };
    let j = [f(&mut r, k), f(&mut r, off), f(&mut r, off), f(&mut r, k)];
    // Bases near both DAC ends (the +-16 probe flips above 495, the search clamps to 0..511 and base +-96).
    let base = [[0, 5, 250, 480, 495, 496, 511][r.below(7) as usize], r.below(512) as i32];
    let target = [base[0] as f32 + f(&mut r, 120.0), base[1] as f32 + f(&mut r, 120.0)];
    let noise = [0.0, 0.05, 0.3, 2.0][r.below(4) as usize];
    let fail = [0, 0, 3, 12][r.below(4) as usize];
    let p = Plant { j, target, codes: base, rng: Rng(seed ^ 0x9e37), noise, fail, log: vec![] };
    let before = [j[0] * (base[0] as f32 - target[0]) + j[1] * (base[1] as f32 - target[1]),
                  j[2] * (base[0] as f32 - target[0]) + j[3] * (base[1] as f32 - target[1])];
    (p, before, base)
}

fn run(seed: u64, rust: bool) -> (Dc, Vec<(i32, i32)>) {
    let (p, before, base) = plant(seed);
    PLANT.with(|c| *c.borrow_mut() = Some(p));
    let mut out = Dc { after: [9.0; 2], jac: [9.0; 4], best: [9; 2], steps: 99 };
    if rust {
        out = dc::solve(before, base, &mut |m| measure(m.as_mut_ptr()), &mut |i, q| apply(i, q));
    } else {
        unsafe { c::ref_dc_search(&before, &base, measure, apply, &mut out) };
    }
    (out, PLANT.with(|c| c.borrow_mut().take().unwrap().log))
}

#[test]
fn search_matches_c_on_simulated_dacs() {
    let (mut latched, mut gave_up) = (0, 0);
    for seed in 1..=100_000u64 {
        let (a, b) = (run(seed, true), run(seed, false));
        assert_eq!(format!("{a:?}"), format!("{b:?}"), "seed {seed}"); // Debug prints NaN equal to NaN
        if a.0.best[0] >= 0 { latched += 1 } else { gave_up += 1 }
    }
    assert!(latched > 10_000 && gave_up > 1_000, "coverage: {latched} latched, {gave_up} gave up");
}

#[test]
fn round_half_away_like_roundf() {
    for x in [-32.0f32, -2.5, -1.5, -0.5, -0.49999997, 0.0, 0.49999997, 0.5, 1.5, 2.5, 31.5, 32.0] {
        assert_eq!(dc::round(x), x.round() as i32, "{x}");
    }
    let mut r = Rng(17);
    for _ in 0..1_000_000 {
        let x = (r.below(1 << 24) as f32 / (1 << 24) as f32 - 0.5) * 70.0;
        assert_eq!(dc::round(x), x.round() as i32, "{x}");
    }
}
