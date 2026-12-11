// SPDX-License-Identifier: GPL-3.0-only
//! The Rust port, compiled for the host straight from rust-scout's sources, plus the C reference.

#[path = "../../rust-scout/src/track.rs"]
pub mod track;

pub mod reference {
    use crate::track::Track;
    extern "C" {
        pub fn ref_rf_finish_sweep(track: *mut Track) -> bool;
        pub fn ref_rf_near(a: u32, b: u32) -> bool;
    }
}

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
