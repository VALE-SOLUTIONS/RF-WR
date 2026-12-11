// SPDX-License-Identifier: GPL-3.0-only
//! The Rust port, compiled for the host straight from rust-scout's sources, plus the C reference.

#[path = "../../rust-scout/src/track.rs"]
pub mod track;
#[path = "../../rust-scout/src/quad.rs"]
pub mod quad;
#[path = "../../rust-scout/src/video.rs"]
pub mod video;
#[path = "../../rust-scout/src/rid.rs"]
pub mod rid;
#[path = "../../rust-scout/src/scan.rs"]
pub mod scan;
#[path = "../../rust-scout/src/spectrum.rs"]
pub mod spectrum;
#[path = "../../rust-scout/src/dc.rs"]
pub mod dc;
#[path = "../../rust-scout/src/capture.rs"]
pub mod capture;

pub mod reference {
    use crate::{quad::{Blink, Own, View, Zero}, track::Track};
    extern "C" {
        pub fn ref_quad_own_link(mhz: u32, digital: bool, width: u32, skip: u32) -> Own;
        pub fn ref_quad_overlaps(own: Own, mhz: u32, width: u32) -> bool;
        pub fn ref_quad_skip_analog_link(own: Own, mhz: u32) -> bool;
        pub fn ref_quad_skip_digital_link(own: Own, mhz: u32) -> bool;
        pub fn ref_quad_db(contrast: i32) -> u32;
        pub fn ref_quad_channel(mhz: u32, name: *mut [u8; 3], shown: *mut u32);
        pub fn ref_quad_lines(v: *const View, blink_off: bool, out: *mut [[u8; 17]; 4]);
        pub fn ref_quad_blink_off(b: *mut Blink, v: *const View, now: i64) -> bool;
        pub fn ref_quad_zero_start(z: *mut Zero, now: i64);
        pub fn ref_quad_zero_learn(z: *mut Zero, mhz: u32, strength: i32);
        pub fn ref_quad_zero_masks(z: *const Zero, mhz: u32, strength: i32) -> bool;
        pub fn ref_quad_crc8(crc: u8, p: *const u8, n: usize) -> u8;
        pub fn ref_quad_msp_bytes(frame: *mut [u8; 64], have: *mut u32, bytes: *const u8, n: i32, fc: *mut Own) -> bool;
        pub fn ref_quad_parse_own(args: *const u8, own: *mut Own) -> bool;
        pub fn ref_quad_text_frame(slot: u32, text: *const u8, out: *mut [u8; 41]) -> usize;
        pub fn ref_video_quality(samples: *const u32, polarity: i32, u2: *mut i32, lv: *mut i32,
                                 p: *mut crate::video::Pulse, np: *mut u32) -> u32;
        pub fn ref_active_video_quality(u2: *const i32, polarity: i32, edge: i32, porch: i32, depth: i32, pal: bool) -> u32;
        pub fn ref_rid_merge(r: *mut crate::rid::Report, old: *const crate::rid::Report);
        pub fn ref_rid_trend_add(e: *mut crate::rid::Entry, now: i64);
        pub fn ref_rid_trend(e: *const crate::rid::Entry, now: i64) -> i32;
        pub fn ref_rid_store(list: *mut [crate::rid::Entry; 4], p: *const crate::rid::Packet, now: i64);
        pub fn ref_rid_recent(s: *mut crate::rid::State, now: i64) -> u32;
        pub fn ref_rid_names(s: *mut crate::rid::State, now: i64) -> u32;
        pub fn ref_rid_finish_window(s: *mut crate::rid::State, now: i64);
        pub fn ref_rid_live(s: *mut crate::rid::State, now: i64) -> u32;
        pub fn ref_rid_record(s: *mut crate::rid::State, p: *const crate::rid::Packet, now: i64);
        pub fn ref_rid_sizes(out: *mut [u32; 3]) -> u32;
        pub fn ref_quad_view(st: *mut crate::quad::Step, z: *mut Zero, own: Own, seen: *const crate::quad::Seen, now: i64, out: *mut View);
        pub fn ref_sizeof_seen() -> u32;
        pub fn ref_sizeof_zero() -> u32;
        pub fn ref_sizeof_view() -> u32;
        pub fn ref_rf_finish_sweep(track: *mut Track) -> bool;
        pub fn ref_scan_probe_profiles(mhz: u32, width: u32) -> u32;
        pub fn ref_scan_probe_kind(matched: u32) -> u8;
        pub fn ref_scan_probe_take(best: *mut crate::track::Hit, mhz: u32, width: u32, contrast: u32, kind: u8, replace: bool);
        pub fn ref_scan_shortlist_insert(c: *mut [crate::scan::Candidate; 4], count: *mut u32, channel: u32, strength: i32, polarity: i32);
        pub fn ref_scan_recheck_winner(c: *const crate::scan::Candidate, count: u32) -> i32;
        pub fn ref_scan_compare_winner(c: *const crate::scan::Candidate, count: u32, mhz: *const u32, masked: *const bool,
                                       quad: bool, zero_on: bool, quality: *mut u32) -> i32;
        pub fn ref_sizeof_candidate() -> u32;
        pub fn ref_sin_tab() -> *const [i16; 1024];
        pub fn ref_db100_lt() -> *const [i16; 65];
        pub fn ref_db100(v: u64) -> i32;
        pub fn ref_capture_prepare(w: *mut u32, n: u32);
        pub fn ref_capture_finish(w: *mut u32, n: u32, done: bool, lag: *mut u32) -> u32;
        pub fn ref_capture_pack(b: *mut u32, n: u32, format: u32);
        pub fn ref_capture_wire(n: u32, format: u32) -> usize;
        pub fn ref_dc_search(before: *const [f32; 2], base: *const [i32; 2], measure: extern "C" fn(*mut f32) -> bool,
                             apply: extern "C" fn(i32, i32), out: *mut crate::dc::Dc);
        pub fn ref_fft(x: *mut i32, n: u32);
        pub fn ref_spec_power(samples: *const u32, nfft: u32, navg: u32, out: *mut i16, x: *mut i32, acc: *mut u64);
        pub fn ref_rf_near(a: u32, b: u32) -> bool;
    }
}

/// scout_video.h keeps its state in C globals; test threads take this before calling it.
pub static C_VIDEO: std::sync::Mutex<()> = std::sync::Mutex::new(());

/// xorshift64*: deterministic inputs, so a failure always reproduces from its seed.
pub struct Rng(pub u64);
impl Rng {
    pub fn next(&mut self) -> u64 {
        self.0 ^= self.0 >> 12;
        self.0 ^= self.0 << 25;
        self.0 ^= self.0 >> 27;
        self.0.wrapping_mul(0x2545_f491_4f6c_dd1d)
    }
    pub fn below(&mut self, n: u64) -> u64 { self.next() % n }
}
