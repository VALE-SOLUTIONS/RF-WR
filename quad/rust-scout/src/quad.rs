// SPDX-License-Identifier: GPL-3.0-only
// RF-WR's quad layer (was C in scout_quad.h): own-link skips, startup zeroing, OSD lines,
// MSP framing and the "RWR OWN" argument parser. Hardware stays in C for now (UART, NVS, console);
// quad/parity runs every function here against the frozen C original on the same inputs.

/// The quad's own video link; mhz 0 = unknown. skip = analog-sweep skip, +- MHz.
#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Own { pub mhz: u16, pub width: u8, pub digital: bool, pub skip: u8 }

/// What one OSD frame says. `analog_name` is only tested for null: the name shown comes from `channel()`.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct View {
    pub own: Own,
    pub analog_name: *const u8, pub analog_mhz: u32,
    pub analog_strength: i32,        // peak over floor, 0.01 dB; i32::MIN = unknown
    pub digital_kind: u32, pub digital_mhz: u32, pub digital_width_khz: u32,
    pub digital_contrast: u32,       // 0.01 dB, 0 = unknown
    pub elrs: bool, pub dji: bool,
    pub rid: u32,
    pub zeroing: bool,
    pub zero_left: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Blink { pub contacts: u64, pub visible_until: i64 }

pub const ZERO_US: i64 = 10_000_000;   // ~one scan pass: every shortlisted channel is learned
pub const ZERO_NEAR_MHZ: u32 = 10;
pub const ZERO_MARGIN: i32 = 1500;     // 0.01 dB: 15 dB; one ghost swung 6-27 dB between locks (bench)
pub const ZERO_SPOTS: usize = 12;

#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Spot { pub mhz: u16, pub strength: i32 }

#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Zero { pub until: i64, pub spot: [Spot; ZERO_SPOTS], pub spots: u32, pub elrs: bool, pub dji: bool }

/// MSP v1 reply parser state; only MSP_VTX_CONFIG is decoded.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Msp { pub frame: [u8; 64], pub have: u32 }
impl Default for Msp { fn default() -> Self { Msp { frame: [0; 64], have: 0 } } }

const _: () = assert!(core::mem::size_of::<Own>() == 6);
const _: () = assert!(core::mem::size_of::<Zero>() == 112);
const _: () = assert!(core::mem::size_of::<Blink>() == 16);
const _: () = assert!(core::mem::size_of::<Msp>() == 68);

const ANALOG_GUARD_MHZ: u32 = 10;     // nearest preset channels sit 5-6 MHz apart
const OWN_ANALOG_SKIP_MHZ: u8 = 30;   // bench 2026-11-27: own VTX leaked sync 13 and 27 MHz away
const ANALOG_WIDTH: u8 = 20;
const DIGITAL_WIDTH: u8 = 40;
const VTXDEV_MSP: u8 = 5;             // Betaflight vtxDevType_e: MSP VTX = HDZero, Walksnail
const SYM_RSSI: u8 = 0x01;
const BLINK_ON_US: i64 = 1_000_000;
const BLINK_PERIOD_US: i64 = 1_500_000;
const RF_O4: u32 = 2;
const RF_AVATAR: u32 = 3;
const RF_DJI: u32 = 4;

pub fn distance(a: u32, b: u32) -> u32 { (a as i32).wrapping_sub(b as i32).unsigned_abs() }

pub fn own_link(mhz: u32, digital: bool, width: u32, skip: u32) -> Own {
    Own {
        mhz: mhz as u16,
        width: if width != 0 { width as u8 } else if digital { DIGITAL_WIDTH } else { ANALOG_WIDTH },
        digital,
        skip: if skip != 0 { skip as u8 } else if digital { ANALOG_GUARD_MHZ as u8 } else { OWN_ANALOG_SKIP_MHZ },
    }
}

/// Occupied bands touch; overlap does not prove interference.
pub fn overlaps(own: Own, mhz: u32, width_mhz: u32) -> bool {
    own.mhz != 0 && mhz != 0 && distance(own.mhz.into(), mhz).wrapping_mul(2) < u32::from(own.width).wrapping_add(width_mhz)
}

/// Analog sweep: a digital own link cannot fake video sync, so only its centre is skipped;
/// an own analog VTX leaks sync into neighbouring channels at close range and gets its skip.
pub fn skip_analog_link(own: Own, mhz: u32) -> bool {
    own.mhz != 0 && distance(own.mhz.into(), mhz) <= u32::from(own.skip).max(ANALOG_GUARD_MHZ)
}

/// The wideband digital probe sees the whole own link, including an own analog FM carrier.
pub fn skip_digital_link(own: Own, mhz: u32) -> bool {
    let guard = u32::from(own.skip).max(u32::from(own.width) / 2).max(ANALOG_GUARD_MHZ);
    own.mhz != 0 && distance(own.mhz.into(), mhz) <= guard
}

/// dB over the noise floor from contrast in 0.01 dB (not dBm: the C5 is not calibrated). 0 = unknown, else 1-99.
pub fn db(contrast: i32) -> u32 {
    if contrast < 100 { 0 } else if contrast >= 9900 { 99 } else { contrast as u32 / 100 }
}

/// One name per frequency: band priority R F A B E within 3 MHz, shown at that channel's frequency,
/// so a VTX on 5805/5806 is always R5 and never flips to A4.
pub fn channel(mhz: u32) -> ([u8; 2], usize, u32) {
    const BANDS: &[u8; 5] = b"RFABE";
    const TABLE: [[u16; 8]; 5] = [
        [5658, 5695, 5732, 5769, 5806, 5843, 5880, 5917],
        [5740, 5760, 5780, 5800, 5820, 5840, 5860, 5880],
        [5865, 5845, 5825, 5805, 5785, 5765, 5745, 5725],
        [5733, 5752, 5771, 5790, 5809, 5828, 5847, 5866],
        [5705, 5685, 5665, 5645, 5885, 5905, 5925, 5945],
    ];
    for (b, row) in TABLE.iter().enumerate() {
        for (c, &f) in row.iter().enumerate() {
            if distance(f.into(), mhz) <= 3 { return ([BANDS[b], b'1' + c as u8], 2, f.into()); }
        }
    }
    ([b'?', 0], 1, mhz)
}

/// One custom message: at most 16 characters (Betaflight's limit), NUL-terminated.
pub struct Line { pub buf: [u8; 17], len: usize }
impl Line {
    fn new() -> Self { Line { buf: [0; 17], len: 0 } }
    fn push(&mut self, s: &[u8]) -> &mut Self {
        for &c in s { if self.len < 16 { self.buf[self.len] = c; self.len += 1; } }
        self.buf[self.len] = 0;
        self
    }
    fn num(&mut self, mut n: u32) -> &mut Self {
        let mut d = [0u8; 10];
        let mut i = d.len();
        loop { i -= 1; d[i] = b'0' + (n % 10) as u8; n /= 10; if n == 0 { break; } }
        self.push(&d[i..])
    }
    /// An empty custom message shows the literal "CUSTOM_MSGn", so blank with a space.
    fn done(&mut self) -> [u8; 17] { if self.len == 0 { self.push(b" "); } self.buf }
    #[allow(dead_code)] // the tests and quad/parity read lines back
    pub fn text(buf: &[u8; 17]) -> &[u8] { &buf[..buf.iter().position(|&c| c == 0).unwrap_or(17)] }
}
fn line(s: &[u8]) -> [u8; 17] { Line::new().push(s).done() }

/// OSD block, custom messages 1-4 (see scout_quad.h for placement). Zeroing: RFWR, ZEROING, seconds left.
/// Then RFWR ON; contacts on lines 2-3, most urgent first; DETECTED on line 4 is the only thing that blinks.
pub fn lines(v: &View, blink_off: bool) -> [[u8; 17]; 4] {
    if v.zeroing {
        return [line(b"RFWR"), line(b"ZEROING"), Line::new().num(v.zero_left).done(), line(b"")];
    }
    let mut rows: [[u8; 17]; 2] = [[0; 17]; 2];
    let mut k = 0;
    fn contact(rows: &mut [[u8; 17]; 2], k: &mut usize, r: [u8; 17]) { if *k < 2 { rows[*k] = r; *k += 1; } }
    let strength = |mhz: u32, db: u32| {
        let mut l = Line::new();
        l.num(mhz);
        if db != 0 { l.push(&[SYM_RSSI]).num(db); }
        l.done()
    };
    if !v.analog_name.is_null() {
        let (name, n, mhz) = channel(v.analog_mhz);
        contact(&mut rows, &mut k, Line::new().push(b"AV ").push(&name[..n]).done());
        contact(&mut rows, &mut k, strength(mhz, db(v.analog_strength)));
    }
    if v.digital_kind != 0 && k == 0 {
        let name: &[u8] = match v.digital_kind { RF_O4 => b"O4", RF_AVATAR => b"WS", RF_DJI => b"DJI", _ => b"?" };
        contact(&mut rows, &mut k, Line::new().push(b"DV ").push(name).done());
        contact(&mut rows, &mut k, strength(v.digital_mhz, db(v.digital_contrast.min(i32::MAX as u32) as i32)));
    }
    // RC fits 7 characters only for one type; both show as RC 2.
    if v.elrs || v.dji {
        contact(&mut rows, &mut k, line(if v.elrs && v.dji { b"RC 2" } else if v.elrs { b"RC ELRS" } else { b"RC DJI" }));
    }
    // Remote ID counts recent reports, not aircraft: one drone broadcasts many.
    if v.rid != 0 { contact(&mut rows, &mut k, Line::new().push(b"RID ").num(v.rid.min(9)).done()); }
    let found = k;
    let blank = line(b"");
    // Steady NOVTX when nothing is detected and the own channel is unknown: the own-channel skip is off.
    let second = if found == 0 && v.own.mhz == 0 { line(b"NOVTX") } else if found > 0 { rows[0] } else { blank };
    let third = if found > 1 { rows[1] } else { blank };
    [line(b"RFWR ON"), second, third, line(if found > 0 && !blink_off { b"DETECTED" } else { b"" })]
}

/// Keeps a new or changed contact set on for a full on-period whatever the blink phase.
pub fn blink_off(b: &mut Blink, v: &View, now: i64) -> bool {
    let contacts = if v.zeroing { 0 } else {
        u64::from(v.analog_mhz) | u64::from(v.digital_mhz) << 13 | u64::from(v.digital_kind) << 26
            | u64::from(v.elrs) << 29 | u64::from(v.dji) << 30 | u64::from(v.rid) << 31
    };
    if contacts != b.contacts {
        b.contacts = contacts;
        b.visible_until = if contacts != 0 { now.wrapping_add(BLINK_ON_US) } else { 0 };
    }
    now >= b.visible_until && now % BLINK_PERIOD_US >= BLINK_ON_US
}

pub fn zero_start(z: &mut Zero, now: i64) { *z = Zero { until: now.wrapping_add(ZERO_US), ..Zero::default() }; }

/// Learns a spot, or raises an existing one within ZERO_NEAR_MHZ to the stronger reading.
pub fn zero_learn(z: &mut Zero, mhz: u32, strength: i32) {
    let n = (z.spots as usize).min(ZERO_SPOTS);
    if let Some(s) = z.spot[..n].iter_mut().find(|s| distance(s.mhz.into(), mhz) <= ZERO_NEAR_MHZ) {
        s.strength = s.strength.max(strength);
    } else if n < ZERO_SPOTS {
        z.spot[n] = Spot { mhz: mhz as u16, strength };
        z.spots += 1;
    }
}

/// True when a hit should stay hidden: near a learned spot and not ZERO_MARGIN stronger.
/// Unknown strength (i32::MIN) on either side cannot prove it got stronger.
pub fn zero_masks(z: &Zero, mhz: u32, strength: i32) -> bool {
    z.spot[..(z.spots as usize).min(ZERO_SPOTS)].iter().any(|s| {
        distance(s.mhz.into(), mhz) <= ZERO_NEAR_MHZ
            && (strength == i32::MIN || s.strength == i32::MIN
                || i64::from(strength) < i64::from(s.strength) + i64::from(ZERO_MARGIN))
    })
}

/// What the scan has seen, as quad_step() reads it from the scout state.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct Seen {
    pub analog_at: i64,                 // last analog lock, 0 = none
    pub analog_age_us: i64,             // SCOUT_ALL_ANALOG_AGE_US: older locks are gone
    pub analog_name: *const u8, pub analog_mhz: u32,
    pub analog_strength: i32,           // 0.01 dB, i32::MIN = unknown
    pub digital: crate::track::Hit,     // scout.all.digital.shown
    pub elrs_hops: u32, pub dji_matches: u32,
    pub elrs_at: i64, pub dji_at: i64,
    pub rid_live: u32,
}

/// quad_step()'s memory between frames.
#[repr(C)]
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq)]
pub struct Step { pub learned_analog_at: i64, pub zeroed_own: u16 }

/// One OSD frame's view: drops the own link and learned self-emissions, and while zeroing learns
/// what it sees instead. A new own channel from the FC means a new VTX picture, so zeroing restarts.
pub fn view(st: &mut Step, z: &mut Zero, own: Own, seen: &Seen, now: i64) -> View {
    let mut v = View { own, analog_name: core::ptr::null(), analog_mhz: 0, analog_strength: 0, digital_kind: 0,
                       digital_mhz: 0, digital_width_khz: 0, digital_contrast: 0, elrs: false, dji: false,
                       rid: 0, zeroing: false, zero_left: 0 };
    if own.mhz != st.zeroed_own { st.zeroed_own = own.mhz; zero_start(z, now); }
    let zeroing = now < z.until;
    // Re-checked here too: the own link may have been set after the detection was made.
    if seen.analog_at != 0 && now.wrapping_sub(seen.analog_at) < seen.analog_age_us {
        let (mhz, strength) = (seen.analog_mhz, seen.analog_strength);
        if zeroing && seen.analog_at != st.learned_analog_at {
            zero_learn(z, mhz, strength);
            st.learned_analog_at = seen.analog_at;
        }
        if !skip_analog_link(own, mhz) && !zero_masks(z, mhz, strength) {
            v.analog_name = seen.analog_name;
            v.analog_mhz = mhz;
            v.analog_strength = strength;
        }
    }
    let rf = seen.digital;
    if rf.kind != 0 && rf.mhz != 0 {
        let contrast = i32::from(rf.contrast);
        if zeroing { zero_learn(z, rf.mhz.into(), contrast); }
        if !skip_digital_link(own, rf.mhz.into()) && !zero_masks(z, rf.mhz.into(), contrast) {
            v.digital_kind = rf.kind.into();
            v.digital_mhz = rf.mhz.into();
            v.digital_width_khz = rf.width_khz.into();
            v.digital_contrast = rf.contrast.into();
        }
    }
    let elrs = seen.elrs_hops >= 2 && now.wrapping_sub(seen.elrs_at) < 8_000_000;
    let dji = seen.dji_matches >= 2 && now.wrapping_sub(seen.dji_at) < 8_000_000;
    if zeroing { z.elrs |= elrs; z.dji |= dji; }
    v.elrs = elrs && !z.elrs;
    v.dji = dji && !z.dji;
    v.rid = seen.rid_live;   // OSD presence, not the 30 s sighting history
    v.zeroing = zeroing;
    v.zero_left = if zeroing { ((z.until - now + 999_999) / 1_000_000) as u32 } else { 0 };
    v
}

/// MSP v2 CRC (DVB-S2, poly 0xD5).
pub fn crc8(mut crc: u8, p: &[u8]) -> u8 {
    for &b in p {
        crc ^= b;
        for _ in 0..8 { crc = if crc & 0x80 != 0 { (crc << 1) ^ 0xD5 } else { crc << 1 }; }
    }
    crc
}

/// One MSP v2 request frame; None when the payload exceeds the 32 bytes the quad ever sends.
pub fn msp2_frame(cmd: u16, payload: &[u8], out: &mut [u8; 41]) -> Option<usize> {
    let size = payload.len();
    if size > 32 { return None; }
    out[..8].copy_from_slice(&[b'$', b'X', b'<', 0, cmd as u8, (cmd >> 8) as u8, size as u8, (size >> 8) as u8]);
    out[8..8 + size].copy_from_slice(payload);
    out[8 + size] = crc8(0, &out[3..8 + size]);
    Some(9 + size)
}

/// MSP2_SET_TEXT (0x3007) for custom message `slot` 0-3 (text types 7-10); text clipped to 16 characters.
pub fn text_frame(slot: u8, text: &[u8], out: &mut [u8; 41]) -> usize {
    let text = &text[..text.len().min(16)];
    let mut p = [0u8; 18];
    p[0] = 7u8.wrapping_add(slot);
    p[1] = text.len() as u8;
    p[2..2 + text.len()].copy_from_slice(text);
    msp2_frame(0x3007, &p[..2 + text.len()], out).unwrap_or(0)
}

impl Msp {
    /// Feeds one byte; returns the own link from a complete, valid MSP_VTX_CONFIG (88) reply.
    pub fn feed(&mut self, b: u8) -> Option<Own> {
        let have = self.have as usize;
        if have == 0 && b != b'$' { return None; }
        if (have == 1 && b != b'M') || (have == 2 && b != b'>') { self.have = (b == b'$') as u32; return None; }
        self.frame[have] = b;
        self.have += 1;
        let have = have + 1;
        if have < 5 { return None; }
        let size = usize::from(self.frame[3]);
        if size > self.frame.len() - 6 { self.have = 0; return None; }
        if have < 6 + size { return None; }
        self.have = 0;
        let crc = self.frame[3..5 + size].iter().fold(0, |c, &x| c ^ x);
        // Payload: type, band, channel, power, pitmode, freq (u16 LE), ...
        (crc == self.frame[5 + size] && self.frame[4] == 88 && size >= 7).then(|| {
            own_link(u32::from(self.frame[10]) | u32::from(self.frame[11]) << 8, self.frame[5] == VTXDEV_MSP, 0, 0)
        })
    }
}

fn space(c: u8) -> bool { matches!(c, b' ' | b'\t' | b'\n' | 0x0b | 0x0c | b'\r') }

/// sscanf "%u": optional sign, decimal digits; saturates like newlib (the device's libc) on overflow.
fn scan_u(s: &[u8], i: &mut usize) -> Option<u32> {
    while *i < s.len() && space(s[*i]) { *i += 1; }
    let mut j = *i;
    let neg = j < s.len() && s[j] == b'-';
    if j < s.len() && (s[j] == b'-' || s[j] == b'+') { j += 1; }
    let start = j;
    let mut v: u32 = 0;
    let mut over = false;
    while j < s.len() && s[j].is_ascii_digit() {
        match v.checked_mul(10).and_then(|v| v.checked_add(u32::from(s[j] - b'0'))) { Some(n) => v = n, None => over = true }
        j += 1;
    }
    if j == start { return None; }
    *i = j;
    let v = if over { u32::MAX } else { v };
    Some(if neg { v.wrapping_neg() } else { v })
}

/// sscanf " %c": skips whitespace, then any one character.
fn scan_c(s: &[u8], i: &mut usize) -> Option<u8> {
    while *i < s.len() && space(s[*i]) { *i += 1; }
    let c = *s.get(*i)?;
    *i += 1;
    Some(c)
}

/// Arguments of "RWR OWN <4900-6400> A [skip 10-60] | D [width 10-60]"; None = reply ERR own_args.
/// 4900-6400 covers Ascent's band; a link outside what the C5 scans just clears NOVTX and skips nothing.
pub fn parse_own(args: &[u8]) -> Option<Own> {
    let mut i = 0;
    let mhz = scan_u(args, &mut i)?;
    let kind = scan_c(args, &mut i)?;
    let value = scan_u(args, &mut i);
    let extra = value.and_then(|_| scan_c(args, &mut i));
    if extra.is_some() || !(4900..=6400).contains(&mhz) || (kind != b'A' && kind != b'D') { return None; }
    if value.is_some_and(|v| !(10..=60).contains(&v)) { return None; }
    let value = value.unwrap_or(0);
    let digital = kind == b'D';
    Some(own_link(mhz, digital, if digital { value } else { 0 }, if digital { 0 } else { value }))
}

// C ABI for scout_quad.h. Pointers come from C statics/locals and are never null.
mod ffi {
    use super::*;
    use core::ffi::c_char;

    unsafe fn cstr<'a>(p: *const c_char) -> &'a [u8] {
        let mut n = 0;
        while *p.add(n) != 0 { n += 1; }
        core::slice::from_raw_parts(p.cast(), n)
    }
    #[no_mangle] pub extern "C" fn rust_quad_own_link(mhz: u32, digital: bool, width: u32, skip: u32) -> Own { own_link(mhz, digital, width, skip) }
    #[no_mangle] pub extern "C" fn rust_quad_overlaps(own: Own, mhz: u32, width: u32) -> bool { overlaps(own, mhz, width) }
    #[no_mangle] pub extern "C" fn rust_quad_skip_analog_link(own: Own, mhz: u32) -> bool { skip_analog_link(own, mhz) }
    #[no_mangle] pub extern "C" fn rust_quad_skip_digital_link(own: Own, mhz: u32) -> bool { skip_digital_link(own, mhz) }
    #[no_mangle] pub extern "C" fn rust_quad_db(contrast: i32) -> u32 { db(contrast) }
    #[no_mangle] pub unsafe extern "C" fn rust_quad_channel(mhz: u32, name: *mut [u8; 3], shown: *mut u32) {
        let (n, len, f) = channel(mhz);
        *name = [n[0], if len == 2 { n[1] } else { 0 }, 0];
        *shown = f;
    }
    #[no_mangle] pub unsafe extern "C" fn rust_quad_view(st: *mut Step, z: *mut Zero, own: Own, seen: *const Seen, now: i64, out: *mut View) {
        *out = view(&mut *st, &mut *z, own, &*seen, now);
    }
    #[no_mangle] pub unsafe extern "C" fn rust_quad_lines(v: *const View, blink_off: bool, out: *mut [[u8; 17]; 4]) { *out = lines(&*v, blink_off); }
    #[no_mangle] pub unsafe extern "C" fn rust_quad_blink_off(b: *mut Blink, v: *const View, now: i64) -> bool { blink_off(&mut *b, &*v, now) }
    #[no_mangle] pub unsafe extern "C" fn rust_quad_zero_start(z: *mut Zero, now: i64) { zero_start(&mut *z, now) }
    #[no_mangle] pub unsafe extern "C" fn rust_quad_zero_learn(z: *mut Zero, mhz: u32, strength: i32) { zero_learn(&mut *z, mhz, strength) }
    #[no_mangle] pub unsafe extern "C" fn rust_quad_zero_masks(z: *const Zero, mhz: u32, strength: i32) -> bool { zero_masks(&*z, mhz, strength) }
    #[no_mangle] pub unsafe extern "C" fn rust_quad_text_frame(slot: u32, text: *const c_char, out: *mut [u8; 41]) -> usize {
        text_frame(slot as u8, cstr(text), &mut *out)
    }
    /// Feeds received bytes; true when at least one VTX_CONFIG reply arrived, `own` = the last one.
    #[no_mangle] pub unsafe extern "C" fn rust_quad_msp_feed(m: *mut Msp, bytes: *const u8, n: usize, own: *mut Own) -> bool {
        let mut got = false;
        for &b in core::slice::from_raw_parts(bytes, n) {
            if let Some(o) = (*m).feed(b) { *own = o; got = true; }
        }
        got
    }
    #[no_mangle] pub unsafe extern "C" fn rust_quad_parse_own(args: *const c_char, own: *mut Own) -> bool {
        match parse_own(cstr(args)) { Some(o) => { *own = o; true } None => false }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn view() -> View {
        View { own: own_link(5806, false, 0, 0), analog_name: core::ptr::null(), analog_mhz: 0, analog_strength: 0,
               digital_kind: 0, digital_mhz: 0, digital_width_khz: 0, digital_contrast: 0,
               elrs: false, dji: false, rid: 0, zeroing: false, zero_left: 0 }
    }
    fn texts(v: &View, off: bool) -> [Vec<u8>; 4] { lines(v, off).map(|l| Line::text(&l).to_vec()) }

    #[test]
    fn osd_lines_match_the_goggles() {
        let named = b"R3\0".as_ptr();
        let v = View { analog_name: named, analog_mhz: 5732, analog_strength: 2150, rid: 2, ..view() };
        assert_eq!(texts(&v, false), [b"RFWR ON".to_vec(), b"AV R3".to_vec(), b"5732\x0121".to_vec(), b"DETECTED".to_vec()]);
        assert_eq!(texts(&v, true)[3], b" ");
        let v = View { own: Own::default(), ..view() };
        assert_eq!(texts(&v, false)[1], b"NOVTX");
        let v = View { zeroing: true, zero_left: 4, elrs: true, ..view() };
        assert_eq!(texts(&v, false), [b"RFWR".to_vec(), b"ZEROING".to_vec(), b"4".to_vec(), b" ".to_vec()]);
        let v = View { rid: 12, elrs: true, dji: true, ..view() };
        assert_eq!(&texts(&v, false)[1..], [b"RC 2".to_vec(), b"RID 9".to_vec(), b"DETECTED".to_vec()]);
    }

    #[test]
    fn zeroing_hides_learned_spots_until_15_db_stronger() {
        let mut z = Zero::default();
        zero_start(&mut z, 0);
        zero_learn(&mut z, 5725, 1500);
        zero_learn(&mut z, 5733, 2500);
        zero_learn(&mut z, 5640, i32::MIN);
        assert_eq!((z.spots, z.spot[0].strength), (2, 2500));
        assert!(zero_masks(&z, 5728, 3999) && !zero_masks(&z, 5728, 4000));
        assert!(zero_masks(&z, 5728, i32::MIN) && !zero_masks(&z, 5740, 100));
    }

    #[test]
    fn vtx_config_reply_sets_the_own_link() {
        // $M> size 7, cmd 88, MSP VTX type 5, freq 5880 LE.
        let mut f = vec![b'$', b'M', b'>', 7, 88, 5, 0, 0, 0, 0, (5880 & 255) as u8, (5880 >> 8) as u8];
        let crc = f[3..].iter().fold(0, |c, &x| c ^ x);
        f.push(crc);
        let mut m = Msp::default();
        let got: Vec<_> = f.iter().filter_map(|&b| m.feed(b)).collect();
        assert_eq!(got, [own_link(5880, true, 0, 0)]);
    }

    #[test]
    fn own_command_arguments() {
        assert_eq!(parse_own(b"5732 A"), Some(own_link(5732, false, 0, 0)));
        assert_eq!(parse_own(b"5800 D 30"), Some(own_link(5800, true, 30, 0)));
        assert_eq!(parse_own(b"5800 A 15"), Some(own_link(5800, false, 0, 15)));
        for bad in [&b"4899 A"[..], b"5800 X", b"5800 A 9", b"5800 A 61", b"5800 A 20 x", b"5800"] {
            assert_eq!(parse_own(bad), None, "{}", String::from_utf8_lossy(bad));
        }
    }
}
