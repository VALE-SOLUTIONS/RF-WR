// SPDX-License-Identifier: GPL-3.0-or-later
// Port of c5_engine.h's capture bookkeeping (ESPsoup): marking the dump area before a capture, checking and
// re-ordering it afterwards (sentinels, overrun canaries, the two-half flip lag), and packing words for the
// wire. Arming and stopping the RF dump (register writes, interrupt mask around the half flip) stay in C.

pub const HALF_WORDS: usize = 16384;
pub const FLIP_MARGIN: usize = 64;
pub const SENTINEL: u32 = 0xa5a0_055a;
const CANARY: u32 = 0x5a5a_a5a5;

/// Outcome codes for C: 0 ok, then the three error replies.
pub const OK: u32 = 0;
pub const TIMEOUT: u32 = 1;
pub const OVERRUN: u32 = 2;
pub const FLIP: u32 = 3;

// The dump area is written by hardware between prepare and finish: volatile, as the C used.
unsafe fn rd(w: *const u32, j: usize) -> u32 { w.add(j).read_volatile() }
unsafe fn wr(w: *mut u32, j: usize, v: u32) { w.add(j).write_volatile(v) }

/// Whether `n` samples need both halves (and the flip).
pub fn big(n: usize) -> bool { n > HALF_WORDS - 4 }

/// Marks the area the dump will overwrite. `w` covers 2*HALF_WORDS words when `big(n)`, else n + 4.
pub unsafe fn prepare(w: *mut u32, n: usize) {
    if big(n) {
        for j in 0..2 * HALF_WORDS { wr(w, j, SENTINEL); }
    } else {
        for j in 0..n { wr(w, j, SENTINEL); }
        for j in 0..4 { wr(w, n + j, CANARY ^ j as u32); }
    }
}

/// Checks a finished capture (`done`: the dump reported completion) and, for two halves, drops the flip lag
/// so w[0..n] is contiguous. Returns the outcome and the lag.
pub unsafe fn finish(w: *mut u32, n: usize, done: bool) -> (u32, u32) {
    if !done { return (TIMEOUT, 0); }
    if !big(n) {
        if (0..n).any(|j| rd(w, j) == SENTINEL) { return (TIMEOUT, 0); }
        if (0..4).any(|j| rd(w, n + j) != CANARY ^ j as u32) { return (OVERRUN, 0); }
        return (OK, 0);
    }
    let mut lag = 0;
    while lag < FLIP_MARGIN + 1 && rd(w, HALF_WORDS + lag) == SENTINEL { lag += 1; }
    if lag > FLIP_MARGIN { return (FLIP, lag as u32); }
    // The lower half's first `lag` words were overwritten late; keep them after the rest of the lower half.
    let mut tmp = [0u32; FLIP_MARGIN];
    for (j, t) in tmp[..lag].iter_mut().enumerate() { *t = rd(w, j); }
    core::ptr::copy(w.add(lag), w, HALF_WORDS - lag);
    for (j, &t) in tmp[..lag].iter().enumerate() { wr(w, HALF_WORDS - lag + j, t); }
    // n can be 16381..16383 (two halves, nothing past the first): the C computed n - 16384 unsigned and
    // memmoved ~16 GiB there. Nothing to move in that case.
    core::ptr::copy(w.add(HALF_WORDS + lag), w.add(HALF_WORDS), n.saturating_sub(HALF_WORDS));
    if (0..n).any(|j| rd(w, j) == SENTINEL) { return (TIMEOUT, lag as u32); }
    (OK, lag as u32)
}

/// Bytes on the wire for n samples: 8-bit I/Q pairs (16), packed 20-bit words (20) or raw 32-bit words.
pub fn wire(n: usize, format: u32) -> usize {
    match format { 16 => n * 2, 20 => (n * 20 + 7) / 8, _ => n * 4 }
}

/// Packs b[0..n] in place for the wire (16: top 8 bits of I and Q; 20: two 20-bit words per 5 bytes).
pub unsafe fn pack(b: *mut u32, n: usize, format: u32) {
    let p = b as *mut u8;
    if format == 16 {
        for j in 0..n {
            let x = b.add(j).read();
            p.add(2 * j).write((x >> 2) as u8);
            p.add(2 * j + 1).write((x >> 12) as u8);
        }
    } else if format == 20 {
        let mut j = 0;
        while j < n {
            let o = p.add(j / 2 * 5);
            let a = b.add(j).read() & 0xfffff;
            let c = if j + 1 < n { b.add(j + 1).read() & 0xfffff } else { 0 };
            o.write(a as u8);
            o.add(1).write((a >> 8) as u8);
            o.add(2).write(((a >> 16) | (c << 4)) as u8);
            if j + 1 < n { o.add(3).write((c >> 4) as u8); o.add(4).write((c >> 12) as u8); }
            j += 2;
        }
    }
}

// C ABI for c5_engine.h. `w`/`b` is the dump area (DUMP_BUF).
mod ffi {
    use super::*;
    #[no_mangle] pub unsafe extern "C" fn rust_capture_prepare(w: *mut u32, n: u32) { prepare(w, n as usize) }
    #[no_mangle] pub unsafe extern "C" fn rust_capture_finish(w: *mut u32, n: u32, done: bool, lag: *mut u32) -> u32 {
        let (r, l) = finish(w, n as usize, done);
        *lag = l;
        r
    }
    #[no_mangle] pub extern "C" fn rust_capture_wire(n: u32, format: u32) -> usize { wire(n as usize, format) }
    #[no_mangle] pub unsafe extern "C" fn rust_capture_pack(b: *mut u32, n: u32, format: u32) { pack(b, n as usize, format) }
}
