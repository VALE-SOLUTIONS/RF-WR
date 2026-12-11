// SPDX-License-Identifier: GPL-3.0-or-later
// Remote ID bookkeeping, ported from scout_remote_id.h: SignalScout's sighting list (merge, signal
// trend, 30 s expiry) plus RF-WR's OSD presence (live, listen windows). Decoding stays in remote_id.rs;
// Wi-Fi/BLE radio control stays in C. quad/parity checks this against the frozen C.
use core::ffi::c_char;

pub const CAPACITY: usize = 4;
pub const EXPIRY_US: i64 = 30_000_000;
pub const BLUETOOTH: u8 = 3;   // Packet.transport: 1 beacon, 2 NAN, 3 Bluetooth

const POSITION: u8 = 1;
const ALTITUDE: u8 = 2;
const HEIGHT: u8 = 4;
const SPEED: u8 = 8;
const HEADING: u8 = 16;
const PILOT: u8 = 32;
const LOCATION_MSG: u8 = 64;
const SYSTEM_MSG: u8 = 128;

/// Same layout as scout_rid_report_t and remote_id.rs's Report, with the fields reachable here.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Report {
    pub lat: i32, pub lon: i32, pub pilot_lat: i32, pub pilot_lon: i32,
    pub altitude_m: i16, pub height_m: i16,
    pub speed_cms: u16, pub heading: u16,
    pub fields: u8,
    pub id: [u8; 21],
    pub takeoff: bool,
    pub status: u8,
    pub serial: bool,
}
const _: () = assert!(core::mem::size_of::<Report>() == 52);

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Packet {
    pub source: [u8; 6], pub transport: u8, pub channel: u8,
    pub rssi: i8,
    /// Set for a drone-name match, which is not Remote ID; the name is report.id.
    pub title: *const c_char,
    pub report: Report,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Entry {
    pub packet: Packet,
    pub seen: i64,
    pub trend_from: i64, pub trend_at: i64,
    pub fast: i32, pub slow: i32,   // signal strength averages, 1/256 dB
    pub trend_ble: bool,
    pub live: bool,                 // OSD presence; the 30 s history keeps its own age (RF-WR)
}

#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct State {
    pub matches: u32, pub ble_matches: u32, pub name_matches: u32,
    pub next_channel: u8, pub channel: u8,
    pub latest_wifi_channel: u8, pub latest_name_channel: u8,
    pub latest_wifi_rssi: i8, pub latest_ble_rssi: i8, pub latest_name_rssi: i8,
    pub ble_enabled: bool, pub ble_window: bool,
    pub channel_until: i64, pub window_until: i64, pub listen_since: i64,
    /// Remote ID reports, and separately radios whose name looks like a drone.
    pub aircraft: [Entry; CAPACITY], pub names: [Entry; CAPACITY],
}

impl Default for Report {
    fn default() -> Self {
        Report { lat: 0, lon: 0, pilot_lat: 0, pilot_lon: 0, altitude_m: 0, height_m: 0, speed_cms: 0, heading: 0,
                 fields: 0, id: [0; 21], takeoff: false, status: 0, serial: false }
    }
}
impl Default for Packet {
    fn default() -> Self { Packet { source: [0; 6], transport: 0, channel: 0, rssi: 0, title: core::ptr::null(), report: Report::default() } }
}
impl Default for Entry {
    fn default() -> Self { Entry { packet: Packet::default(), seen: 0, trend_from: 0, trend_at: 0, fast: 0, slow: 0, trend_ble: false, live: false } }
}

fn id(r: &Report) -> &[u8] { &r.id[..r.id.iter().position(|&c| c == 0).unwrap_or(r.id.len())] }

/// Bluetooth sends one message per packet: keep what an earlier one said until its kind repeats.
pub fn merge(report: &mut Report, old: &Report) {
    if report.id[0] == 0 {
        report.id = old.id;
        report.serial = old.serial;
    }
    if report.fields & LOCATION_MSG == 0 {
        report.status = old.status;
        report.lat = old.lat;
        report.lon = old.lon;
        report.altitude_m = old.altitude_m;
        report.height_m = old.height_m;
        report.speed_cms = old.speed_cms;
        report.heading = old.heading;
        report.fields |= old.fields & (POSITION | ALTITUDE | HEIGHT | SPEED | HEADING);
    }
    if report.fields & SYSTEM_MSG == 0 {
        report.pilot_lat = old.pilot_lat;
        report.pilot_lon = old.pilot_lon;
        report.takeoff = old.takeoff;
        report.fields |= old.fields & PILOT;
    }
}

/// Two running averages: approaching while the quick one is 3 dB above the slow one.
/// Wi-Fi and Bluetooth levels differ, so only one of them is followed at a time.
pub fn trend_add(e: &mut Entry, now: i64) {
    let ble = e.packet.transport == BLUETOOTH;
    let level = i32::from(e.packet.rssi) * 256;
    let gap = now.wrapping_sub(e.trend_at);
    if e.trend_at == 0 || gap > 15_000_000 || (ble != e.trend_ble && gap > 8_000_000) {
        e.fast = level;
        e.slow = level;
        e.trend_from = now;
        e.trend_at = now;
        e.trend_ble = ble;
    } else if ble == e.trend_ble {
        // One packet after a listening gap must not swing the average: count at most a second.
        let ms = if gap > 1_000_000 { 1000 } else { (gap / 1000) as i32 };
        e.fast += (level - e.fast) * ms / (3000 + ms);
        e.slow += (level - e.slow) * ms / (12000 + ms);
        e.trend_at = now;
    }
}

/// 1 closer, -1 further, 0 steady or not enough packets yet.
pub fn trend(e: &Entry, now: i64) -> i32 {
    if e.trend_at.wrapping_sub(e.trend_from) < 6_000_000 || now.wrapping_sub(e.trend_at) > 10_000_000 { return 0; }
    let change = e.fast - e.slow;
    if change >= 3 * 256 { 1 } else if change <= -3 * 256 { -1 } else { 0 }
}

pub fn fresh(e: &Entry, now: i64) -> bool { e.seen != 0 && now.wrapping_sub(e.seen) < EXPIRY_US }

pub fn same_radio(a: &Packet, b: &Packet) -> bool {
    (a.transport == BLUETOOTH) == (b.transport == BLUETOOTH) && a.source == b.source
}

/// Updates the matching entry (same radio, or same ID), or replaces the oldest one.
pub fn store(list: &mut [Entry; CAPACITY], mut packet: Packet, now: i64) {
    let mut slot = 0;
    let mut known = false;
    for i in 0..CAPACITY {
        let previous = list[i].packet;
        if fresh(&list[i], now) && (same_radio(&previous, &packet)
            || (previous.report.id[0] != 0 && id(&previous.report) == id(&packet.report))) {
            slot = i;
            known = true;
            merge(&mut packet.report, &previous.report);
            break;
        } else if list[i].seen < list[slot].seen {
            slot = i;
        }
    }
    if !known { list[slot] = Entry::default(); }
    let e = &mut list[slot];
    e.packet = packet;
    e.seen = now;
    e.live = true;
    trend_add(e, now);
}

pub fn recent(s: &State, now: i64) -> u32 { s.aircraft.iter().filter(|e| fresh(e, now)).count() as u32 }
pub fn names(s: &State, now: i64) -> u32 { s.names.iter().filter(|e| fresh(e, now)).count() as u32 }

/// RF-WR: clears OSD presence only after a complete listening opportunity for the report's
/// transport/channel. Time spent sweeping other bands, or an interrupted dwell, is not a missed report.
pub fn finish_window(s: &mut State, now: i64) {
    if s.listen_since == 0 { return; }
    let until = if s.ble_window { s.window_until } else { s.channel_until };
    if now < until { return; }
    let (ble, channel, since) = (s.ble_window, s.channel, s.listen_since);
    for e in s.aircraft.iter_mut().chain(s.names.iter_mut()) {
        let covered = if ble { e.packet.transport == BLUETOOTH }
                      else { e.packet.transport != BLUETOOTH && e.packet.channel == channel };
        if covered && e.seen < since { e.live = false; }
    }
    s.listen_since = 0;
}

/// OSD presence: live Remote ID aircraft plus live drone-name matches.
pub fn live(s: &State, now: i64) -> u32 {
    s.aircraft.iter().chain(s.names.iter()).filter(|e| e.live && fresh(e, now)).count() as u32
}

/// Files one received packet: a name match goes to `names` unless that radio already sends Remote ID.
pub fn record(s: &mut State, packet: Packet, now: i64) {
    if !packet.title.is_null() {
        if s.aircraft.iter().any(|e| fresh(e, now) && same_radio(&e.packet, &packet)) { return; }
        store(&mut s.names, packet, now);
        s.name_matches = s.name_matches.wrapping_add(1);
        s.latest_name_rssi = packet.rssi;
        s.latest_name_channel = packet.channel;
        return;
    }
    store(&mut s.aircraft, packet, now);
    s.matches = s.matches.wrapping_add(1);
    if packet.transport == BLUETOOTH {
        s.ble_matches = s.ble_matches.wrapping_add(1);
        s.latest_ble_rssi = packet.rssi;
    } else {
        s.latest_wifi_rssi = packet.rssi;
        s.latest_wifi_channel = packet.channel;
    }
}

// C ABI for scout_remote_id.h. Pointers are never null: C checks scout_rid before calling.
mod ffi {
    use super::*;
    #[no_mangle] pub unsafe extern "C" fn rust_rid_merge(report: *mut Report, old: *const Report) { merge(&mut *report, &*old) }
    #[no_mangle] pub unsafe extern "C" fn rust_rid_trend_add(e: *mut Entry, now: i64) { trend_add(&mut *e, now) }
    #[no_mangle] pub unsafe extern "C" fn rust_rid_trend(e: *const Entry, now: i64) -> i32 { trend(&*e, now) }
    #[no_mangle] pub unsafe extern "C" fn rust_rid_fresh(e: *const Entry, now: i64) -> bool { fresh(&*e, now) }
    #[no_mangle] pub unsafe extern "C" fn rust_rid_same_radio(a: *const Packet, b: *const Packet) -> bool { same_radio(&*a, &*b) }
    #[no_mangle] pub unsafe extern "C" fn rust_rid_store(list: *mut [Entry; CAPACITY], packet: *const Packet, now: i64) { store(&mut *list, *packet, now) }
    #[no_mangle] pub unsafe extern "C" fn rust_rid_recent(s: *const State, now: i64) -> u32 { recent(&*s, now) }
    #[no_mangle] pub unsafe extern "C" fn rust_rid_names(s: *const State, now: i64) -> u32 { names(&*s, now) }
    #[no_mangle] pub unsafe extern "C" fn rust_rid_finish_window(s: *mut State, now: i64) { finish_window(&mut *s, now) }
    #[no_mangle] pub unsafe extern "C" fn rust_rid_live(s: *const State, now: i64) -> u32 { live(&*s, now) }
    #[no_mangle] pub unsafe extern "C" fn rust_rid_record(s: *mut State, packet: *const Packet, now: i64) { record(&mut *s, *packet, now) }
}
