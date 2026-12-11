// SPDX-License-Identifier: GPL-3.0-or-later
// Port of dc_cal.h's DC DAC search (ESP-SDR algorithm, ESPsoup C5 port): measure the 2x2 response of the two
// DC DACs, then Newton steps with step halving, latching the best measured codes. The PBUS takeover and the
// DC measurement (a capture) stay in C and are called back through `measure` and `apply`.

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Dc { pub after: [f32; 2], pub jac: [f32; 4], pub best: [i32; 2], pub steps: u32 }

fn cost(m: [f32; 2]) -> f32 { m[0] * m[0] + m[1] * m[1] }
fn clamp(v: i32) -> i32 { v.clamp(0, 511) }

/// C's roundf (half away from zero) for the small step values here, without libm.
pub fn round(x: f32) -> i32 {
    let t = x as i32;
    let f = x - t as f32;
    if f >= 0.5 { t + 1 } else if f <= -0.5 { t - 1 } else { t }
}

/// Runs the search from the codes in `base` and the DC measured there (`before`, cost already >= 0.25).
/// `best` stays -1 when the response measurement fails or is unusable; the DACs are then put back at `base`.
pub fn solve(before: [f32; 2], base: [i32; 2], measure: &mut dyn FnMut(&mut [f32; 2]) -> bool, apply: &mut dyn FnMut(i32, i32)) -> Dc {
    let mut r = Dc { after: before, jac: [0.0; 4], best: [-1, -1], steps: 0 };
    let mut best = base;
    let mut best_cost = cost(before);
    let di = if base[0] > 495 { -16 } else { 16 };
    let dq = if base[1] > 495 { -16 } else { 16 };
    let (mut mi, mut mq, mut obs) = ([0f32; 2], [0f32; 2], [0f32; 2]);
    apply(base[0] + di, base[1]);
    if !measure(&mut mi) { apply(base[0], base[1]); return r; }
    apply(base[0], base[1] + dq);
    if !measure(&mut mq) { apply(base[0], base[1]); return r; }
    let a = (mi[0] - before[0]) / di as f32;
    let b = (mq[0] - before[0]) / dq as f32;
    let c = (mi[1] - before[1]) / di as f32;
    let d = (mq[1] - before[1]) / dq as f32;
    r.jac = [a, b, c, d];
    let det = a * d - b * c;
    if det.abs() < 0.002 || a.abs() > 4.0 || b.abs() > 4.0 || c.abs() > 4.0 || d.abs() > 4.0 { apply(base[0], base[1]); return r; }
    let mut step = 0;
    while step < 5 && best_cost > 0.25 {
        let delta = [(-d * r.after[0] + b * r.after[1]) / det, (c * r.after[0] - a * r.after[1]) / det];
        let mut improved = false;
        for trial in 0..3 {
            let mut next = [0i32; 2];
            for axis in 0..2 {
                let change = delta[axis].min(32.0).max(-32.0) / (1u32 << trial) as f32;
                next[axis] = clamp(best[axis] + round(change)).clamp(base[axis] - 96, base[axis] + 96);
            }
            if next == best { break; }
            apply(next[0], next[1]);
            r.steps += 1;
            if measure(&mut obs) && cost(obs) < best_cost {
                best_cost = cost(obs);
                best = next;
                r.after = obs;
                improved = true;
                break;
            }
        }
        if !improved { break; }
        step += 1;
    }
    apply(best[0], best[1]); // the last trial may be worse: latch the best measured codes
    r.best = best;
    r
}

// C ABI for dc_cal.h. The callbacks are dc_measure and dc_apply.
mod ffi {
    use super::*;
    #[no_mangle] pub unsafe extern "C" fn rust_dc_solve(before: *const [f32; 2], base: *const [i32; 2],
                                                        measure: extern "C" fn(*mut f32) -> bool,
                                                        apply: extern "C" fn(i32, i32), out: *mut Dc) {
        *out = solve(*before, *base, &mut |m| measure(m.as_mut_ptr()), &mut |i, q| apply(i, q));
    }
}
