// SPDX-License-Identifier: GPL-3.0-or-later
// Port of c5_dsp.h's power spectrum (ESPsoup): mean removal, Hann window, radix-2 FFT, averaging, 0.01 dB.
// The capture and the float-built tables (Q14 sine, log2 mantissa) stay in C and come in by pointer, so the
// device keeps bit-identical tables whatever libm does. quad/parity checks it against the C.

/// Sign-extends the 10-bit I (bits 0..9) and Q (bits 10..19) of a capture word.
#[inline(always)]
fn iq(w: u32) -> (i32, i32) { (((w << 22) as i32) >> 22, ((w << 12) as i32) >> 22) }

/// In-place radix-2 complex FFT on (re, im) pairs, Q14 twiddles. `x.len() == 2 * n`, n a power of two <= 1024.
#[inline(never)] // stays a separate function so it really lands in IRAM
#[link_section = ".iram1.rust_fft"] // IRAM like the C fft_i32: the scan loop runs it on every spectrum
pub fn fft(x: &mut [i32], n: usize, sin: &[i16; 1024]) {
    let mut j = 0usize;
    for i in 1..n {
        let mut bit = n >> 1;
        while j & bit != 0 { j ^= bit; bit >>= 1; }
        j ^= bit;
        if i < j { x.swap(2 * i, 2 * j); x.swap(2 * i + 1, 2 * j + 1); }
    }
    // Butterflies over chunks: no index arithmetic, so no bounds checks in the IRAM hot loop.
    let mut len = 2;
    while len <= n {
        let step = 1024 / len;
        for blk in x[..2 * n].chunks_exact_mut(2 * len) {
            let (lo, hi) = blk.split_at_mut(len);
            for (k, (a, b)) in lo.chunks_exact_mut(2).zip(hi.chunks_exact_mut(2)).enumerate() {
                let c = i64::from(sin[(k * step + 256) & 1023]);
                let s = -i64::from(sin[(k * step) & 1023]);
                let (b0, b1) = (i64::from(b[0]), i64::from(b[1]));
                let br = ((b0 * c - b1 * s) >> 14) as i32;
                let bi = ((b0 * s + b1 * c) >> 14) as i32;
                b[0] = a[0].wrapping_sub(br);
                b[1] = a[1].wrapping_sub(bi);
                a[0] = a[0].wrapping_add(br);
                a[1] = a[1].wrapping_add(bi);
            }
        }
        len <<= 1;
    }
}

/// 100*log10(v) by log2 from the leading bit and a 65-entry mantissa table (`lt[j] = round(30103*log2(1+j/64))`).
pub fn db100(v: u64, lt: &[i16; 65]) -> i32 {
    if v == 0 { return -10000; }
    let e = 63 - v.leading_zeros() as i32;
    let frac = (if e >= 6 { (v >> (e - 6)) & 63 } else { (v << (6 - e)) & 63 }) as usize;
    (e * 30103 + i32::from(lt[frac])) / 100
}

/// Averaged power spectrum of `navg` blocks of `nfft` capture words, written to `out` in host orientation
/// (-fs/2..+fs/2, Q negated) as 0.01 dB minus 60 dB. `x` (2*nfft) and `acc` (nfft) are workspace.
pub fn power(samples: &[u32], nfft: usize, navg: usize, sin: &[i16; 1024], lt: &[i16; 65],
             x: &mut [i32], acc: &mut [u64], out: &mut [i16]) {
    let n = nfft * navg;
    acc[..nfft].fill(0);
    let (mut si, mut sq) = (0i64, 0i64);
    for &w in &samples[..n] { let (i, q) = iq(w); si += i64::from(i); sq += i64::from(q); }
    let (mi, mq) = ((si * 16 / n as i64) as i32, (sq * 16 / n as i64) as i32);
    for a in 0..navg {
        for (j, &w) in samples[a * nfft..(a + 1) * nfft].iter().enumerate() {
            let win = 16384 - i32::from(sin[((j * 1024) / nfft + 256) & 1023]); // Hann, Q14
            let (i, q) = iq(w);
            x[2 * j] = (i * 16 - mi).wrapping_mul(win) >> 15;
            x[2 * j + 1] = (q * 16 - mq).wrapping_mul(win) >> 15;
        }
        fft(&mut x[..2 * nfft], nfft, sin);
        for j in 0..nfft {
            let (re, im) = (i64::from(x[2 * j]), i64::from(x[2 * j + 1]));
            acc[j] = acc[j].wrapping_add(((re * re) as u64).wrapping_add((im * im) as u64));
        }
    }
    // Device bin k (I+jQ) is host frequency -k: host bin h holds device index (nfft/2 - h) mod nfft.
    for (h, o) in out[..nfft].iter_mut().enumerate() {
        let k = (nfft / 2 + nfft - h) % nfft;
        *o = (db100(acc[k] / navg as u64, lt) - 6000) as i16;
    }
}

// C ABI for c5_dsp.h. nfft is a power of two in 64..=1024 and navg >= 1 (the SPEC parser and the scan loop
// only pass those); the buffers hold what `power` documents.
mod ffi {
    use super::*;
    use core::slice::{from_raw_parts, from_raw_parts_mut};
    #[no_mangle] pub unsafe extern "C" fn rust_db100(v: u64, lt: *const [i16; 65]) -> i32 { db100(v, &*lt) }
    #[no_mangle] pub unsafe extern "C" fn rust_spec_power(samples: *const u32, nfft: u32, navg: u32, sin: *const [i16; 1024],
                                                          lt: *const [i16; 65], x: *mut i32, acc: *mut u64, out: *mut i16) {
        let (nfft, navg) = (nfft as usize, navg as usize);
        power(from_raw_parts(samples, nfft * navg), nfft, navg, &*sin, &*lt,
              from_raw_parts_mut(x, 2 * nfft), from_raw_parts_mut(acc, nfft), from_raw_parts_mut(out, nfft));
    }
}
