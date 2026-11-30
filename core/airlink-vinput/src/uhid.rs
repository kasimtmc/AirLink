//! Linux: the gamepad as a USB DualSense through /dev/uhid. The kernel's hid-playstation driver
//! takes it for one: it makes the controller's input devices itself, games reach it through hidraw
//! as they reach a real one (SDL, Steam), and what they send it comes back here: the light bar's
//! colour and the motors (output report 0x02). /dev/uhid is root's unless a udev rule gives it to
//! the user (`uaccess`); without it the uinput gamepad is used (linux.rs).

use std::fs::{File, OpenOptions};
use std::io::{Read, Write};
use std::os::fd::AsRawFd;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::Instant;

use anyhow::{Context, Result};

use crate::{Light, Motion, PadState, Rumble, Touch, buttons as b};

// <linux/uhid.h>
const UHID_DESTROY: u32 = 1;
const UHID_OUTPUT: u32 = 6;
const UHID_GET_REPORT: u32 = 9;
const UHID_GET_REPORT_REPLY: u32 = 10;
const UHID_CREATE2: u32 = 11;
const UHID_INPUT2: u32 = 12;
const UHID_SET_REPORT: u32 = 13;
const UHID_SET_REPORT_REPLY: u32 = 14;
const EVENT_SIZE: usize = 4 + 4372; // the type and the largest of the union (create2)
const BUS_USB: u16 = 0x03;

const SONY: u32 = 0x054c;
const DUALSENSE: u32 = 0x0ce6;
const NAME: &str = "Sony Interactive Entertainment DualSense Wireless Controller";
/// A MAC address of its own for each controller (hid-playstation turns down a second one with the
/// same address): locally administered, the rest from the clock and a count.
fn new_mac() -> [u8; 6] {
    static COUNT: std::sync::atomic::AtomicU32 = std::sync::atomic::AtomicU32::new(0);
    let n = COUNT.fetch_add(1, Ordering::Relaxed);
    let t = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.subsec_nanos()).unwrap_or(0);
    let x = t ^ n.rotate_left(16) ^ std::process::id();
    [0x02, 0xa1, 0x71, (x >> 16) as u8, (x >> 8) as u8, x as u8]
}

/// A vendor-defined descriptor with the DualSense's report ids and sizes (hid-playstation reads the
/// reports by their bytes, not their usages): input 0x01 (63 bytes), output 0x02 (62), features
/// 0x05 calibration (40), 0x08 (47), 0x09 pairing (19), 0x20 firmware (63).
fn descriptor() -> Vec<u8> {
    let mut d = vec![
        0x05, 0x01, // Usage Page (Generic Desktop)
        0x09, 0x05, // Usage (Game Pad)
        0xa1, 0x01, // Collection (Application)
        0x06, 0x00, 0xff, //   Usage Page (Vendor)
        0x15, 0x00, //   Logical Minimum (0)
        0x26, 0xff, 0x00, //   Logical Maximum (255)
        0x75, 0x08, //   Report Size (8)
    ];
    let mut report = |id: u8, usage: u8, count: u8, main: u8| {
        d.extend_from_slice(&[0x85, id, 0x09, usage, 0x95, count, main, 0x02]);
    };
    report(0x01, 0x20, 63, 0x81); // Input
    report(0x02, 0x21, 62, 0x91); // Output
    report(0x05, 0x22, 40, 0xb1); // Feature
    report(0x08, 0x23, 47, 0xb1);
    report(0x09, 0x24, 19, 0xb1);
    report(0x20, 0x25, 63, 0xb1);
    d.push(0xc0); // End Collection
    d
}

/// The feature reports the driver (and SDL) ask for as the controller appears.
fn feature(id: u8, mac: [u8; 6]) -> Option<Vec<u8>> {
    let mut r = match id {
        // Calibration: no gyro bias, ±16 raw for 1 + 1 "speed" (raw in 1/16 °/s), accel ±8192
        // (raw in 1/8192 g).
        0x05 => {
            let mut r = vec![0u8; 41];
            let put = |r: &mut Vec<u8>, at: usize, v: i16| r[at..at + 2].copy_from_slice(&v.to_le_bytes());
            for (at, v) in [(7, 16), (9, -16), (11, 16), (13, -16), (15, 16), (17, -16), (19, 1), (21, 1)] {
                put(&mut r, at, v);
            }
            for (at, v) in [(23, 8192), (25, -8192), (27, 8192), (29, -8192), (31, 8192), (33, -8192)] {
                put(&mut r, at, v);
            }
            r
        }
        0x08 => vec![0u8; 48],
        // Pairing info: the MAC, least significant byte first.
        0x09 => {
            let mut r = vec![0u8; 20];
            for (i, byte) in mac.iter().rev().enumerate() {
                r[1 + i] = *byte;
            }
            r
        }
        // Firmware info: hardware and firmware versions, and an update version new enough for
        // the newer vibration.
        0x20 => {
            let mut r = vec![0u8; 64];
            r[24..28].copy_from_slice(&0x0000_0613u32.to_le_bytes());
            r[28..32].copy_from_slice(&0x0110_0003u32.to_le_bytes());
            r[44..46].copy_from_slice(&0x0630u16.to_le_bytes());
            r
        }
        _ => return None,
    };
    r[0] = id;
    Some(r)
}

fn event(kind: u32) -> Vec<u8> {
    let mut e = vec![0u8; EVENT_SIZE];
    e[0..4].copy_from_slice(&kind.to_ne_bytes());
    e
}

/// What games sent since it was last asked (each the latest, if it changed).
#[derive(Default)]
struct Out {
    rumble: Option<Rumble>,
    light: Option<Light>,
    mute: Option<bool>, // the microphone's mute light
}

/// What the controller shows now, as its input report is made of.
#[derive(Clone, Copy)]
struct Now {
    pad: PadState,
    motion: Motion,
    touches: [Option<(u8, u16, u16)>; 2], // (tracking id, x, y)
    seq: u8,
}

pub struct UhidPad {
    file: Arc<Mutex<File>>,
    now: Now,
    started: Instant,
    next_touch_id: u8,
    touch_ids: [Option<u32>; 2],
    out: Arc<Mutex<Out>>,
    stop: Arc<AtomicBool>,
    reader: Option<std::thread::JoinHandle<()>>,
}

impl UhidPad {
    pub fn new() -> Result<UhidPad> {
        let file = OpenOptions::new().read(true).write(true).open("/dev/uhid").context("/dev/uhid")?;
        let mut create = event(UHID_CREATE2);
        let u = 4;
        create[u..u + NAME.len()].copy_from_slice(NAME.as_bytes());
        let phys = b"airlink/uhid";
        create[u + 128..u + 128 + phys.len()].copy_from_slice(phys);
        let mac = new_mac();
        let uniq = mac.iter().map(|b| format!("{b:02x}")).collect::<Vec<_>>().join(":");
        create[u + 192..u + 192 + uniq.len()].copy_from_slice(uniq.as_bytes());
        let rd = descriptor();
        let at = u + 256;
        create[at..at + 2].copy_from_slice(&(rd.len() as u16).to_ne_bytes());
        create[at + 2..at + 4].copy_from_slice(&BUS_USB.to_ne_bytes());
        create[at + 4..at + 8].copy_from_slice(&SONY.to_ne_bytes());
        create[at + 8..at + 12].copy_from_slice(&DUALSENSE.to_ne_bytes());
        create[at + 12..at + 16].copy_from_slice(&0x0100u32.to_ne_bytes());
        create[at + 20..at + 20 + rd.len()].copy_from_slice(&rd);
        (&file).write_all(&create).context("creating the DualSense")?;

        let file = Arc::new(Mutex::new(file));
        let out = Arc::new(Mutex::new(Out::default()));
        let stop = Arc::new(AtomicBool::new(false));
        let reader = {
            let (file, out, stop) = (file.clone(), out.clone(), stop.clone());
            std::thread::Builder::new().name("airlink-uhid".into()).spawn(move || serve(&file, &out, &stop, mac)).ok()
        };
        let mut me = UhidPad {
            file,
            now: Now { pad: PadState::default(), motion: Motion { accel: [0.0, 9.80665, 0.0], gyro: [0.0; 3] }, touches: [None, None], seq: 0 },
            started: Instant::now(),
            next_touch_id: 0,
            touch_ids: [None, None],
            out,
            stop,
            reader,
        };
        me.send();
        Ok(me)
    }

    pub fn state(&mut self, s: &PadState) {
        self.now.pad = *s;
        self.send();
    }

    pub fn motion(&mut self, m: &Motion) {
        self.now.motion = *m;
        self.send();
    }

    pub fn touch(&mut self, touches: &[Touch], click: bool) {
        // Each finger keeps its slot (and its id) while it stays down.
        let mut slots: [Option<&Touch>; 2] = [None, None];
        for t in touches.iter().take(2) {
            if let Some(i) = self.touch_ids.iter().position(|id| *id == Some(t.id)) {
                slots[i] = Some(t);
            }
        }
        for t in touches.iter().take(2) {
            if slots.iter().any(|s| s.map(|s| s.id) == Some(t.id)) {
                continue;
            }
            if let Some(i) = slots.iter().position(|s| s.is_none()) {
                slots[i] = Some(t);
            }
        }
        for (i, slot) in slots.iter().enumerate() {
            match slot {
                Some(t) => {
                    let id = match (self.touch_ids[i], self.now.touches[i]) {
                        (Some(known), Some((tid, _, _))) if known == t.id => tid,
                        _ => {
                            self.next_touch_id = (self.next_touch_id + 1) & 0x7f;
                            self.next_touch_id
                        }
                    };
                    self.touch_ids[i] = Some(t.id);
                    let x = (t.x.clamp(0.0, 1.0) * 1919.0) as u16;
                    let y = (t.y.clamp(0.0, 1.0) * 1079.0) as u16;
                    self.now.touches[i] = Some((id, x, y));
                }
                None => {
                    self.touch_ids[i] = None;
                    self.now.touches[i] = None;
                }
            }
        }
        if click {
            self.now.pad.buttons |= b::TOUCHPAD;  // (else the gamepad state's own bit says it)
        }
        self.send();
    }

    pub fn rumble(&mut self) -> Option<Rumble> {
        self.out.lock().unwrap().rumble.take()
    }

    pub fn light(&mut self) -> Option<Light> {
        self.out.lock().unwrap().light.take()
    }

    pub fn mute_light(&mut self) -> Option<bool> {
        self.out.lock().unwrap().mute.take()
    }

    /// The input report (0x01, 64 bytes) of what it shows now.
    fn send(&mut self) {
        let n = &mut self.now;
        n.seq = n.seq.wrapping_add(1);
        let mut r = [0u8; 64];
        r[0] = 0x01;
        let s = &n.pad;
        let d = &mut r[1..];
        d[0] = s.lx;
        d[1] = s.ly;
        d[2] = s.rx;
        d[3] = s.ry;
        d[4] = s.l2;
        d[5] = s.r2;
        d[6] = n.seq;
        let held = |bit: u32| s.buttons & bit != 0;
        let (up, down, left, right) = (held(b::UP), held(b::DOWN), held(b::LEFT), held(b::RIGHT));
        let hat: u8 = match (up, right, down, left) {
            (true, false, false, false) => 0,
            (true, true, false, false) => 1,
            (false, true, false, false) => 2,
            (false, true, true, false) => 3,
            (false, false, true, false) => 4,
            (false, false, true, true) => 5,
            (false, false, false, true) => 6,
            (true, false, false, true) => 7,
            _ => 8,
        };
        let bit = |on: bool, at: u8| (on as u8) << at;
        d[7] = hat | bit(held(b::SQUARE), 4) | bit(held(b::CROSS), 5) | bit(held(b::CIRCLE), 6) | bit(held(b::TRIANGLE), 7);
        d[8] = bit(held(b::L1), 0) | bit(held(b::R1), 1) | bit(held(b::L2), 2) | bit(held(b::R2), 3)
            | bit(held(b::CREATE), 4) | bit(held(b::OPTIONS), 5) | bit(held(b::L3), 6) | bit(held(b::R3), 7);
        d[9] = bit(held(b::PS), 0) | bit(held(b::TOUCHPAD), 1) | bit(held(b::MUTE), 2);
        // (after the 4 reserved bytes) gyro in 1/16 °/s, accel in 1/8192 g (the calibration above)
        let gyro = |v: f32| (v.to_degrees() * 16.0).round().clamp(-32768.0, 32767.0) as i16;
        let acc = |v: f32| (v / 9.80665 * 8192.0).round().clamp(-32768.0, 32767.0) as i16;
        for (i, v) in n.motion.gyro.iter().enumerate() {
            d[15 + i * 2..17 + i * 2].copy_from_slice(&gyro(*v).to_le_bytes());
        }
        for (i, v) in n.motion.accel.iter().enumerate() {
            d[21 + i * 2..23 + i * 2].copy_from_slice(&acc(*v).to_le_bytes());
        }
        // (the sensor's clock ticks in thirds of a microsecond)
        let ticks = (self.started.elapsed().as_micros() * 3) as u32;
        d[27..31].copy_from_slice(&ticks.to_le_bytes());
        for (i, t) in n.touches.iter().enumerate() {
            let at = 32 + i * 4;
            match t {
                Some((id, x, y)) => {
                    d[at] = id & 0x7f;
                    d[at + 1] = (x & 0xff) as u8;
                    d[at + 2] = ((x >> 8) & 0x0f) as u8 | (((y & 0x0f) as u8) << 4);
                    d[at + 3] = (y >> 4) as u8;
                }
                None => d[at] = 0x80, // not touching
            }
        }
        d[52] = 0x2a; // battery: full, charging
        let mut e = event(UHID_INPUT2);
        e[4..6].copy_from_slice(&(r.len() as u16).to_ne_bytes());
        e[6..6 + r.len()].copy_from_slice(&r);
        let _ = self.file.lock().unwrap().write_all(&e);
    }
}

impl Drop for UhidPad {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::Relaxed);
        let _ = self.file.lock().unwrap().write_all(&event(UHID_DESTROY));
        if let Some(r) = self.reader.take() {
            let _ = r.join();
        }
    }
}

/// The kernel's side: its feature report questions answered, and what games send (the light bar,
/// the motors) kept for the phone.
fn serve(file: &Mutex<File>, out: &Mutex<Out>, stop: &AtomicBool, mac: [u8; 6]) {
    let mut buf = vec![0u8; EVENT_SIZE];
    let mut last_light: Option<Light> = None;
    let mut last_mute: Option<bool> = None;
    while !stop.load(Ordering::Relaxed) {
        let fd = file.lock().unwrap().as_raw_fd();
        let mut poll = libc::pollfd { fd, events: libc::POLLIN, revents: 0 };
        // SAFETY: one pollfd, a 100 ms timeout.
        if unsafe { libc::poll(&mut poll, 1, 100) } <= 0 {
            continue;
        }
        let n = match file.lock().unwrap().read(&mut buf) {
            Ok(n) if n >= 4 => n,
            _ => continue,
        };
        let kind = u32::from_ne_bytes(buf[0..4].try_into().unwrap());
        let u = &buf[4..n];
        match kind {
            UHID_GET_REPORT => {
                let id = u32::from_ne_bytes(u[0..4].try_into().unwrap());
                let rnum = u[4];
                let mut reply = event(UHID_GET_REPORT_REPLY);
                reply[4..8].copy_from_slice(&id.to_ne_bytes());
                match feature(rnum, mac) {
                    Some(data) => {
                        reply[10..12].copy_from_slice(&(data.len() as u16).to_ne_bytes());
                        reply[12..12 + data.len()].copy_from_slice(&data);
                    }
                    None => reply[8..10].copy_from_slice(&(libc::EIO as u16).to_ne_bytes()),
                }
                let _ = file.lock().unwrap().write_all(&reply);
            }
            UHID_SET_REPORT => {
                let id = u32::from_ne_bytes(u[0..4].try_into().unwrap());
                let mut reply = event(UHID_SET_REPORT_REPLY);
                reply[4..8].copy_from_slice(&id.to_ne_bytes());
                let _ = file.lock().unwrap().write_all(&reply);
            }
            UHID_OUTPUT => {
                // data[4096], then its size: report 0x02's common part from data[1].
                let size = u16::from_ne_bytes(u[4096..4098].try_into().unwrap()) as usize;
                let data = &u[..size.min(4096)];
                if data.len() < 48 || data[0] != 0x02 {
                    continue;
                }
                let (flag0, flag1) = (data[1], data[2]);
                let mut o = out.lock().unwrap();
                if flag0 & 0x03 != 0 {
                    o.rumble = Some(Rumble { strong: data[4], weak: data[3] });
                }
                if flag1 & 0x04 != 0 {
                    let light = Light { r: data[45], g: data[46], b: data[47] };
                    if last_light != Some(light) {
                        last_light = Some(light);
                        o.light = Some(light);
                    }
                }
                // (the mute button's light: on, or breathing, is "muted")
                if flag1 & 0x01 != 0 {
                    let muted = data[9] != 0;
                    if last_mute != Some(muted) {
                        last_mute = Some(muted);
                        o.mute = Some(muted);
                    }
                }
            }
            _ => {}
        }
    }
}

/// Whether a uhid DualSense can be made (/dev/uhid writable).
pub fn available() -> bool {
    OpenOptions::new().read(true).write(true).open("/dev/uhid").is_ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Makes the uhid DualSense for a moment and looks for the devices hid-playstation makes of it
    /// (needs /dev/uhid writable): `cargo test -p airlink-vinput uhid -- --ignored`.
    #[test]
    #[ignore]
    fn uhid_dualsense_is_taken_by_the_kernel() {
        let mut pad = UhidPad::new().unwrap();
        std::thread::sleep(std::time::Duration::from_millis(800));
        pad.state(&PadState { buttons: b::CROSS, ..PadState::default() });
        let devices = std::fs::read_to_string("/proc/bus/input/devices").unwrap();
        assert!(devices.contains("DualSense Wireless Controller Motion Sensors"), "{devices}");
        assert!(devices.contains("DualSense Wireless Controller Touchpad"));
        drop(pad);
    }

    /// A game's light bar colour, written to the controller's hidraw as SDL does, comes back.
    #[test]
    #[ignore]
    fn uhid_light_bar_comes_back() {
        // (AirLink may have one of its own already: this test's is the node that appears)
        let nodes = || -> Vec<String> {
            std::fs::read_dir("/sys/class/hidraw").unwrap().flatten()
                .filter(|e| std::fs::read_to_string(e.path().join("device/uevent")).unwrap_or_default().contains("HID_PHYS=airlink/uhid"))
                .map(|e| e.file_name().to_string_lossy().into_owned())
                .collect()
        };
        let before = nodes();
        let mut pad = UhidPad::new().unwrap();
        std::thread::sleep(std::time::Duration::from_millis(800));
        let node = nodes().into_iter().find(|n| !before.contains(n)).map(|n| format!("/dev/{n}"));
        let node = node.expect("no hidraw node");
        let mut report = [0u8; 48];
        report[0] = 0x02;
        report[2] = 0x04; // the light bar's colour is in it
        report[45] = 200;
        report[46] = 30;
        report[47] = 90;
        OpenOptions::new().write(true).open(&node).unwrap().write_all(&report).unwrap();
        std::thread::sleep(std::time::Duration::from_millis(300));
        let mut last = None;
        while let Some(l) = pad.light() {
            last = Some(l);
            std::thread::sleep(std::time::Duration::from_millis(50));
        }
        assert_eq!(last, Some(Light { r: 200, g: 30, b: 90 }));
    }
}
