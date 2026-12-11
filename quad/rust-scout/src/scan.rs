// SPDX-License-Identifier: GPL-3.0-or-later
// Scan-loop decisions from cyd_ui.h: digital probe classification, the analog shortlist, the recheck
// winner and the comparison winner. Radio work (tuning, captures, timing) stays in C and passes its
// results in. quad/parity checks every function against the C it replaced.

use crate::track::{Hit, RF_UNKNOWN};

const RF_O4: u8 = 2;
const RF_AVATAR: u8 = 3;
const RF_DJI: u8 = 4;
pub const TIMING_O4: u32 = 1;
pub const TIMING_AVATAR: u32 = 2;
pub const TIMING_DJI_15: u32 = 4;

const FPV_VERIFY: u32 = 1;
const FPV_HIT: u32 = 2;
pub const CONTENDERS: usize = 3;
const COMPARE_VIDEO_MIN: u32 = 4;
const NEARBY_MHZ: u32 = 6;
const RECHECK_GAIN: u32 = 12;
const RECHECK_MIN_CHECKS: u32 = 6;

/// fpv_scan_t
#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Sync { pub mode: u32, pub h_bursts: u32, pub v_bursts: u32, pub polarity: i32, pub deadline: i64, pub last_sync: i64 }

/// scout_candidate_t
#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Candidate {
    pub sync: Sync,
    pub strength: i32,
    pub channel: u32, pub h_pairs: u32, pub observations: u32, pub valid_h: u32, pub clean_lines: u32, pub video_checks: u32,
}
const _: () = assert!(core::mem::size_of::<Sync>() == 32);
const _: () = assert!(core::mem::size_of::<Candidate>() == 64);

/// Timing profiles worth trying on a digital-looking hump.
pub fn probe_profiles(mhz: u32, width_khz: u32) -> u32 {
    let mut p = 0;
    if (5725..=5850).contains(&mhz) && width_khz >= 6250 { p |= TIMING_O4 | TIMING_DJI_15; }
    if (5650..=5925).contains(&mhz) && (14000..=24000).contains(&width_khz) { p |= TIMING_AVATAR; }
    p
}

/// The family a timing match names; anything but one exact profile stays unknown.
pub fn probe_kind(matched: u32) -> u8 {
    match matched { TIMING_O4 => RF_O4, TIMING_AVATAR => RF_AVATAR, TIMING_DJI_15 => RF_DJI, _ => RF_UNKNOWN }
}

/// Keeps the sweep's best digital hit: named beats unknown, then contrast. The C compares the untruncated
/// 32-bit contrast against the stored 16-bit one, so `contrast` comes in full width.
pub fn probe_take(best: &mut Hit, mhz: u32, width_khz: u32, contrast: u32, kind: u8, replace: bool) {
    let (named, best_named) = (kind > RF_UNKNOWN, best.kind > RF_UNKNOWN);
    if replace || (named && !best_named) || (named == best_named && contrast > u32::from(best.contrast)) {
        *best = Hit { mhz: mhz as u16, width_khz: width_khz as u16, contrast: contrast as u16, kind };
    }
}

/// Inserts a shortlisted channel by RF strength (strongest first, earlier wins ties), keeping CONTENDERS.
pub fn shortlist_insert(c: &mut [Candidate; CONTENDERS + 1], count: &mut u32, channel: u32, strength: i32, polarity: i32) {
    let mut index = 0;
    while index < *count && strength <= c[index as usize].strength { index += 1; }
    // C tests == CONTENDERS; >= also covers a full recheck list (count 4), where the C would write past the end.
    if index as usize >= CONTENDERS { return; }
    if (*count as usize) < CONTENDERS { *count += 1; }
    let mut i = *count - 1;
    while i > index { c[i as usize] = c[i as usize - 1]; i -= 1; }
    c[index as usize] = Candidate {
        channel, strength,
        sync: Sync { mode: FPV_VERIFY, polarity, deadline: i64::MAX, ..Sync::default() },
        ..Candidate::default()
    };
}

fn coverage(c: &Candidate) -> u32 { 100u32.wrapping_mul(c.valid_h) / c.observations }
fn picture(c: &Candidate) -> u32 { if c.video_checks != 0 { 256u32.wrapping_mul(c.clean_lines) / c.video_checks } else { 0 } }

/// Recheck: the last candidate is the current lock; another one wins only if clearly steadier or cleaner.
pub fn recheck_winner(c: &[Candidate], count: u32) -> i32 {
    let Some(n) = count.checked_sub(1) else { return -1 };
    let current = &c[n as usize];
    if current.observations < RECHECK_MIN_CHECKS { return -1; }
    let (cur_cov, cur_pic) = (coverage(current), picture(current));
    let (mut best, mut best_cov, mut best_pic) = (-1i32, 0u32, 0u32);
    for (i, k) in c[..n as usize].iter().enumerate() {
        if k.sync.mode != FPV_HIT || k.observations < RECHECK_MIN_CHECKS { continue; }
        let (cov, pic) = (coverage(k), picture(k));
        let comparable = current.video_checks >= COMPARE_VIDEO_MIN && k.video_checks >= COMPARE_VIDEO_MIN;
        let steadier = cov >= cur_cov.wrapping_add(RECHECK_GAIN) && (!comparable || pic.wrapping_add(128) >= cur_pic);
        let cleaner = comparable && cov.wrapping_add(5) >= cur_cov && pic >= cur_pic.wrapping_add(256);
        if (steadier || cleaner) && (best < 0 || cov > best_cov || (cov == best_cov && pic > best_pic)) {
            best = i as i32;
            best_cov = cov;
            best_pic = pic;
        }
    }
    best
}

/// Comparison: best sync quality wins, a learned self-emission never displaces an external contact, and a
/// near neighbour with a clearly cleaner picture takes over (overlapping channels clip the same sync).
/// `mhz[i]` and `learned[i]` describe candidate i; `quad` is CONFIG_SCOUT_QUAD.
pub fn compare_winner(c: &[Candidate], mhz: &[u32], learned: &[bool], quad: bool, quality: &mut u32) -> i32 {
    let learned = |i: usize| quad && learned[i];
    let (mut best, mut best_quality) = (-1i32, 0u32);
    for (i, k) in c.iter().enumerate() {
        if k.sync.mode != FPV_HIT || k.observations == 0 { continue; }
        let q = 256u32.wrapping_mul(k.h_pairs) / k.observations;
        let prefer = best < 0 || if learned(i) != learned(best as usize) { !learned(i) } else { q > best_quality };
        if prefer { best = i as i32; best_quality = q; }
    }
    if best >= 0 && c[best as usize].video_checks >= COMPARE_VIDEO_MIN {
        let reference = best as usize;
        let r = &c[reference];
        let mut clean = 256u32.wrapping_mul(r.clean_lines) / r.video_checks;
        let minimum = clean.wrapping_add(256);
        for (i, k) in c.iter().enumerate() {
            if i == reference || k.sync.mode != FPV_HIT || k.observations == 0 || k.video_checks < COMPARE_VIDEO_MIN ||
               (mhz[i] as i32 - mhz[reference] as i32).unsigned_abs() > NEARBY_MHZ { continue; }
            if !learned(best as usize) && learned(i) { continue; }
            let score = 256u32.wrapping_mul(k.clean_lines) / k.video_checks;
            if score >= minimum && score > clean {
                best = i as i32;
                clean = score;
                best_quality = 256u32.wrapping_mul(k.h_pairs) / k.observations;
            }
        }
    }
    *quality = best_quality;
    best
}

// C ABI for cyd_ui.h. Pointers are never null; arrays hold `count` entries.
mod ffi {
    use super::*;
    use core::slice::from_raw_parts;
    #[no_mangle] pub extern "C" fn rust_scan_probe_profiles(mhz: u32, width_khz: u32) -> u32 { probe_profiles(mhz, width_khz) }
    #[no_mangle] pub extern "C" fn rust_scan_probe_kind(matched: u32) -> u8 { probe_kind(matched) }
    #[no_mangle] pub unsafe extern "C" fn rust_scan_probe_take(best: *mut Hit, mhz: u32, width_khz: u32, contrast: u32, kind: u8, replace: bool) {
        probe_take(&mut *best, mhz, width_khz, contrast, kind, replace)
    }
    #[no_mangle] pub unsafe extern "C" fn rust_scan_shortlist_insert(c: *mut [Candidate; CONTENDERS + 1], count: *mut u32, channel: u32, strength: i32, polarity: i32) {
        shortlist_insert(&mut *c, &mut *count, channel, strength, polarity)
    }
    #[no_mangle] pub unsafe extern "C" fn rust_scan_recheck_winner(c: *const Candidate, count: u32) -> i32 {
        if count == 0 { return -1; }
        recheck_winner(from_raw_parts(c, count as usize), count)
    }
    #[no_mangle] pub unsafe extern "C" fn rust_scan_compare_winner(c: *const Candidate, mhz: *const u32, learned: *const bool, count: u32, quad: bool, quality: *mut u32) -> i32 {
        let n = count as usize;
        if n == 0 { *quality = 0; return -1; }
        compare_winner(from_raw_parts(c, n), from_raw_parts(mhz, n), from_raw_parts(learned, n), quad, &mut *quality)
    }
}
