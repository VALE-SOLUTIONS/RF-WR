// SPDX-License-Identifier: GPL-3.0-or-later
// Wire layouts referenced against github.com/opendroneid/opendroneid-core-c.
const MESSAGE_SIZE: usize = 25;
const ID_SIZE: usize = 20;

// Mirrors SCOUT_RID_* and scout_rid_report_t in scout_remote_id.h.
const POSITION: u8 = 1;
const ALTITUDE: u8 = 2;
const HEIGHT: u8 = 4;
const SPEED: u8 = 8;
const HEADING: u8 = 16;
const PILOT: u8 = 32;
const LOCATION_MSG: u8 = 64;
const SYSTEM_MSG: u8 = 128;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Report {
    /// Degrees times 10^7.
    lat: i32, lon: i32, pilot_lat: i32, pilot_lon: i32,
    altitude_m: i16, height_m: i16,
    speed_cms: u16, heading: u16,
    fields: u8,
    id: [u8; ID_SIZE + 1],
    /// The pilot position is the takeoff point, not a live fix.
    takeoff: bool,
    /// Operational status: 1 ground, 2 airborne, 3 emergency, 4 Remote ID failure.
    status: u8,
    /// The ID is a CTA-2063 serial, so its prefix names the maker.
    serial: bool,
}
const _: () = assert!(core::mem::size_of::<Report>() == 52);

fn coordinates(bytes: &[u8]) -> Option<(i32, i32)> {
    let lat = i32::from_le_bytes([bytes[0], bytes[1], bytes[2], bytes[3]]);
    let lon = i32::from_le_bytes([bytes[4], bytes[5], bytes[6], bytes[7]]);
    // 0, 0 is the format's "unknown".
    ((lat, lon) != (0, 0) && (-900_000_000..=900_000_000).contains(&lat) &&
        (-1_800_000_000..=1_800_000_000).contains(&lon)).then_some((lat, lon))
}

/// Half metres above -1000 m; -1000 m itself means unknown.
fn metres(bytes: &[u8]) -> Option<i16> {
    let raw = i32::from(u16::from_le_bytes([bytes[0], bytes[1]]));
    (raw != 0).then_some((raw / 2 - 1000) as i16)
}

fn location(bytes: &[u8], out: &mut Report) {
    out.fields |= LOCATION_MSG;
    out.status = bytes[1] >> 4;
    if let Some((lat, lon)) = coordinates(&bytes[5..13]) {
        (out.lat, out.lon) = (lat, lon);
        out.fields |= POSITION;
    }
    // Satellite altitude, or the barometer's when that is unknown.
    if let Some(altitude) = metres(&bytes[15..17]).or_else(|| metres(&bytes[13..15])) {
        out.altitude_m = altitude;
        out.fields |= ALTITUDE;
    }
    if let Some(height) = metres(&bytes[17..19]) {
        out.height_m = height;
        out.fields |= HEIGHT;
    }
    let fast = bytes[1] & 1 != 0;
    if !(fast && bytes[3] == 255) {
        let speed = u16::from(bytes[3]);
        out.speed_cms = if fast { speed * 75 + 6375 } else { speed * 25 };
        out.fields |= SPEED;
    }
    let heading = u16::from(bytes[2]) + if bytes[1] & 2 != 0 { 180 } else { 0 };
    if heading <= 360 {
        out.heading = heading % 360;
        out.fields |= HEADING;
    }
}

fn message(bytes: &[u8], out: &mut Report) -> bool {
    if bytes.len() != MESSAGE_SIZE || bytes[0] & 15 > 2 || bytes[0] >> 4 > 5 {
        return false;
    }
    if bytes[0] >> 4 == 0 {
        if !(1..=4).contains(&(bytes[1] >> 4)) {
            return false;
        }
        let text = &bytes[2..2 + ID_SIZE];
        let len = text.iter().position(|&c| c == 0).unwrap_or(ID_SIZE);
        if len != 0 && text[..len].iter().all(|c| (b' '..=b'~').contains(c)) && out.id[0] == 0 {
            out.id[..len].copy_from_slice(&text[..len]);
            out.serial = bytes[1] >> 4 == 1;
        }
    }
    match bytes[0] >> 4 {
        1 => location(bytes, out),
        4 => {
            out.fields |= SYSTEM_MSG;
            if let Some((lat, lon)) = coordinates(&bytes[2..10]) {
                (out.pilot_lat, out.pilot_lon) = (lat, lon);
                out.takeoff = bytes[1] & 3 == 0;
                out.fields |= PILOT;
            }
        }
        _ => {}
    }
    true
}

fn pack(bytes: &[u8], out: &mut Report) -> bool {
    let [header, size, count, data @ ..] = bytes else { return false };
    if *header >> 4 != 15 || *header & 15 > 2 || *size as usize != MESSAGE_SIZE ||
        !(1..=9).contains(count) || data.len() != usize::from(*count) * MESSAGE_SIZE {
        return false;
    }
    data.chunks_exact(MESSAGE_SIZE).all(|msg| message(msg, out))
}

fn beacon(mut elements: &[u8], out: &mut Report) -> bool {
    while let [tag, len, tail @ ..] = elements {
        let Some((value, rest)) = tail.split_at_checked(usize::from(*len)) else { return false };
        if *tag == 221 {
            if let [0xfa, 0x0b, 0xbc, 0x0d, _counter, bytes @ ..] = value {
                return pack(bytes, out);
            }
        }
        elements = rest;
    }
    false
}

fn nan(mut attributes: &[u8], out: &mut Report) -> bool {
    while let [tag, lo, hi, tail @ ..] = attributes {
        let len = u16::from_le_bytes([*lo, *hi]);
        let Some((value, rest)) = tail.split_at_checked(usize::from(len)) else { return false };
        if *tag == 3 {
            if let [0x88, 0x69, 0x19, 0x9d, 0x92, 0x09, _, _, 0x10, info_len, _counter, bytes @ ..] = value {
                return usize::from(*info_len) == 1 + bytes.len() && pack(bytes, out);
            }
        }
        attributes = rest;
    }
    false
}

#[no_mangle]
pub unsafe extern "C" fn rust_scout_rid_wifi(frame: *const u8, len: usize, out: *mut Report) -> u8 {
    if frame.is_null() || out.is_null() || !(24..=2304).contains(&len) {
        return 0;
    }
    let frame = core::slice::from_raw_parts(frame, len);
    let mut report = Report::default();
    if frame[1] & 0xc7 != 0 || frame[22] & 15 != 0 {
        return 0;
    }
    let transport = match (frame[0], &frame[24..]) {
        (0x80, [_, _, _, _, _, _, _, _, _, _, _, _, elements @ ..]) if beacon(elements, &mut report) => 1,
        (0xd0, [0x04, 0x09, 0x50, 0x6f, 0x9a, 0x13, attributes @ ..]) if nan(attributes, &mut report) => 2,
        _ => return 0,
    };
    *out = report;
    transport
}

#[no_mangle]
pub unsafe extern "C" fn rust_scout_rid_ble(data: *const u8, len: usize, out: *mut Report) -> bool {
    if data.is_null() || out.is_null() || !(1..=1650).contains(&len) {
        return false;
    }
    let mut fields = core::slice::from_raw_parts(data, len);
    while let [len, tail @ ..] = fields {
        let Some((field, rest)) = tail.split_at_checked(usize::from(*len)) else { return false };
        if field.is_empty() { break; }
        if let [0x16, 0xfa, 0xff, 0x0d, _counter, payload @ ..] = field {
            let mut report = Report::default();
            let valid = match payload.first() {
                Some(header) if header >> 4 == 15 => pack(payload, &mut report),
                _ => message(payload, &mut report),
            };
            if valid {
                *out = report;
                return true;
            }
        }
        fields = rest;
    }
    false
}

// Serial prefixes and product names from Fieldwatch (MIT), see licenses/Fieldwatch-LICENSE.txt.
const MAKERS: [(&[u8], &[u8]); 8] = [
    (b"1581F", b"DJI\0"), (b"1748C", b"Autel\0"), (b"1668B", b"Skydio\0"), (b"1817", b"Freefly\0"),
    (b"1914", b"BRINC\0"), (b"1839", b"Teal\0"), (b"1701A", b"Percepto\0"), (b"1587A", b"AgEagle\0"),
];

/// Wi-Fi and Bluetooth names that start like this, and the card title for each.
const NAMES: [(&[u8], &[u8]); 21] = [
    (b"DJI", b"Possible DJI\0"), (b"TELLO", b"Possible Tello\0"), (b"RMTT", b"Possible Tello\0"),
    (b"ANAFI", b"Possible Parrot\0"), (b"Bebop", b"Possible Parrot\0"), (b"Skycontroller", b"Possible Parrot\0"),
    (b"Skydio", b"Possible Skydio\0"), (b"Autel", b"Possible Autel\0"), (b"Potensic", b"Possible Potensic\0"),
    (b"HolyStone", b"Possible Holy Stone\0"), (b"Holy Stone", b"Possible Holy Stone\0"),
    (b"Hubsan", b"Possible Hubsan\0"), (b"Yuneec", b"Possible Yuneec\0"), (b"SwellPro", b"Possible SwellPro\0"),
    (b"HOVERAir", b"Possible HOVERAir\0"), (b"HoverX1", b"Possible HOVERAir\0"),
    (b"WIFI_UFO", b"Possible toy drone\0"), (b"FLY-UFO-", b"Possible toy drone\0"),
    (b"Contixo-F22-", b"Possible Contixo\0"),
    (b"ExpressLRS", b"ExpressLRS setup\0"), (b"TBS_XF_AP_", b"TBS Crossfire\0"),
];

fn starts(text: &[u8], prefix: &[u8]) -> bool {
    text.get(..prefix.len()).is_some_and(|head| head.eq_ignore_ascii_case(prefix))
}

fn name_title(name: &[u8]) -> Option<&'static [u8]> {
    let (prefix, title) = NAMES.iter().find(|(prefix, _)| starts(name, prefix))?;
    if *prefix == b"DJI" {
        // DJI also makes microphones, cameras and power stations.
        let other = |word: &[u8]| name.windows(word.len()).any(|part| part.eq_ignore_ascii_case(word));
        if name.get(3).is_some_and(u8::is_ascii_alphabetic) || other(b"mic") || other(b"osmo") || other(b"power") {
            return None;
        }
    }
    Some(title)
}

fn keep_name(name: &[u8], out: &mut Report) {
    *out = Report::default();
    for (to, &from) in out.id[..ID_SIZE].iter_mut().zip(name) {
        *to = if (b' '..=b'~').contains(&from) { from } else { b'?' };
    }
}

/// The maker behind a serial number as a C string, or null.
#[no_mangle]
pub unsafe extern "C" fn rust_scout_rid_maker(report: *const Report) -> *const u8 {
    match report.as_ref() {
        Some(report) if report.serial => MAKERS.iter().find(|(prefix, _)| starts(&report.id, prefix))
            .map_or(core::ptr::null(), |(_, maker)| maker.as_ptr()),
        _ => core::ptr::null(),
    }
}

/// A beacon or probe response from a known drone family: its title as a C string, or null.
/// The network name goes to the report's ID.
#[no_mangle]
pub unsafe extern "C" fn rust_scout_name_wifi(frame: *const u8, len: usize, out: *mut Report) -> *const u8 {
    if frame.is_null() || out.is_null() || !(36..=2304).contains(&len) { return core::ptr::null(); }
    let frame = core::slice::from_raw_parts(frame, len);
    if !matches!(frame[0], 0x80 | 0x50) || frame[1] & 0xc7 != 0 || frame[22] & 15 != 0 { return core::ptr::null(); }
    let (mut name, mut title): (&[u8], Option<&[u8]>) = (&[], None);
    let mut elements = &frame[36..];
    while let [tag, len, tail @ ..] = elements {
        let Some((value, rest)) = tail.split_at_checked(usize::from(*len)) else { break };
        match (*tag, value) {
            // A hidden network sends an empty name or zeros.
            (0, [first, ..]) if *first != 0 => {
                name = value;
                title = title.or_else(|| name_title(value));
            }
            // DJI's own DroneID beacon, from before Remote ID.
            (221, [0x26, 0x37, 0x12, ..]) => title = Some(b"DJI DroneID beacon\0"),
            _ => {}
        }
        elements = rest;
    }
    let Some(title) = title else { return core::ptr::null() };
    keep_name(if name.is_empty() { b"Hidden network" } else { name }, &mut *out);
    title.as_ptr()
}

/// The same for a Bluetooth advertisement's short or complete name.
#[no_mangle]
pub unsafe extern "C" fn rust_scout_name_ble(data: *const u8, len: usize, out: *mut Report) -> *const u8 {
    if data.is_null() || out.is_null() || !(1..=1650).contains(&len) { return core::ptr::null(); }
    let mut fields = core::slice::from_raw_parts(data, len);
    while let [len, tail @ ..] = fields {
        let Some((field, rest)) = tail.split_at_checked(usize::from(*len)) else { break };
        if let [8 | 9, name @ ..] = field {
            if let Some(title) = name_title(name) {
                keep_name(name, &mut *out);
                return title.as_ptr();
            }
        }
        if field.is_empty() { break; }
        fields = rest;
    }
    core::ptr::null()
}