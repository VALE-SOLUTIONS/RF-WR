// SPDX-License-Identifier: GPL-3.0-only
// RF-WR's quad layer: frozen C (c/quad_reference.h) vs rust-scout/src/quad.rs on the same seeded inputs.
use rfwr_parity::{quad::{self, Blink, Line, Msp, Own, View, Zero}, reference as c, Rng};

fn own(r: &mut Rng) -> Own {
    let mhz = if r.below(5) == 0 { 0 } else { 4800 + r.below(1700) as u32 };
    quad::own_link(mhz, r.below(2) == 0, r.below(4) as u32 * r.below(70) as u32, r.below(3) as u32 * r.below(70) as u32)
}
fn mhz(r: &mut Rng) -> u32 { 5600 + r.below(400) as u32 }
fn strength(r: &mut Rng) -> i32 { if r.below(6) == 0 { i32::MIN } else { r.below(12_000) as i32 - 1000 } }

const NAME: &[u8] = b"R5\0";
fn view(r: &mut Rng) -> View {
    View {
        own: own(r),
        analog_name: if r.below(2) == 0 { core::ptr::null() } else { NAME.as_ptr() },
        analog_mhz: mhz(r), analog_strength: strength(r),
        digital_kind: r.below(6) as u32 * (r.below(2) as u32), digital_mhz: mhz(r), digital_width_khz: r.below(40_000) as u32,
        digital_contrast: if r.below(10) == 0 { u32::MAX - r.below(5) as u32 } else { r.below(12_000) as u32 },
        elrs: r.below(3) == 0, dji: r.below(3) == 0,
        rid: if r.below(2) == 0 { 0 } else { r.below(30) as u32 },
        zeroing: r.below(5) == 0, zero_left: r.below(20) as u32,
    }
}

#[test]
fn layouts_match_c() {
    unsafe {
        assert_eq!(c::ref_sizeof_zero() as usize, core::mem::size_of::<Zero>());
        assert_eq!(c::ref_sizeof_view() as usize, core::mem::size_of::<View>());
    }
}

#[test]
fn own_link_skips_and_overlap_match_c() {
    let mut r = Rng(11);
    for _ in 0..300_000 {
        let (m, d, w, s) = (r.below(7000) as u32, r.below(2) == 0, r.below(300) as u32, r.below(300) as u32);
        assert_eq!(quad::own_link(m, d, w, s), unsafe { c::ref_quad_own_link(m, d, w, s) });
        let o = own(&mut r);
        let (f, width) = (if r.below(20) == 0 { 0 } else { 4700 + r.below(1900) as u32 }, r.below(80) as u32);
        unsafe {
            assert_eq!(quad::overlaps(o, f, width), c::ref_quad_overlaps(o, f, width), "{o:?} {f} {width}");
            assert_eq!(quad::skip_analog_link(o, f), c::ref_quad_skip_analog_link(o, f), "{o:?} {f}");
            assert_eq!(quad::skip_digital_link(o, f), c::ref_quad_skip_digital_link(o, f), "{o:?} {f}");
        }
    }
}

#[test]
fn db_and_channel_match_c() {
    let mut r = Rng(12);
    for x in [i32::MIN, i32::MIN + 1, -1, 0, 99, 100, 101, 9899, 9900, 9901, i32::MAX] {
        assert_eq!(quad::db(x), unsafe { c::ref_quad_db(x) }, "{x}");
    }
    for _ in 0..100_000 { let x = r.next() as i32; assert_eq!(quad::db(x), unsafe { c::ref_quad_db(x) }); }
    for f in 0..7000 {
        let (mut name, mut shown) = ([0u8; 3], 0u32);
        unsafe { c::ref_quad_channel(f, &mut name, &mut shown) };
        let (n, len, s) = quad::channel(f);
        assert_eq!((&n[..len], s), (&name[..len], shown), "{f}");
        assert_eq!(name[len], 0);
    }
}

#[test]
fn osd_lines_match_c() {
    let mut r = Rng(13);
    for i in 0..300_000 {
        let v = view(&mut r);
        let off = r.below(2) == 0;
        let mut want = [[0xAAu8; 17]; 4];
        unsafe { c::ref_quad_lines(&v, off, &mut want) };
        let got = quad::lines(&v, off);
        for l in 0..4 {
            assert_eq!(Line::text(&got[l]), Line::text(&want[l]), "case {i} line {l} {v:?} off={off}");
            assert!(Line::text(&got[l]).len() <= 16);
        }
    }
}

#[test]
fn blink_matches_c() {
    for seed in 1..=500 {
        let mut r = Rng(seed);
        let (mut a, mut b) = (Blink::default(), Blink::default());
        let mut now = r.below(1 << 40) as i64;
        let mut v = view(&mut r);
        for _ in 0..400 {
            if r.below(8) == 0 { v = view(&mut r); }
            if r.below(10) == 0 { v.rid = 0; v.analog_mhz = 0; v.digital_mhz = 0; v.digital_kind = 0; v.elrs = false; v.dji = false; }
            now += r.below(400_000) as i64;
            assert_eq!(quad::blink_off(&mut a, &v, now), unsafe { c::ref_quad_blink_off(&mut b, &v, now) }, "seed {seed}");
            assert_eq!(a, b);
        }
    }
}

#[test]
fn zeroing_matches_c() {
    for seed in 1..=2000 {
        let mut r = Rng(seed);
        let (mut a, mut b) = (Zero::default(), Zero::default());
        let t = r.below(1 << 40) as i64;
        quad::zero_start(&mut a, t);
        unsafe { c::ref_quad_zero_start(&mut b, t) };
        for step in 0..80 {
            let (f, mut s) = (mhz(&mut r), strength(&mut r));
            // Half the probes sit right at a learned spot's +15 dB edge.
            if a.spots > 0 && r.below(2) == 0 {
                let spot = a.spot[r.below(a.spots.into()) as usize];
                if spot.strength != i32::MIN { s = spot.strength + 1499 + r.below(3) as i32; }
            }
            if r.below(2) == 0 {
                quad::zero_learn(&mut a, f, s);
                unsafe { c::ref_quad_zero_learn(&mut b, f, s) };
            }
            assert_eq!(a, b, "seed {seed} step {step}");
            assert_eq!(quad::zero_masks(&a, f, s), unsafe { c::ref_quad_zero_masks(&b, f, s) }, "seed {seed} step {step} {f} {s}");
        }
    }
}

#[test]
fn msp_frames_match_c() {
    let mut r = Rng(14);
    for _ in 0..50_000 {
        let n = r.below(40) as usize;
        let bytes: Vec<u8> = (0..n).map(|_| r.next() as u8).collect();
        assert_eq!(quad::crc8(0, &bytes), unsafe { c::ref_quad_crc8(0, bytes.as_ptr(), n) });
        let text: Vec<u8> = (0..r.below(17)).map(|_| b' ' + r.below(90) as u8).collect();
        let slot = r.below(4) as u8;
        let mut ctext = text.clone();
        ctext.push(0);
        let (mut a, mut b) = ([0u8; 41], [0u8; 41]);
        let la = quad::text_frame(slot, &text, &mut a);
        let lb = unsafe { c::ref_quad_text_frame(slot.into(), ctext.as_ptr(), &mut b) };
        assert_eq!(&a[..la], &b[..lb]);
    }
}

/// Byte streams of VTX_CONFIG replies, other replies, corrupt CRCs and noise, cut at random points.
#[test]
fn msp_parser_matches_c() {
    for seed in 1..=3000 {
        let mut r = Rng(seed);
        let mut stream = Vec::new();
        for _ in 0..r.below(12) {
            match r.below(4) {
                0 => stream.extend((0..r.below(8)).map(|_| [b'$', b'M', b'>', r.next() as u8][r.below(4) as usize])),
                _ => {
                    let size = [7u8, 7, 15, 0, 3, 60][r.below(6) as usize];
                    let cmd = if r.below(4) == 0 { r.next() as u8 } else { 88 };
                    let payload: Vec<u8> = (0..size).map(|_| r.next() as u8).collect();
                    let mut f = vec![b'$', b'M', b'>', size, cmd];
                    f.extend(&payload);
                    let crc = f[3..].iter().fold(0, |c, &x| c ^ x);
                    f.push(if r.below(8) == 0 { crc ^ 1 } else { crc });
                    stream.extend(f);
                }
            }
        }
        let (mut m, mut frame, mut have) = (Msp::default(), [0u8; 64], 0u32);
        let mut at = 0;
        while at < stream.len() {
            let take = (1 + r.below(20) as usize).min(stream.len() - at);
            let chunk = &stream[at..at + take];
            at += take;
            let (mut oa, mut ob) = (Own::default(), Own::default());
            let ga = chunk.iter().fold(false, |g, &x| match m.feed(x) { Some(o) => { oa = o; true } None => g });
            let gb = unsafe { c::ref_quad_msp_bytes(&mut frame, &mut have, chunk.as_ptr(), take as i32, &mut ob) };
            assert_eq!((ga, oa), (gb, ob), "seed {seed}");
            assert_eq!((m.frame, m.have), (frame, have), "seed {seed}");
        }
    }
}

/// "RWR OWN" arguments. Numbers stay at 9 digits or fewer: past u32, glibc (this host) and newlib
/// (the device) disagree with each other, and the Rust follows newlib.
#[test]
fn own_command_parser_matches_c() {
    let mut r = Rng(15);
    for i in 0..300_000 {
        let mut s = Vec::new();
        for _ in 0..r.below(6) {
            match r.below(5) {
                0 => s.extend(std::iter::repeat(b' ').take(r.below(3) as usize)),
                1 => s.push([b'\t', b'x', b'A', b'D', b'-', b'+', b'a'][r.below(7) as usize]),
                2 => s.push([b'A', b'D'][r.below(2) as usize]),
                _ => {
                    if r.below(6) == 0 { s.push([b'-', b'+'][r.below(2) as usize]); }
                    let v = [r.below(7000), 4900 + r.below(1501), r.below(80), r.below(1_000_000_000),
                             [4899, 4900, 6400, 6401, 9, 10, 60, 61][r.below(8) as usize]][r.below(5) as usize];
                    s.extend(v.to_string().bytes());
                }
            }
        }
        let mut cs = s.clone();
        cs.push(0);
        let mut ob = Own::default();
        let want = unsafe { c::ref_quad_parse_own(cs.as_ptr(), &mut ob) }.then_some(ob);
        assert_eq!(quad::parse_own(&s), want, "case {i} {:?}", String::from_utf8_lossy(&s));
    }
}

/// quad_step()'s view over seeded frame sequences: own-channel changes restart zeroing, locks age out,
/// learned spots mask, control links seen while zeroing stay hidden. Step, zero state and view compared.
#[test]
fn frame_views_match_c() {
    use rfwr_parity::{quad::{Seen, Step}, track::Hit};
    assert_eq!(unsafe { c::ref_sizeof_seen() } as usize, core::mem::size_of::<Seen>());
    for seed in 1..=3000 {
        let mut r = Rng(seed);
        let (mut sa, mut sb, mut za, mut zb) = (Step::default(), Step::default(), Zero::default(), Zero::default());
        let mut now = 1 + r.below(1 << 30) as i64;
        let mut o = own(&mut r);
        let mut seen = Seen { analog_at: 0, analog_age_us: 16_000_000, analog_name: NAME.as_ptr(), analog_mhz: 0,
                              analog_strength: 0, digital: Hit::default(), elrs_hops: 0, dji_matches: 0,
                              elrs_at: 0, dji_at: 0, rid_live: 0 };
        for step in 0..150 {
            now += [250_000, r.below(3_000_000) as i64, 10_000_000, 16_000_000, 8_000_000, 0][r.below(6) as usize];
            if r.below(25) == 0 { o = own(&mut r); }
            if r.below(3) == 0 {
                seen.analog_at = if r.below(4) == 0 { 0 } else { now - [0, r.below(20_000_000) as i64, 16_000_000][r.below(3) as usize] };
                seen.analog_mhz = mhz(&mut r);
                seen.analog_strength = strength(&mut r);
            }
            if r.below(3) == 0 {
                seen.digital = Hit { mhz: if r.below(5) == 0 { 0 } else { mhz(&mut r) as u16 }, width_khz: r.below(30_000) as u16,
                                     contrast: r.below(9000) as u16, kind: r.below(5) as u8 };
            }
            if r.below(4) == 0 {
                seen.elrs_hops = r.below(4) as u32;
                seen.dji_matches = r.below(4) as u32;
                seen.elrs_at = now - [0, 8_000_000, r.below(10_000_000) as i64][r.below(3) as usize];
                seen.dji_at = now - [0, 8_000_000, r.below(10_000_000) as i64][r.below(3) as usize];
            }
            seen.rid_live = r.below(3) as u32;
            let va = quad::view(&mut sa, &mut za, o, &seen, now);
            let mut vb = view(&mut r);
            unsafe { c::ref_quad_view(&mut sb, &mut zb, o, &seen, now, &mut vb) };
            assert_eq!((sa, za), (sb, zb), "seed {seed} step {step}");
            assert_eq!(format!("{va:?}"), format!("{vb:?}"), "seed {seed} step {step}");
        }
    }
}
