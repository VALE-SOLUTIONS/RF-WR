// SPDX-License-Identifier: GPL-3.0-only
// scout_video_quality (C, scout_video.h unmodified) vs video::quality (Rust): result and all decoder scratch.
use rfwr_parity::{reference as c, C_VIDEO, video::{self, Pulse, LN, MAXP, SNAP, U2N}, Rng};
use std::f64::consts::PI;

#[derive(Clone, Copy, Debug)]
struct Signal { pal: bool, polarity: f64, start_us: f64, bad_line_sync: bool, weak_field_sync: bool,
                blank: bool, noise: u32, burst: bool, amplitude: f64,
                line_us: f64, burst_level: f64, burst_len: usize }

/// Composite PAL/NTSC as an FM receiver's IQ10 words: tests/scout/test_video.c's generator, plus
/// noise and impulse bursts so lines get rejected too.
fn capture(sig: Signal, r: &mut Rng) -> Vec<u32> {
    let t_line = if sig.line_us > 0.0 { sig.line_us } else if sig.pal { 64.0 } else { 0.99875 * 1_000_000.0 / 15734.264 };
    let field = if sig.pal { 312.5 } else { 262.5 } * t_line;
    let part = if sig.pal { 2.5 } else { 3.0 } * t_line;
    let burst_at = r.below(SNAP as u64) as usize;
    let mut phase = 0.0;
    (0..SNAP).map(|j| {
        let t = (sig.start_us + j as f64 / video::RATE as f64) % field;
        let (line, half) = (t % t_line, t % (t_line / 2.0));
        let mut level = if t < part || (t >= 2.0 * part && t < 3.0 * part) { if half < 2.35 { -1.0 } else { 0.0 } }
            else if t < 2.0 * part { if half < t_line / 2.0 - 4.7 { -1.0 } else { 0.0 } }
            else if line < 4.7 { if sig.bad_line_sync { -3.5 } else { -1.0 } }
            else if line < 10.0 { 0.0 } else if t < field / 2.0 { 0.15 } else { 0.75 };
        if sig.weak_field_sync && t < 3.0 * part { level = 0.0; }
        if sig.blank { level = 0.0; }
        if sig.burst && j.abs_diff(burst_at) < sig.burst_len { level += if r.below(2) == 0 { sig.burst_level } else { -sig.burst_level }; }
        phase += 2.0 * PI * (0.2 + sig.polarity * level) / video::RATE as f64;
        let n = |r: &mut Rng| if sig.noise == 0 { 0.0 } else { r.below(2 * sig.noise as u64) as f64 - sig.noise as f64 };
        let i = (sig.amplitude * phase.cos() + n(r)) as i32;
        let q = (sig.amplitude * phase.sin() + n(r)) as i32;
        (i as u32 & 1023) | ((q as u32 & 1023) << 10)
    }).collect()
}

fn compare(samples: &[u32], polarity: i32, what: &str) -> u32 {
    let (mut u2, mut lv, mut p, mut np) = (vec![0; U2N], vec![0; LN], vec![Pulse::default(); MAXP], 0);
    let (mut cu2, mut clv, mut cp, mut cnp) = (vec![0; U2N], vec![0; LN], vec![Pulse::default(); MAXP], 0);
    let _c = C_VIDEO.lock().unwrap_or_else(|e| e.into_inner());
    // The C keeps scratch between calls; start both from the C's leftovers so untouched slots agree.
    let want = unsafe { c::ref_video_quality(samples.as_ptr(), polarity, cu2.as_mut_ptr(), clv.as_mut_ptr(), cp.as_mut_ptr(), &mut cnp) };
    p.copy_from_slice(&cp);
    let _ = unsafe { c::ref_video_quality(samples.as_ptr(), polarity, cu2.as_mut_ptr(), clv.as_mut_ptr(), cp.as_mut_ptr(), &mut cnp) };
    let got = video::quality(samples, polarity, &mut u2, &mut lv, &mut p, &mut np);
    assert_eq!(got, want, "{what}: clean lines");
    assert_eq!(np, cnp, "{what}: pulse count");
    assert!(u2[..U2N - 1] == cu2[..U2N - 1], "{what}: unwrapped phase");
    assert!(lv == clv, "{what}: levels");
    assert_eq!(p, cp, "{what}: pulses");
    got
}

#[test]
fn iq_phase_matches_the_c_table_everywhere() {
    // Every I/Q pair goes through iq_phase; check it alone first over all 2^20 words via single-sample captures.
    let mut words = vec![0u32; SNAP];
    let mut seen = 0;
    for chunk in (0..1u32 << 20).collect::<Vec<_>>().chunks(SNAP) {
        words[..chunk.len()].copy_from_slice(chunk);
        compare(&words, 1, "all IQ words");
        seen += chunk.len();
    }
    assert_eq!(seen, 1 << 20);
}

#[test]
fn synthetic_video_matches_c() {
    let mut r = Rng(21);
    let mut found = 0;
    for i in 0..1500 {
        let sig = Signal {
            pal: r.below(2) == 0, polarity: if r.below(2) == 0 { 1.0 } else { -1.0 },
            start_us: r.below(40_000) as f64 + r.below(1000) as f64 / 1000.0,
            bad_line_sync: r.below(6) == 0, weak_field_sync: r.below(6) == 0, blank: r.below(12) == 0,
            noise: [0, 0, 5, 30, 120][r.below(5) as usize], burst: r.below(4) == 0,
            amplitude: [400.0, 400.0, 150.0, 500.0][r.below(4) as usize],
            // Line periods across the PAL/NTSC decision (1275.5 samples = 63.775 us), and bursts mild
            // enough to leave a line just inside the impulse and bad-window limits.
            line_us: if r.below(3) == 0 { 63.70 + r.below(150) as f64 / 1000.0 } else { 0.0 },
            burst_level: [0.3, 0.5, 0.8, 1.5, 4.0][r.below(5) as usize],
            burst_len: [12, 30, 60, 150, 400][r.below(5) as usize],
        };
        let s = capture(sig, &mut r);
        for pol in [1, -1] { found += compare(&s, pol, &format!("case {i} pol {pol} {sig:?}")); }
    }
    assert!(found > 1000, "the generator should produce many clean lines, got {found}");
}

#[test]
fn random_iq_matches_c() {
    let mut r = Rng(22);
    for i in 0..200 {
        let s: Vec<u32> = (0..SNAP).map(|_| r.next() as u32 & 0xFFFFF).collect();
        compare(&s, if i % 2 == 0 { 1 } else { -1 }, &format!("noise {i}"));
    }
    compare(&vec![0; SNAP], 1, "silence");
}

#[test]
fn clean_ntsc_scores_lines_with_the_right_polarity_only() {
    let mut r = Rng(23);
    let sig = Signal { pal: false, polarity: 1.0, start_us: 15_000.0, bad_line_sync: false, weak_field_sync: false,
                       blank: false, noise: 0, burst: false, amplitude: 400.0,
                       line_us: 0.0, burst_level: 0.0, burst_len: 0 };
    let s = capture(sig, &mut r);
    let right = compare(&s, 1, "right polarity");
    let wrong = compare(&s, -1, "wrong polarity");
    assert!(right >= 8 && wrong < right, "right {right} wrong {wrong}");
}

/// The line verdict alone, on phase walks whose steps sit around its limits: porch +- depth bands,
/// 7-9 impulses, 4-6 bad 1 us windows, odd and even depths.
#[test]
fn line_verdict_matches_c_at_its_limits() {
    let _c = C_VIDEO.lock().unwrap_or_else(|e| e.into_inner());
    let mut r = Rng(24);
    let mut u2 = vec![0i32; U2N];
    let (mut counted, mut rejected) = (0, 0);
    for i in 0..20_000 {
        let pal = r.below(2) == 0;
        let pol = if r.below(2) == 0 { 1 } else { -1 };
        let porch = r.below(400) as i32 - 200;
        let depth = 1 + r.below(300) as i32;
        let edge = r.below(SNAP as u64 - 1000) as i32;
        // A level step of v per 2 samples reads as pol * v * 10; aim most steps inside the band, a few outside.
        let inside = |r: &mut Rng| (porch + r.below(depth as u64 * 2 + 1) as i32 - depth / 2) / 10 * pol;
        let edge_of_band = |r: &mut Rng| {
            let b = [porch - 3 * depth / 2, porch + 3 * depth, porch - depth / 2][r.below(3) as usize];
            (b + r.below(21) as i32 - 10) / 10 * pol
        };
        let outliers = r.below(30);
        let mut u = 0;
        for k in 0..U2N {
            u2[k] = u;
            u += if r.below(1000) < outliers * 2 { edge_of_band(&mut r) } else { inside(&mut r) };
        }
        let want = unsafe { c::ref_active_video_quality(u2.as_ptr(), pol, edge, porch, depth, pal) } != 0;
        let got = video::line_counts(&mut u2, pol, edge, porch, depth, pal);
        assert_eq!(got, want, "case {i}: pol {pol} edge {edge} porch {porch} depth {depth} pal {pal}");
        if got { counted += 1 } else { rejected += 1 }
    }
    assert!(counted > 2000 && rejected > 2000, "both verdicts exercised: {counted} counted, {rejected} rejected");
}
