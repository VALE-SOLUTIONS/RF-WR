// SPDX-License-Identifier: GPL-3.0-only
// c5_engine.h capture bookkeeping (C, frozen in c/capture_reference.h) vs rust-scout/src/capture.rs, on
// simulated dumps: complete, short, overrunning, and two-half captures with every flip lag around the margin.
use rfwr_parity::{capture::{self, FLIP_MARGIN, HALF_WORDS, SENTINEL}, reference as c, Rng};

const AREA: usize = 2 * HALF_WORDS + 8;

/// What the RF dump leaves behind after prepare(): `written` samples from word 0, a late start of `lag` words
/// in the upper half for two-half captures, and an optional overrun past n.
fn dump(r: &mut Rng, w: &mut [u32], n: usize, written: usize, lag: usize, overrun: bool) {
    let sample = |r: &mut Rng| { let v = r.next() as u32 & 0xfffff; if v == SENTINEL { 0 } else { v } };
    if capture::big(n) {
        for j in 0..HALF_WORDS.min(written) { w[j] = sample(r); }
        // The writer reached the upper half `lag` words late, then wrote on; it also wraps into the lower half.
        for j in HALF_WORDS + lag..(HALF_WORDS + written.saturating_sub(HALF_WORDS)).min(2 * HALF_WORDS) { w[j] = sample(r); }
        for j in 0..lag.min(written) { w[j] = sample(r); }
    } else {
        for j in 0..written.min(n) { w[j] = sample(r); }
        if overrun { w[n + r.below(4) as usize] = sample(r); }
    }
}

#[test]
fn finish_matches_c() {
    let mut seen = [0u32; 4];
    for seed in 1..=3000u64 {
        let mut r = Rng(seed);
        // 16381..16383 crash the C (see big_capture_just_past_one_half); the next test covers them in Rust.
        let n = match r.below(4) { 0 => 1 + r.below(16380) as usize, 1 => [16376, 16379, 16380, 16384, 16385, 16387][r.below(6) as usize],
                                   _ => HALF_WORDS + r.below(16320) as usize + 1 };
        let written = if r.below(6) == 0 { r.below(n as u64) as usize } else { 2 * HALF_WORDS };
        let lag = [0, 1, 7, FLIP_MARGIN - 1, FLIP_MARGIN, FLIP_MARGIN + 1, 200][r.below(7) as usize];
        let (overrun, done) = (r.below(5) == 0, r.below(10) != 0);
        let (mut a, mut b) = (vec![0u32; AREA], vec![0u32; AREA]);
        unsafe { capture::prepare(a.as_mut_ptr(), n); c::ref_capture_prepare(b.as_mut_ptr(), n as u32); }
        assert_eq!(a, b, "prepare seed {seed} n {n}");
        let mut d = Rng(seed ^ 77);
        dump(&mut d, &mut a, n, written, lag, overrun);
        b.copy_from_slice(&a);
        let (code, l) = unsafe { capture::finish(a.as_mut_ptr(), n, done) };
        let mut lb = 99;
        let cb = unsafe { c::ref_capture_finish(b.as_mut_ptr(), n as u32, done, &mut lb) };
        assert_eq!((code, l), (cb, lb), "seed {seed} n {n} written {written} lag {lag}");
        assert!(a == b, "buffer differs: seed {seed} n {n} lag {lag}");
        seen[code as usize] += 1;
    }
    assert!(seen.iter().all(|&k| k > 50), "every outcome exercised: {seen:?}");
}

#[test]
fn pack_and_wire_match_c() {
    for seed in 1..=2000u64 {
        let mut r = Rng(seed);
        let n = r.below(600) as usize;
        let format = [0, 16, 20, 32][r.below(4) as usize];
        assert_eq!(capture::wire(n, format), unsafe { c::ref_capture_wire(n as u32, format) });
        let words: Vec<u32> = (0..n + 2).map(|_| r.next() as u32).collect();
        let (mut a, mut b) = (words.clone(), words);
        unsafe { capture::pack(a.as_mut_ptr(), n as u32 as usize, format); c::ref_capture_pack(b.as_mut_ptr(), n as u32, format); }
        assert_eq!(a, b, "seed {seed} n {n} format {format}");
    }
}

/// Regression: n = 16381..16383 uses both halves but needs nothing from the upper one. The C memmoved
/// (n - 16384) words as unsigned there, i.e. about 4 G words, and crashed.
#[test]
fn big_capture_just_past_one_half() {
    for n in 16381..=16383usize {
        for lag in [0usize, 5, FLIP_MARGIN] {
            let mut w = vec![0u32; AREA];
            unsafe { capture::prepare(w.as_mut_ptr(), n) };
            let mut r = Rng(n as u64 * 100 + lag as u64);
            dump(&mut r, &mut w, n, 2 * HALF_WORDS, lag, false);
            let lower: Vec<u32> = w[lag..HALF_WORDS].iter().chain(&w[..lag]).copied().collect();
            let (code, l) = unsafe { capture::finish(w.as_mut_ptr(), n, true) };
            assert_eq!((code, l as usize), (capture::OK, lag), "n {n} lag {lag}");
            assert_eq!(&w[..HALF_WORDS], &lower[..], "lower half re-ordered, n {n} lag {lag}");
        }
    }
}
