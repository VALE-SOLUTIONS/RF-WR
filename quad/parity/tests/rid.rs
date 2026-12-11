// SPDX-License-Identifier: GPL-3.0-only
// Remote ID bookkeeping: frozen C (c/rid_reference.h) vs rust-scout/src/rid.rs, whole state compared.
use rfwr_parity::{reference as c, rid::{self, Entry, Packet, Report, State}, Rng};

const NAME: &[u8] = b"Drone name match\0";
const IDS: [&[u8]; 4] = [b"", b"1581F5FJD239C00", b"ABC", b"OTHER-ID"];

fn report(r: &mut Rng) -> Report {
    let mut id = [0u8; 21];
    let pick = IDS[r.below(4) as usize];
    id[..pick.len()].copy_from_slice(pick);
    Report {
        lat: r.next() as i32, lon: r.next() as i32, pilot_lat: r.next() as i32, pilot_lon: r.next() as i32,
        altitude_m: r.next() as i16, height_m: r.next() as i16, speed_cms: r.next() as u16, heading: r.next() as u16,
        fields: r.next() as u8, id, takeoff: r.below(2) == 0, status: r.below(5) as u8, serial: r.below(2) == 0,
    }
}

fn packet(r: &mut Rng) -> Packet {
    let radio = r.below(5) as u8;
    Packet {
        source: [radio, 0, 0, 0, 0, if r.below(8) == 0 { 1 } else { 0 }],
        transport: 1 + r.below(3) as u8,
        channel: [1, 6, 149, 44][r.below(4) as usize],
        rssi: -(30 + r.below(60) as i8),
        title: if r.below(3) == 0 { NAME.as_ptr().cast() } else { core::ptr::null() },
        report: report(r),
    }
}

fn zero_state() -> State { unsafe { core::mem::zeroed() } }

#[test]
fn layouts_match_c() {
    let mut sizes = [0u32; 3];
    unsafe { c::ref_rid_sizes(&mut sizes) };
    assert_eq!(sizes, [core::mem::size_of::<Packet>(), core::mem::size_of::<Entry>(), core::mem::size_of::<State>()].map(|s| s as u32));
}

#[test]
fn merge_matches_c() {
    let mut r = Rng(31);
    for _ in 0..200_000 {
        let (mut a, old) = (report(&mut r), report(&mut r));
        let mut b = a;
        rid::merge(&mut a, &old);
        unsafe { c::ref_rid_merge(&mut b, &old) };
        assert_eq!(a, b);
    }
}

#[test]
fn trend_matches_c() {
    for seed in 1..=2000 {
        let mut r = Rng(seed);
        let (mut a, mut b) = (Entry::default(), Entry::default());
        let mut now = 1 + r.below(1 << 30) as i64;
        for step in 0..100 {
            let p = packet(&mut r);
            a.packet = p;
            b.packet = p;
            now += [r.below(400_000), r.below(3_000_000), r.below(20_000_000), 0, 15_000_000, 8_000_000, 1_000_000][r.below(7) as usize] as i64;
            if r.below(30) == 0 { now -= r.below(500_000) as i64; }   // clocks can step back across tasks
            rid::trend_add(&mut a, now);
            unsafe { c::ref_rid_trend_add(&mut b, now) };
            assert_eq!(a, b, "seed {seed} step {step}");
            let later = now + [r.below(12_000_000), 10_000_000, 0][r.below(3) as usize] as i64;
            assert_eq!(rid::trend(&a, later), unsafe { c::ref_rid_trend(&b, later) }, "seed {seed} step {step}");
        }
    }
}

/// Packets, listening windows and clock jumps past the 30 s expiry; state, counts and trends compared each step.
#[test]
fn sightings_and_presence_match_c() {
    for seed in 1..=3000 {
        let mut r = Rng(seed);
        let (mut a, mut b) = (zero_state(), zero_state());
        let mut now = 1 + r.below(1 << 30) as i64;
        for step in 0..120 {
            // Exact gaps too: the 30 s expiry, a dwell's end, and a packet in the same microsecond a window opens.
            now += [r.below(300_000), r.below(2_500_000), r.below(40_000_000), 0, 30_000_000, 231_000, 477_000][r.below(7) as usize] as i64;
            match r.below(4) {
                0 | 1 => {
                    let p = packet(&mut r);
                    rid::record(&mut a, p, now);
                    unsafe { c::ref_rid_record(&mut b, &p, now) };
                }
                2 => {
                    // A listening window opens: a BLE window or a Wi-Fi dwell on one channel.
                    let (ble, ch) = (r.below(3) == 0, [1, 6, 149, 44][r.below(4) as usize]);
                    let until = now + [231_000, 477_000, 2_000_000][r.below(3) as usize];
                    for s in [&mut a, &mut b] {
                        s.ble_window = ble;
                        s.channel = ch;
                        s.listen_since = now;
                        if ble { s.window_until = until } else { s.channel_until = until }
                    }
                }
                _ => {
                    rid::finish_window(&mut a, now);
                    unsafe { c::ref_rid_finish_window(&mut b, now) };
                }
            }
            assert_eq!(a, b, "seed {seed} step {step}");
            unsafe {
                assert_eq!(rid::live(&a, now), c::ref_rid_live(&mut b, now), "seed {seed} step {step}");
                assert_eq!(rid::recent(&a, now), c::ref_rid_recent(&mut b, now));
                assert_eq!(rid::names(&a, now), c::ref_rid_names(&mut b, now));
                for i in 0..rid::CAPACITY { assert_eq!(rid::trend(&a.aircraft[i], now), c::ref_rid_trend(&b.aircraft[i], now)); }
            }
        }
    }
}

#[test]
fn store_matches_c_from_any_list() {
    let mut r = Rng(32);
    for i in 0..100_000 {
        let now = 40_000_000 + r.below(40_000_000) as i64;
        let mut a = [Entry::default(); rid::CAPACITY];
        for e in a.iter_mut() {
            e.packet = packet(&mut r);
            e.seen = if r.below(5) == 0 { 0 } else { now - r.below(45_000_000) as i64 };
            e.trend_at = if r.below(3) == 0 { 0 } else { e.seen };
            e.trend_from = e.trend_at - r.below(9_000_000) as i64;
            e.fast = r.below(30_000) as i32 - 25_000;
            e.slow = r.below(30_000) as i32 - 25_000;
            e.trend_ble = r.below(2) == 0;
            e.live = r.below(2) == 0;
        }
        let mut b = a;
        let p = packet(&mut r);
        rid::store(&mut a, p, now);
        unsafe { c::ref_rid_store(&mut b, &p, now) };
        assert_eq!(a, b, "case {i}");
    }
}
