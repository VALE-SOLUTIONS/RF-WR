// SPDX-License-Identifier: GPL-3.0-or-later
// Rust port of scout_digital.h's sweep confirmation (SignalScout 1.25.0).
// Same layout as the C structs; quad/parity checks it against the C on every commit.

pub const RF_NONE: u8 = 0;
pub const RF_UNKNOWN: u8 = 1;

#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Hit { pub mhz: u16, pub width_khz: u16, pub contrast: u16, pub kind: u8 }

#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Track {
    pub best: Hit, pub shown: Hit,
    pub tracking_mhz: u16,
    pub seen: u8, pub family_checks: u8, pub family: u8, pub missed: u8,
}
const _: () = assert!(core::mem::size_of::<Hit>() == 8);
const _: () = assert!(core::mem::size_of::<Track>() == 22);

pub fn near(a: u32, b: u32) -> bool { a.abs_diff(b) <= 5 }

/// Ends one sweep: confirms `best` against what was tracked and returns whether `shown` changed.
pub fn finish_sweep(t: &mut Track) -> bool {
    let (hit, before) = (t.best, t.shown);
    t.best = Hit::default();
    if hit.kind == RF_NONE || !near(hit.mhz.into(), t.tracking_mhz.into()) {
        t.tracking_mhz = hit.mhz;
        t.seen = 0;
        t.family_checks = 0;
        t.family = RF_NONE;
    }
    if hit.kind != RF_NONE {
        if t.seen < 3 { t.seen += 1; }
        if hit.kind == RF_UNKNOWN {
            t.family_checks = t.family_checks.saturating_sub(1);
        } else {
            if t.family != hit.kind { t.family_checks = 0; }
            t.family = hit.kind;
            if t.family_checks < 3 { t.family_checks += 1; }
        }
    }
    if t.seen >= 2 {
        let same = before.kind != RF_NONE && near(hit.mhz.into(), before.mhz.into());
        let named = t.family_checks >= 3 || (same && before.kind == t.family && t.family_checks == 2);
        if !same { t.shown = hit; }
        t.shown.kind = if named { t.family } else { RF_UNKNOWN };
        t.missed = 0;
    } else if t.shown.kind != RF_NONE {
        t.missed = t.missed.wrapping_add(1);  // C: ++missed on a uint8_t
        if t.missed >= 2 { t.shown = Hit::default(); t.missed = 0; }
    }
    t.shown.kind != before.kind || t.shown.mhz != before.mhz
}
