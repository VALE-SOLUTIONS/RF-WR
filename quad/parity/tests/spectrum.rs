// SPDX-License-Identifier: GPL-3.0-only
// c5_dsp.h power spectrum (C, frozen in c/spectrum_reference.h) vs rust-scout/src/spectrum.rs.
use rfwr_parity::{reference as c, spectrum, Rng};

fn tables() -> (&'static [i16; 1024], &'static [i16; 65]) { unsafe { (&*c::ref_sin_tab(), &*c::ref_db100_lt()) } }

#[test]
fn db100_matches_c() {
    let (_, lt) = tables();
    let mut r = Rng(11);
    for e in 0..64 { for d in [0u64, 1, 2] {
        let v = (1u64 << e).wrapping_add(d).wrapping_sub(1);
        assert_eq!(spectrum::db100(v, lt), unsafe { c::ref_db100(v) }, "{v}");
    } }
    for _ in 0..500_000 {
        let v = r.next() >> r.below(64);
        assert_eq!(spectrum::db100(v, lt), unsafe { c::ref_db100(v) }, "{v}");
    }
}

#[test]
fn fft_matches_c() {
    let (sin, _) = tables();
    for seed in 1..=400u64 {
        let mut r = Rng(seed);
        let n = 1usize << (1 + r.below(10));
        // Up to full 10-bit-times-16 windowed amplitudes, plus a few huge values to reach the wrapping paths.
        let big = r.below(10) == 0;
        let x: Vec<i32> = (0..2 * n).map(|_| if big { r.next() as i32 } else { r.below(32_768) as i32 - 16_384 }).collect();
        let (mut a, mut b) = (x.clone(), x);
        spectrum::fft(&mut a, n, sin);
        unsafe { c::ref_fft(b.as_mut_ptr(), n as u32) };
        assert_eq!(a, b, "seed {seed} n {n}");
    }
}

/// 10-bit I/Q words: noise, a tone at a random bin, a DC offset, or full-scale clipping.
fn capture(r: &mut Rng, n: usize) -> Vec<u32> {
    let kind = r.below(4);
    let (dc_i, dc_q) = (r.below(200) as i32 - 100, r.below(200) as i32 - 100);
    let (f, amp) = (r.below(1024) as f64 / 1024.0, r.below(512) as f64);
    (0..n).map(|j| {
        let (i, q) = match kind {
            0 => (r.below(1024) as i32 - 512, r.below(1024) as i32 - 512),
            1 => { let p = 2.0 * core::f64::consts::PI * f * j as f64; ((amp * p.cos()) as i32 + dc_i, (amp * p.sin()) as i32 + dc_q) }
            2 => (dc_i * 5, dc_q * 5),
            _ => (if r.below(2) == 0 { 511 } else { -512 }, if r.below(2) == 0 { 511 } else { -512 }),
        };
        let (i, q) = (i.clamp(-512, 511), q.clamp(-512, 511));
        (i as u32 & 1023) | ((q as u32 & 1023) << 10) | ((r.below(4096) as u32) << 20) // upper bits are ignored
    }).collect()
}

#[test]
fn power_matches_c() {
    let (sin, lt) = tables();
    for seed in 1..=300u64 {
        let mut r = Rng(seed);
        let nfft = 64usize << r.below(5);
        let navg = 1 + r.below(8) as usize;
        let s = capture(&mut r, nfft * navg);
        let (mut xa, mut xb) = (vec![0i32; 2 * nfft], vec![0i32; 2 * nfft]);
        let (mut aa, mut ab) = (vec![7u64; nfft], vec![9u64; nfft]);
        let (mut oa, mut ob) = (vec![0i16; nfft], vec![1i16; nfft]);
        spectrum::power(&s, nfft, navg, sin, lt, &mut xa, &mut aa, &mut oa);
        unsafe { c::ref_spec_power(s.as_ptr(), nfft as u32, navg as u32, ob.as_mut_ptr(), xb.as_mut_ptr(), ab.as_mut_ptr()) };
        assert_eq!((&oa, &aa, &xa), (&ob, &ab, &xb), "seed {seed} nfft {nfft} navg {navg}");
    }
}
