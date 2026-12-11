// SPDX-License-Identifier: GPL-3.0-only
// Scan-loop decisions: cyd_ui.h's C (frozen in c/scan_reference.h) vs rust-scout/src/scan.rs.
use rfwr_parity::{reference as c, scan::{self, Candidate, Sync, CONTENDERS}, track::Hit, Rng};

#[test]
fn layout_matches_c() {
    assert_eq!(unsafe { c::ref_sizeof_candidate() } as usize, core::mem::size_of::<Candidate>());
}

#[test]
fn probe_profiles_and_kind_match_c() {
    // Every band edge (5650/5725/5850/5925) and width edge (6250/14000/24000), plus random values.
    let mut r = Rng(3);
    let edges = [5649, 5650, 5651, 5724, 5725, 5726, 5849, 5850, 5851, 5924, 5925, 5926];
    let widths = [0, 6249, 6250, 6251, 13999, 14000, 14001, 23999, 24000, 24001, 65535, 70000];
    for &m in &edges { for &w in &widths {
        assert_eq!(scan::probe_profiles(m, w), unsafe { c::ref_scan_probe_profiles(m, w) }, "{m} {w}");
    } }
    for _ in 0..200_000 {
        let (m, w) = (5600 + r.below(400) as u32, r.below(30_000) as u32);
        assert_eq!(scan::probe_profiles(m, w), unsafe { c::ref_scan_probe_profiles(m, w) }, "{m} {w}");
    }
    for m in 0..16 { assert_eq!(scan::probe_kind(m), unsafe { c::ref_scan_probe_kind(m) }, "match {m}"); }
}

#[test]
fn probe_take_matches_c() {
    let mut r = Rng(5);
    for _ in 0..300_000 {
        let best = Hit { mhz: 5700 + r.below(200) as u16, width_khz: r.below(30_000) as u16,
                         contrast: r.below(70_000) as u16, kind: r.below(5) as u8 };
        // Contrast past 16 bits: C compares the full value and stores the truncated one.
        let contrast = if r.below(8) == 0 { 65_536 + r.below(5000) as u32 } else if r.below(4) == 0 { best.contrast as u32 + r.below(3) as u32 - 1 } else { r.below(70_000) as u32 };
        let (mhz, width, kind, replace) = (5650 + r.below(300) as u32, r.below(70_000) as u32, r.below(5) as u8, r.below(5) == 0);
        let (mut a, mut b) = (best, best);
        scan::probe_take(&mut a, mhz, width, contrast, kind, replace);
        unsafe { c::ref_scan_probe_take(&mut b, mhz, width, contrast, kind, replace) };
        assert_eq!(a, b, "{best:?} {mhz} {width} {contrast} {kind} {replace}");
    }
}

#[test]
fn shortlist_insert_matches_c() {
    for seed in 1..=3000u64 {
        let mut r = Rng(seed);
        let (mut a, mut b) = ([Candidate::default(); CONTENDERS + 1], [Candidate::default(); CONTENDERS + 1]);
        let (mut na, mut nb) = (0u32, 0u32);
        for step in 0..30 {
            if r.below(10) == 0 { na = 0; nb = 0; }
            // Few distinct strengths so ties (earlier entry wins) come up often.
            let (ch, s, pol) = (r.below(40) as u32, [100, 500, 500, 1000, -5, i32::MIN + 1][r.below(6) as usize], r.below(2) as i32 * 2 - 1);
            scan::shortlist_insert(&mut a, &mut na, ch, s, pol);
            unsafe { c::ref_scan_shortlist_insert(&mut b, &mut nb, ch, s, pol) };
            assert_eq!((na, a), (nb, b), "seed {seed} step {step}");
        }
    }
}

fn candidate(r: &mut Rng) -> Candidate {
    let observations = [0, 1, 5, 6, 7, 20, 40][r.below(7) as usize];
    let video_checks = [0, 3, 4, 5, 12][r.below(5) as usize];
    Candidate {
        sync: Sync { mode: [0, 1, 2, 2, 2, 3][r.below(6) as usize], ..Sync::default() },
        strength: r.below(3000) as i32,
        channel: r.below(8) as u32,
        h_pairs: r.below(observations as u64 * 20 + 1) as u32,
        observations,
        valid_h: r.below(observations as u64 + 1) as u32,
        clean_lines: r.below(video_checks as u64 * 4 + 1) as u32,
        video_checks,
    }
}

#[test]
fn recheck_winner_matches_c() {
    for seed in 1..=200_000u64 {
        let mut r = Rng(seed);
        let n = 1 + r.below(4) as usize;
        let mut v: Vec<Candidate> = (0..n).map(|_| candidate(&mut r)).collect();
        // Push coverage/picture to the +12 / +5 / +128 / +256 margins.
        if n > 1 && r.below(2) == 0 {
            let cur = v[n - 1];
            v[0].observations = cur.observations.max(6);
            v[0].valid_h = cur.valid_h + r.below(3) as u32;
            v[0].video_checks = cur.video_checks;
            v[0].clean_lines = cur.clean_lines + r.below(5) as u32;
            v[0].sync.mode = 2;
        }
        let want = unsafe { c::ref_scan_recheck_winner(v.as_ptr(), n as u32) };
        assert_eq!(scan::recheck_winner(&v, n as u32), want, "seed {seed} {v:?}");
    }
}

#[test]
fn compare_winner_matches_c() {
    let channels = [5740u32, 5745, 5746, 5752, 5753, 5806, 5880, 5732];
    for seed in 1..=200_000u64 {
        let mut r = Rng(seed);
        let n = r.below(5) as usize;
        let v: Vec<Candidate> = (0..n).map(|_| candidate(&mut r)).collect();
        let mhz: Vec<u32> = v.iter().map(|k| channels[k.channel as usize]).collect();
        let masked: Vec<bool> = (0..n).map(|_| r.below(3) == 0).collect();
        let (quad, zero_on) = (r.below(4) != 0, r.below(3) != 0);
        let learned: Vec<bool> = masked.iter().map(|&m| zero_on && m).collect();
        let (mut qa, mut qb) = (7u32, 9u32);
        let a = scan::compare_winner(&v, &mhz, &learned, quad, &mut qa);
        let b = unsafe { c::ref_scan_compare_winner(v.as_ptr(), n as u32, mhz.as_ptr(), masked.as_ptr(), quad, zero_on, &mut qb) };
        assert_eq!((a, qa), (b, qb), "seed {seed} quad {quad} zero {zero_on} {masked:?} {v:?}");
    }
}
