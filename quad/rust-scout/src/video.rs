// SPDX-License-Identifier: GPL-3.0-only
// Rust port of scout_video_quality() and the decoder steps it uses, from scout_video.h
// (adapted from C5VRX by Twotoz and contributors; see quad/NOTICE). The LCD preview stays in C.
// The scratch buffers are the C ones (sv_s_u2, sv_s_lv, sv_s_p), so the preview keeps working on
// what this leaves behind. quad/parity checks result and scratch against the C on every commit.

pub const RATE: i32 = 20;           // samples per microsecond
pub const SNAP: usize = 16380;      // 819 us at 20 MS/s
pub const U2N: usize = SNAP / 2 + 1;
const LSTEP: i32 = RATE / 2;        // 0.5 us grid
const LWIN: i32 = RATE;             // 1 us window
pub const LN: usize = (SNAP - 2 - LWIN as usize) / LSTEP as usize;
pub const MAXP: usize = 48;
const SNAP_END: u32 = SNAP as u32 - 2;   // C compares against the unsigned sv_SNAP - 2

const P_EQ: u8 = 0;
const P_H: u8 = 1;
const P_BROAD: u8 = 2;

#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Pulse { pub edge: i32, pub offset256: i16, pub cls: u8 }
const _: () = assert!(core::mem::size_of::<Pulse>() == 8);

/// round(atan(n / 128) * 1024 / (2 * pi)) for the first octant.
const OCTANT: [u8; 129] = [
    0, 1, 3, 4, 5, 6, 8, 9, 10, 11, 13, 14, 15, 16, 18, 19,
    20, 22, 23, 24, 25, 27, 28, 29, 30, 31, 33, 34, 35, 36, 38, 39,
    40, 41, 42, 44, 45, 46, 47, 48, 49, 51, 52, 53, 54, 55, 56, 57,
    58, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 74, 75,
    76, 77, 78, 79, 80, 81, 82, 83, 84, 84, 85, 86, 87, 88, 89, 90,
    91, 92, 93, 94, 95, 96, 96, 97, 98, 99, 100, 101, 102, 102, 103, 104,
    105, 106, 106, 107, 108, 109, 110, 110, 111, 112, 113, 113, 114, 115, 116, 116,
    117, 118, 119, 119, 120, 121, 121, 122, 123, 123, 124, 125, 125, 126, 127, 127,
    128,
];

/// Phase of one packed IQ10 word (I bits 0-9, Q bits 10-19), 1024 steps per turn.
pub fn iq_phase(word: u32) -> u32 {
    let i = ((word << 22) as i32) >> 22;
    let q = ((word << 12) as i32) >> 22;
    let (x, y) = (i.unsigned_abs(), q.unsigned_abs());
    if x | y == 0 { return 0; }
    let mut a = if y <= x { u32::from(OCTANT[((y * 128 + x / 2) / x) as usize]) }
                else { 256 - u32::from(OCTANT[((x * 128 + y / 2) / y) as usize]) };
    if i < 0 { a = 512 - a; }
    if q < 0 { (1024 - a) & 1023 } else { a }
}

/// Unwrapped phase at even samples, raw IQ precision kept through the unwrap.
fn discriminate(s: &[u32], u2: &mut [i32]) {
    let mut u: i32 = 0;
    let mut prev = iq_phase(s[0]);
    u2[0] = 0;
    for n in (2..SNAP).step_by(2) {
        let middle = iq_phase(s[n - 1]);
        let phase = iq_phase(s[n]);
        u += (middle.wrapping_sub(prev).wrapping_add(512) & 1023) as i32
            + (phase.wrapping_sub(middle).wrapping_add(512) & 1023) as i32 - 1024;
        prev = phase;
        u2[n / 2] = (u + 2) >> 2;
    }
}

struct Decoder<'a> { pol: i32, u2: &'a mut [i32], lv: &'a mut [i32], p: &'a mut [Pulse], np: usize }

impl Decoder<'_> {
    /// Mean frequency over [a, b) (even sample indices), scaled to 1 us.
    fn level(&self, a: i32, b: i32) -> i32 {
        self.pol * (self.u2[(b >> 1) as usize] - self.u2[(a >> 1) as usize]) * (LWIN / 2) / ((b - a) >> 1)
    }

    fn levels(&mut self) {
        for k in 0..LN as i32 { self.lv[k as usize] = self.level(k * LSTEP, k * LSTEP + LWIN); }
    }

    /// Runs below th: H sync 3-6.5 us, equalising 1-2.5 us, broad 23-31 us.
    fn find_pulses(&mut self, th: i32) {
        self.np = 0;
        let ln = LN as i32;
        let mut k0 = -1;
        let mut k = 0;
        while k <= ln && self.np < MAXP {
            let low = k < ln && self.lv[k as usize] < th;
            if low && k0 < 0 { k0 = k; }
            if !low && k0 >= 0 {
                let d = k - k0;
                if k0 > 0 && k < ln {
                    let cls = match d { 46..=62 => P_BROAD, 6..=13 => P_H, 2..=5 => P_EQ, _ => 0xFF };
                    self.p[self.np].cls = cls;   // C writes the slot even for a rejected run
                    if cls != 0xFF {
                        // Interpolate the threshold crossing within the final 100 ns step.
                        let mut e = k0 * LSTEP + LSTEP;
                        let mut offset: i16 = 0;
                        let mut s = (k0 - 1) * LSTEP + LSTEP;
                        while s <= k0 * LSTEP + LWIN {
                            if s - LWIN / 2 < 0 || (s + LWIN / 2) as u32 > SNAP_END { s += 2; continue; }
                            let current = self.level(s - LWIN / 2, s + LWIN / 2);
                            if current >= th { s += 2; continue; }
                            e = s;
                            if s >= LWIN / 2 + 2 {
                                let previous = self.level(s - LWIN / 2 - 2, s + LWIN / 2 - 2);
                                if previous >= th {
                                    offset = (((th - current) * 512 / (previous - current)) as i16).wrapping_neg();
                                }
                            }
                            break;
                        }
                        self.p[self.np].offset256 = offset;
                        self.p[self.np].edge = e;
                        self.np += 1;
                    }
                }
                k0 = -1;
            }
            k += 1;
        }
    }

    fn acquire_threshold(&self) -> i32 {
        let lv = &self.lv[..LN];
        let (lo, hi) = (*lv.iter().min().unwrap(), *lv.iter().max().unwrap());
        if lo == hi { return lo; }
        let mut hist = [0u32; 64];
        for &v in lv { hist[((v - lo) * 63 / (hi - lo)) as usize] += 1; }
        let (mut total, mut q03, mut q50, mut got_tip) = (0u32, 0i32, 0i32, false);
        for (k, &h) in hist.iter().enumerate() {
            total += h;
            if !got_tip && total >= (LN as u32 * 3 + 99) / 100 { q03 = k as i32; got_tip = true; }
            if total >= LN as u32 / 2 { q50 = k as i32; break; }
        }
        // A vertical snapshot may be mostly sync. Keep a threshold above its tip.
        if q50 <= q03 + 1 { return lo + (hi - lo) * 15 / 100; }
        lo + (hi - lo) * (3 * q03 + 2 * q50) / (5 * 63)
    }

    fn h_pair(&self, a: usize, b: usize) -> bool {
        let (a, b) = (self.p[a], self.p[b]);
        let d = b.edge - a.edge;
        a.cls == P_H && b.cls == P_H && (1250..=1300).contains(&d)
    }

    /// Isolated pulse pairs can be picture edges or noise.
    fn h_chain(&self, j: usize) -> bool {
        let prev = j > 0 && self.h_pair(j - 1, j);
        let next = j + 1 < self.np && self.h_pair(j, j + 1);
        (prev && next) || (prev && j >= 2 && self.h_pair(j - 2, j - 1))
            || (next && j + 2 < self.np && self.h_pair(j + 1, j + 2))
    }

    fn horizontal_timing(&self) -> (u32, i32) {
        let (mut pairs, mut span) = (0, 0);
        for j in 1..self.np {
            if self.h_pair(j - 1, j) { span += self.p[j].edge - self.p[j - 1].edge; pairs += 1; }
        }
        (pairs, span)
    }

    fn phase_outside(&self, index: i32, low: i32, high: i32) -> bool {
        let i = index as usize;
        let level = self.pol * (self.u2[i + 1] - self.u2[i]) * (LWIN / 2);
        level < low || level > high
    }

    /// A line counts unless impulses or bad 1 us windows in its active picture say a burst corrupted it.
    fn active_line_clean(&self, edge: i32, porch: i32, depth: i32, pal: bool) -> bool {
        let active = edge + if pal { 210 } else { 188 };
        let width = if pal { 1040 } else { 1052 };
        if (active + width) as u32 > SNAP_END { return false; }
        let (low, high) = (porch - 3 * depth / 2, porch + 3 * depth);
        let mut impulses = 0;
        let mut p = active;
        while p < active + width {
            if self.phase_outside(p / 2, low, high) { impulses += 1; if impulses >= 8 { return false; } }
            p += 2;
        }
        let mut bad = 0;
        let mut p = active;
        while p + LWIN <= active + width {
            let level = self.level(p, p + LWIN);
            if level < porch - depth / 2 || level > high { bad += 1; if bad >= 5 { return false; } }
            p += LWIN;
        }
        true
    }
}

/// Clean analog video lines in one 819 us capture, for sync polarity `polarity` (+1/-1).
/// `u2`, `lv` and `p` are the decoder scratch (U2N, LN and MAXP entries); `np` gets the pulse count.
pub fn quality(samples: &[u32], polarity: i32, u2: &mut [i32], lv: &mut [i32], p: &mut [Pulse], np: &mut u32) -> u32 {
    let mut d = Decoder { pol: polarity, u2, lv, p, np: 0 };
    discriminate(&samples[..SNAP], d.u2);
    d.levels();
    let th = d.acquire_threshold();
    d.find_pulses(th);
    let (pairs, span) = d.horizontal_timing();
    let pal = span * 2 > pairs as i32 * 2551;
    let mut clean = 0;
    if pairs >= 3 {
        for j in 0..d.np {
            let edge = d.p[j].edge;
            if (edge + 170) as u32 > SNAP_END || !d.h_chain(j) { continue; }
            let porch = d.level(edge + 120, edge + 170);
            let depth = porch - d.level(edge + 20, edge + 80);
            if depth > 0 && d.active_line_clean(edge, porch, depth, pal) { clean += 1; }
        }
    }
    *np = d.np as u32;
    clean
}

/// One line's verdict on a given unwrapped phase (lets tests reach the impulse and bad-window limits).
#[allow(dead_code)] // reached only by quad/parity
pub fn line_counts(u2: &mut [i32], polarity: i32, edge: i32, porch: i32, depth: i32, pal: bool) -> bool {
    Decoder { pol: polarity, u2, lv: &mut [], p: &mut [], np: 0 }.active_line_clean(edge, porch, depth, pal)
}

/// C ABI for cyd_ui.h: same buffers as scout_video.h's sv_s_u2 / sv_s_lv / sv_s_p / sv_s_np.
#[no_mangle]
pub unsafe extern "C" fn rust_video_quality(samples: *const u32, polarity: i32, u2: *mut i32, lv: *mut i32,
                                            p: *mut Pulse, np: *mut u32) -> u32 {
    use core::slice::from_raw_parts_mut as s;
    quality(core::slice::from_raw_parts(samples, SNAP), polarity, s(u2, U2N), s(lv, LN), s(p, MAXP), &mut *np)
}
