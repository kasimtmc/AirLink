//! Linux: uinput devices. The gamepad is made as the kernel's hid-playstation makes a USB
//! DualSense's three: the controller (with rumble), its "Motion Sensors" and its "Touchpad", with
//! Sony's vendor and product ids, so SDL and games take it for one.

use std::fs::{File, OpenOptions};
use std::io::{Read, Write};
use std::os::fd::AsRawFd;
use std::os::unix::fs::OpenOptionsExt;
use std::sync::{Arc, Mutex};
use std::time::Instant;

use anyhow::{Context, Result, bail};

use crate::uhid::UhidPad;
use crate::{Button, Light, Motion, PadState, Rumble, Touch, buttons as b};

// <linux/input-event-codes.h>, <linux/uinput.h>
const EV_SYN: u16 = 0x00;
const EV_KEY: u16 = 0x01;
const EV_REL: u16 = 0x02;
const EV_ABS: u16 = 0x03;
const EV_MSC: u16 = 0x04;
const EV_FF: u16 = 0x15;
const EV_UINPUT: u16 = 0x0101;
const SYN_REPORT: u16 = 0;
const REL_X: u16 = 0x00;
const REL_Y: u16 = 0x01;
const REL_HWHEEL: u16 = 0x06;
const REL_WHEEL: u16 = 0x08;
const REL_WHEEL_HI_RES: u16 = 0x0b;
const REL_HWHEEL_HI_RES: u16 = 0x0c;
const ABS_X: u16 = 0x00;
const ABS_Y: u16 = 0x01;
const ABS_Z: u16 = 0x02;
const ABS_RX: u16 = 0x03;
const ABS_RY: u16 = 0x04;
const ABS_RZ: u16 = 0x05;
const ABS_HAT0X: u16 = 0x10;
const ABS_HAT0Y: u16 = 0x11;
const ABS_MT_SLOT: u16 = 0x2f;
const ABS_MT_POSITION_X: u16 = 0x35;
const ABS_MT_POSITION_Y: u16 = 0x36;
const ABS_MT_TRACKING_ID: u16 = 0x39;
const MSC_TIMESTAMP: u16 = 0x05;
const FF_RUMBLE: u16 = 0x50;
const FF_GAIN: u16 = 0x60;
const UI_FF_UPLOAD: u16 = 1;
const UI_FF_ERASE: u16 = 2;
const BTN_LEFT: u16 = 0x110;
const BTN_RIGHT: u16 = 0x111;
const BTN_MIDDLE: u16 = 0x112;
const BTN_SOUTH: u16 = 0x130;
const BTN_EAST: u16 = 0x131;
const BTN_NORTH: u16 = 0x133;
const BTN_WEST: u16 = 0x134;
const BTN_TL: u16 = 0x136;
const BTN_TR: u16 = 0x137;
const BTN_TL2: u16 = 0x138;
const BTN_TR2: u16 = 0x139;
const BTN_SELECT: u16 = 0x13a;
const BTN_START: u16 = 0x13b;
const BTN_MODE: u16 = 0x13c;
const BTN_THUMBL: u16 = 0x13d;
const BTN_THUMBR: u16 = 0x13e;
const BTN_TOOL_FINGER: u16 = 0x145;
const BTN_TOUCH: u16 = 0x14a;
const BTN_TOOL_DOUBLETAP: u16 = 0x14d;
const INPUT_PROP_POINTER: u32 = 0x00;
const INPUT_PROP_BUTTONPAD: u32 = 0x02;
const INPUT_PROP_ACCELEROMETER: u32 = 0x06;
const BUS_USB: u16 = 0x03;
const BUS_VIRTUAL: u16 = 0x06;

const UI_DEV_CREATE: libc::c_ulong = 0x5501;
const UI_DEV_DESTROY: libc::c_ulong = 0x5502;
const UI_DEV_SETUP: libc::c_ulong = 0x405c_5503;
const UI_ABS_SETUP: libc::c_ulong = 0x401c_5504;
const UI_SET_EVBIT: libc::c_ulong = 0x4004_5564;
const UI_SET_KEYBIT: libc::c_ulong = 0x4004_5565;
const UI_SET_RELBIT: libc::c_ulong = 0x4004_5566;
const UI_SET_ABSBIT: libc::c_ulong = 0x4004_5567;
const UI_SET_MSCBIT: libc::c_ulong = 0x4004_5568;
const UI_SET_FFBIT: libc::c_ulong = 0x4004_556b;
const UI_SET_PROPBIT: libc::c_ulong = 0x4004_556e;
const UI_BEGIN_FF_UPLOAD: libc::c_ulong = 0xc068_55c8;
const UI_END_FF_UPLOAD: libc::c_ulong = 0x4068_55c9;
const UI_BEGIN_FF_ERASE: libc::c_ulong = 0xc00c_55ca;
const UI_END_FF_ERASE: libc::c_ulong = 0x400c_55cb;

#[repr(C)]
struct InputId {
    bustype: u16,
    vendor: u16,
    product: u16,
    version: u16,
}

#[repr(C)]
struct UinputSetup {
    id: InputId,
    name: [u8; 80],
    ff_effects_max: u32,
}

#[repr(C)]
#[derive(Default)]
struct AbsInfo {
    value: i32,
    minimum: i32,
    maximum: i32,
    fuzz: i32,
    flat: i32,
    resolution: i32,
}

#[repr(C)]
struct AbsSetup {
    code: u16,
    absinfo: AbsInfo,
}

/// `struct ff_effect` (48 bytes on 64-bit): only the type, id, replay length and a rumble's
/// magnitudes are read.
#[repr(C, align(8))]
#[derive(Clone, Copy)]
struct FfEffect {
    bytes: [u8; 48],
}

#[repr(C)]
struct FfUpload {
    request_id: u32,
    retval: i32,
    effect: FfEffect,
    old: FfEffect,
}

#[repr(C)]
struct FfErase {
    request_id: u32,
    retval: i32,
    effect_id: u32,
}

#[repr(C)]
struct InputEvent {
    time: libc::timeval,
    kind: u16,
    code: u16,
    value: i32,
}

fn ioctl_int(file: &File, request: libc::c_ulong, value: u32) -> Result<()> {
    // SAFETY: a uinput ioctl taking an int, on an open uinput fd.
    if unsafe { libc::ioctl(file.as_raw_fd(), request, value as libc::c_int) } < 0 {
        bail!("uinput ioctl {request:#x}: {}", std::io::Error::last_os_error());
    }
    Ok(())
}

fn ioctl_ptr<T>(file: &File, request: libc::c_ulong, arg: *mut T) -> Result<()> {
    // SAFETY: `arg` points to the struct this request reads or writes.
    if unsafe { libc::ioctl(file.as_raw_fd(), request, arg) } < 0 {
        bail!("uinput ioctl {request:#x}: {}", std::io::Error::last_os_error());
    }
    Ok(())
}

/// A uinput device being made: what it has, then `create`.
struct Builder {
    file: File,
}

impl Builder {
    fn open() -> Result<Builder> {
        let file = OpenOptions::new()
            .read(true)
            .write(true)
            .custom_flags(libc::O_NONBLOCK)
            .open("/dev/uinput")
            .context("/dev/uinput")?;
        Ok(Builder { file })
    }
    fn ev(&self, kind: u16) -> Result<&Self> {
        ioctl_int(&self.file, UI_SET_EVBIT, kind as u32)?;
        Ok(self)
    }
    fn keys(&self, codes: &[u16]) -> Result<&Self> {
        for &c in codes {
            ioctl_int(&self.file, UI_SET_KEYBIT, c as u32)?;
        }
        Ok(self)
    }
    fn rels(&self, codes: &[u16]) -> Result<&Self> {
        for &c in codes {
            ioctl_int(&self.file, UI_SET_RELBIT, c as u32)?;
        }
        Ok(self)
    }
    fn prop(&self, prop: u32) -> Result<&Self> {
        ioctl_int(&self.file, UI_SET_PROPBIT, prop)?;
        Ok(self)
    }
    fn abs(&self, code: u16, min: i32, max: i32, fuzz: i32, flat: i32, resolution: i32) -> Result<&Self> {
        ioctl_int(&self.file, UI_SET_ABSBIT, code as u32)?;
        let mut setup = AbsSetup {
            code,
            absinfo: AbsInfo { value: 0, minimum: min, maximum: max, fuzz, flat, resolution },
        };
        ioctl_ptr(&self.file, UI_ABS_SETUP, &mut setup)?;
        Ok(self)
    }
    fn create(self, name: &str, bustype: u16, vendor: u16, product: u16, version: u16, ff_max: u32) -> Result<File> {
        let mut setup = UinputSetup {
            id: InputId { bustype, vendor, product, version },
            name: [0; 80],
            ff_effects_max: ff_max,
        };
        let n = name.len().min(79);
        setup.name[..n].copy_from_slice(&name.as_bytes()[..n]);
        ioctl_ptr(&self.file, UI_DEV_SETUP, &mut setup)?;
        // SAFETY: an ioctl without an argument on the uinput fd.
        if unsafe { libc::ioctl(self.file.as_raw_fd(), UI_DEV_CREATE) } < 0 {
            bail!("creating {name}: {}", std::io::Error::last_os_error());
        }
        Ok(self.file)
    }
}

fn emit(file: &mut File, kind: u16, code: u16, value: i32) {
    let event = InputEvent { time: libc::timeval { tv_sec: 0, tv_usec: 0 }, kind, code, value };
    // SAFETY: InputEvent is plain data, written as the kernel's struct input_event.
    let bytes = unsafe {
        std::slice::from_raw_parts((&event as *const InputEvent).cast::<u8>(), std::mem::size_of::<InputEvent>())
    };
    let _ = file.write_all(bytes);
}

fn sync(file: &mut File) {
    emit(file, EV_SYN, SYN_REPORT, 0);
}

fn destroy(file: &File) {
    // SAFETY: an ioctl without an argument on the uinput fd.
    unsafe { libc::ioctl(file.as_raw_fd(), UI_DEV_DESTROY) };
}

// ---- The mouse and keyboard -------------------------------------------------------------------

fn key_code(name: &str) -> Option<u16> {
    Some(match name {
        "Escape" => 1,
        "1" => 2,
        "2" => 3,
        "3" => 4,
        "4" => 5,
        "5" => 6,
        "6" => 7,
        "7" => 8,
        "8" => 9,
        "9" => 10,
        "0" => 11,
        "-" => 12,
        "=" => 13,
        "Backspace" => 14,
        "Tab" => 15,
        "q" => 16,
        "w" => 17,
        "e" => 18,
        "r" => 19,
        "t" => 20,
        "y" => 21,
        "u" => 22,
        "i" => 23,
        "o" => 24,
        "p" => 25,
        "Enter" => 28,
        "Control" => 29,
        "a" => 30,
        "s" => 31,
        "d" => 32,
        "f" => 33,
        "g" => 34,
        "h" => 35,
        "j" => 36,
        "k" => 37,
        "l" => 38,
        "Shift" => 42,
        "z" => 44,
        "x" => 45,
        "c" => 46,
        "v" => 47,
        "b" => 48,
        "n" => 49,
        "m" => 50,
        "," => 51,
        "." => 52,
        "Alt" => 56,
        "Space" => 57,
        "F1" => 59,
        "F2" => 60,
        "F3" => 61,
        "F4" => 62,
        "F5" => 63,
        "F6" => 64,
        "F7" => 65,
        "F8" => 66,
        "F9" => 67,
        "F10" => 68,
        "F11" => 87,
        "F12" => 88,
        "Home" => 102,
        "Up" => 103,
        "PageUp" => 104,
        "Left" => 105,
        "Right" => 106,
        "End" => 107,
        "Down" => 108,
        "PageDown" => 109,
        "Insert" => 110,
        "Delete" => 111,
        "Mute" => 113,
        "VolumeDown" => 114,
        "VolumeUp" => 115,
        "Super" => 125,
        "NextTrack" => 163,
        "PlayPause" => 164,
        "PreviousTrack" => 165,
        _ => return None,
    })
}

pub struct Pointer {
    file: File,
}

impl Pointer {
    pub fn new() -> Result<Pointer> {
        let b = Builder::open()?;
        b.ev(EV_KEY)?.ev(EV_REL)?.ev(EV_SYN)?;
        b.keys(&[BTN_LEFT, BTN_RIGHT, BTN_MIDDLE])?;
        let keys: Vec<u16> = crate::KEY_NAMES.iter().filter_map(|n| key_code(n)).collect();
        b.keys(&keys)?;
        b.rels(&[REL_X, REL_Y, REL_WHEEL, REL_HWHEEL, REL_WHEEL_HI_RES, REL_HWHEEL_HI_RES])?;
        let file = b.create("AirLink Touchpad", BUS_VIRTUAL, 0x1209, 0xa11c, 1, 0)?;
        Ok(Pointer { file })
    }
    pub fn motion(&mut self, dx: i32, dy: i32) {
        if dx != 0 {
            emit(&mut self.file, EV_REL, REL_X, dx);
        }
        if dy != 0 {
            emit(&mut self.file, EV_REL, REL_Y, dy);
        }
        sync(&mut self.file);
    }
    pub fn button(&mut self, button: Button, down: bool) {
        let code = match button {
            Button::Left => BTN_LEFT,
            Button::Right => BTN_RIGHT,
            Button::Middle => BTN_MIDDLE,
        };
        emit(&mut self.file, EV_KEY, code, down as i32);
        sync(&mut self.file);
    }
    pub fn scroll(&mut self, dx: i32, dy: i32) {
        // (high resolution, as smooth-scrolling mice; whole notches for the programs that read only those)
        if dy != 0 {
            emit(&mut self.file, EV_REL, REL_WHEEL_HI_RES, -dy);
            if dy.abs() >= 120 {
                emit(&mut self.file, EV_REL, REL_WHEEL, -dy / 120);
            }
        }
        if dx != 0 {
            emit(&mut self.file, EV_REL, REL_HWHEEL_HI_RES, dx);
            if dx.abs() >= 120 {
                emit(&mut self.file, EV_REL, REL_HWHEEL, dx / 120);
            }
        }
        sync(&mut self.file);
    }
    pub fn key(&mut self, name: &str, down: bool) -> bool {
        let Some(code) = key_code(name).or_else(|| key_code(&name.to_lowercase())) else {
            return false;
        };
        emit(&mut self.file, EV_KEY, code, down as i32);
        sync(&mut self.file);
        true
    }
}

impl Drop for Pointer {
    fn drop(&mut self) {
        destroy(&self.file);
    }
}

// ---- The gamepad -----------------------------------------------------------------------------

const SONY: u16 = 0x054c;
const DUALSENSE: u16 = 0x0ce6;
const DS_NAME: &str = "Sony Interactive Entertainment DualSense Wireless Controller";
const ACC_RES_PER_G: i32 = 8192;
const ACC_RANGE: i32 = 4 * ACC_RES_PER_G;
const GYRO_RES_PER_DEG_S: i32 = 1024;
const GYRO_RANGE: i32 = 2048 * GYRO_RES_PER_DEG_S;
const TOUCH_W: i32 = 1920;
const TOUCH_H: i32 = 1080;
/// The touchpad's units a millimetre. Desktops move the pointer by the millimetres a finger goes
/// (libinput); without a resolution they took it for a small pad and the pointer crawled. The
/// phone's pad shows as about 12 × 7 cm, so a finger across it goes a good part of the screen.
const TOUCH_RES: i32 = 16;

pub struct UinputPad {
    pad: Arc<Mutex<File>>,
    motion: File,
    touchpad: File,
    started: Instant,
    last: PadState,
    touch_ids: [Option<u32>; 2],
    clicked: bool,
    rumble: Arc<Mutex<Option<Rumble>>>,
    reader: Option<std::thread::JoinHandle<()>>,
    stop: Arc<std::sync::atomic::AtomicBool>,
}

impl UinputPad {
    pub fn new() -> Result<UinputPad> {
        let b = Builder::open()?;
        b.ev(EV_KEY)?.ev(EV_ABS)?.ev(EV_FF)?.ev(EV_SYN)?;
        b.keys(&[BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_TL2, BTN_TR2, BTN_SELECT, BTN_START, BTN_MODE,
                 BTN_THUMBL, BTN_THUMBR])?;
        for axis in [ABS_X, ABS_Y, ABS_RX, ABS_RY, ABS_Z, ABS_RZ] {
            b.abs(axis, 0, 255, 0, 0, 0)?;
        }
        b.abs(ABS_HAT0X, -1, 1, 0, 0, 0)?.abs(ABS_HAT0Y, -1, 1, 0, 0, 0)?;
        ioctl_int(&b.file, UI_SET_FFBIT, FF_RUMBLE as u32)?;
        ioctl_int(&b.file, UI_SET_FFBIT, FF_GAIN as u32)?;
        let pad = b.create(DS_NAME, BUS_USB, SONY, DUALSENSE, 0x8111, 16)?;

        let m = Builder::open()?;
        m.ev(EV_ABS)?.ev(EV_MSC)?.ev(EV_SYN)?.prop(INPUT_PROP_ACCELEROMETER)?;
        for axis in [ABS_X, ABS_Y, ABS_Z] {
            m.abs(axis, -ACC_RANGE, ACC_RANGE, 16, 0, ACC_RES_PER_G)?;
        }
        for axis in [ABS_RX, ABS_RY, ABS_RZ] {
            m.abs(axis, -GYRO_RANGE, GYRO_RANGE, 16, 0, GYRO_RES_PER_DEG_S)?;
        }
        ioctl_int(&m.file, UI_SET_MSCBIT, MSC_TIMESTAMP as u32)?;
        let motion = m.create(&format!("{DS_NAME} Motion Sensors"), BUS_USB, SONY, DUALSENSE, 0x8111, 0)?;

        let t = Builder::open()?;
        t.ev(EV_KEY)?.ev(EV_ABS)?.ev(EV_SYN)?.prop(INPUT_PROP_POINTER)?.prop(INPUT_PROP_BUTTONPAD)?;
        t.keys(&[BTN_LEFT, BTN_TOUCH, BTN_TOOL_FINGER, BTN_TOOL_DOUBLETAP])?;
        t.abs(ABS_X, 0, TOUCH_W - 1, 0, 0, TOUCH_RES)?.abs(ABS_Y, 0, TOUCH_H - 1, 0, 0, TOUCH_RES)?;
        t.abs(ABS_MT_SLOT, 0, 1, 0, 0, 0)?.abs(ABS_MT_TRACKING_ID, 0, 65535, 0, 0, 0)?;
        t.abs(ABS_MT_POSITION_X, 0, TOUCH_W - 1, 0, 0, TOUCH_RES)?.abs(ABS_MT_POSITION_Y, 0, TOUCH_H - 1, 0, 0, TOUCH_RES)?;
        let touchpad = t.create(&format!("{DS_NAME} Touchpad"), BUS_USB, SONY, DUALSENSE, 0x8111, 0)?;

        let pad = Arc::new(Mutex::new(pad));
        let rumble = Arc::new(Mutex::new(None));
        let stop = Arc::new(std::sync::atomic::AtomicBool::new(false));
        let reader = {
            let (pad, rumble, stop) = (pad.clone(), rumble.clone(), stop.clone());
            std::thread::Builder::new()
                .name("airlink-rumble".into())
                .spawn(move || rumble_loop(&pad, &rumble, &stop))
                .ok()
        };
        let mut me = UinputPad {
            pad,
            motion,
            touchpad,
            started: Instant::now(),
            last: PadState { buttons: u32::MAX, ..PadState::default() },
            touch_ids: [None, None],
            clicked: false,
            rumble,
            reader,
            stop,
        };
        me.state(&PadState::default());
        Ok(me)
    }

    pub fn state(&mut self, s: &PadState) {
        if *s == self.last {
            return;
        }
        let mut pad = self.pad.lock().unwrap();
        let file = &mut *pad;
        let held = |bit: u32| (s.buttons & bit != 0) as i32;
        for (bit, code) in [
            (b::CROSS, BTN_SOUTH),
            (b::CIRCLE, BTN_EAST),
            (b::TRIANGLE, BTN_NORTH),
            (b::SQUARE, BTN_WEST),
            (b::L1, BTN_TL),
            (b::R1, BTN_TR),
            (b::L2, BTN_TL2),
            (b::R2, BTN_TR2),
            (b::CREATE, BTN_SELECT),
            (b::OPTIONS, BTN_START),
            (b::PS, BTN_MODE),
            (b::L3, BTN_THUMBL),
            (b::R3, BTN_THUMBR),
        ] {
            if (s.buttons ^ self.last.buttons) & bit != 0 {
                emit(file, EV_KEY, code, held(bit));
            }
        }
        emit(file, EV_ABS, ABS_X, s.lx as i32);
        emit(file, EV_ABS, ABS_Y, s.ly as i32);
        emit(file, EV_ABS, ABS_RX, s.rx as i32);
        emit(file, EV_ABS, ABS_RY, s.ry as i32);
        emit(file, EV_ABS, ABS_Z, s.l2 as i32);
        emit(file, EV_ABS, ABS_RZ, s.r2 as i32);
        emit(file, EV_ABS, ABS_HAT0X, held(b::RIGHT) - held(b::LEFT));
        emit(file, EV_ABS, ABS_HAT0Y, held(b::DOWN) - held(b::UP));
        sync(file);
        drop(pad);
        // The touchpad's press is a button of its own device.
        let click = s.buttons & b::TOUCHPAD != 0;
        if click != self.clicked {
            self.clicked = click;
            emit(&mut self.touchpad, EV_KEY, BTN_LEFT, click as i32);
            sync(&mut self.touchpad);
        }
        self.last = *s;
    }

    pub fn motion(&mut self, m: &Motion) {
        let acc = |v: f32| ((v / 9.80665) * ACC_RES_PER_G as f32).round().clamp(-ACC_RANGE as f32, ACC_RANGE as f32) as i32;
        let gyro = |v: f32| (v.to_degrees() * GYRO_RES_PER_DEG_S as f32).round().clamp(-GYRO_RANGE as f32, GYRO_RANGE as f32) as i32;
        let f = &mut self.motion;
        emit(f, EV_ABS, ABS_X, acc(m.accel[0]));
        emit(f, EV_ABS, ABS_Y, acc(m.accel[1]));
        emit(f, EV_ABS, ABS_Z, acc(m.accel[2]));
        emit(f, EV_ABS, ABS_RX, gyro(m.gyro[0]));
        emit(f, EV_ABS, ABS_RY, gyro(m.gyro[1]));
        emit(f, EV_ABS, ABS_RZ, gyro(m.gyro[2]));
        emit(f, EV_MSC, MSC_TIMESTAMP, self.started.elapsed().as_micros() as i32);
        sync(f);
    }

    pub fn touch(&mut self, touches: &[Touch], click: bool) {
        let f = &mut self.touchpad;
        // Each finger keeps its slot while it stays down.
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
            emit(f, EV_ABS, ABS_MT_SLOT, i as i32);
            match slot {
                Some(t) => {
                    if self.touch_ids[i] != Some(t.id) {
                        emit(f, EV_ABS, ABS_MT_TRACKING_ID, (t.id & 0xffff) as i32);
                        self.touch_ids[i] = Some(t.id);
                    }
                    emit(f, EV_ABS, ABS_MT_POSITION_X, (t.x.clamp(0.0, 1.0) * (TOUCH_W - 1) as f32) as i32);
                    emit(f, EV_ABS, ABS_MT_POSITION_Y, (t.y.clamp(0.0, 1.0) * (TOUCH_H - 1) as f32) as i32);
                }
                None => {
                    if self.touch_ids[i].take().is_some() {
                        emit(f, EV_ABS, ABS_MT_TRACKING_ID, -1);
                    }
                }
            }
        }
        let count = slots.iter().filter(|s| s.is_some()).count();
        if let Some(first) = slots.iter().flatten().next() {
            emit(f, EV_ABS, ABS_X, (first.x.clamp(0.0, 1.0) * (TOUCH_W - 1) as f32) as i32);
            emit(f, EV_ABS, ABS_Y, (first.y.clamp(0.0, 1.0) * (TOUCH_H - 1) as f32) as i32);
        }
        emit(f, EV_KEY, BTN_TOUCH, (count > 0) as i32);
        emit(f, EV_KEY, BTN_TOOL_FINGER, (count == 1) as i32);
        emit(f, EV_KEY, BTN_TOOL_DOUBLETAP, (count == 2) as i32);
        if click != self.clicked {
            self.clicked = click;
            emit(f, EV_KEY, BTN_LEFT, click as i32);
        }
        sync(f);
    }

    pub fn rumble(&mut self) -> Option<Rumble> {
        self.rumble.lock().unwrap().take()
    }
}

impl Drop for UinputPad {
    fn drop(&mut self) {
        self.stop.store(true, std::sync::atomic::Ordering::Relaxed);
        if let Some(r) = self.reader.take() {
            let _ = r.join();
        }
        destroy(&self.pad.lock().unwrap());
        destroy(&self.motion);
        destroy(&self.touchpad);
    }
}

/// The game's force feedback: rumble effects uploaded and played, as the latest rumble asked for.
fn rumble_loop(pad: &Mutex<File>, out: &Mutex<Option<Rumble>>, stop: &std::sync::atomic::AtomicBool) {
    let mut effects: std::collections::HashMap<i16, Rumble> = std::collections::HashMap::new();
    let mut buf = [0u8; std::mem::size_of::<InputEvent>()];
    while !stop.load(std::sync::atomic::Ordering::Relaxed) {
        let fd = pad.lock().unwrap().as_raw_fd();
        let mut poll = libc::pollfd { fd, events: libc::POLLIN, revents: 0 };
        // SAFETY: one pollfd, a 100 ms timeout.
        if unsafe { libc::poll(&mut poll, 1, 100) } <= 0 {
            continue;
        }
        let mut file = pad.lock().unwrap();
        while let Ok(n) = file.read(&mut buf) {
            if n != buf.len() {
                break;
            }
            // SAFETY: the kernel wrote one struct input_event.
            let e: InputEvent = unsafe { std::ptr::read_unaligned(buf.as_ptr().cast()) };
            match (e.kind, e.code) {
                (EV_UINPUT, UI_FF_UPLOAD) => {
                    let mut up = FfUpload { request_id: e.value as u32, retval: 0, effect: FfEffect { bytes: [0; 48] }, old: FfEffect { bytes: [0; 48] } };
                    if ioctl_ptr(&file, UI_BEGIN_FF_UPLOAD, &mut up).is_ok() {
                        let bytes = up.effect.bytes;
                        let kind = u16::from_ne_bytes([bytes[0], bytes[1]]);
                        let id = i16::from_ne_bytes([bytes[2], bytes[3]]);
                        if kind == FF_RUMBLE {
                            // (the union at 16: strong_magnitude, weak_magnitude)
                            let strong = u16::from_ne_bytes([bytes[16], bytes[17]]);
                            let weak = u16::from_ne_bytes([bytes[18], bytes[19]]);
                            effects.insert(id, Rumble { strong: (strong >> 8) as u8, weak: (weak >> 8) as u8 });
                        }
                        up.retval = 0;
                        let _ = ioctl_ptr(&file, UI_END_FF_UPLOAD, &mut up);
                    }
                }
                (EV_UINPUT, UI_FF_ERASE) => {
                    let mut erase = FfErase { request_id: e.value as u32, retval: 0, effect_id: 0 };
                    if ioctl_ptr(&file, UI_BEGIN_FF_ERASE, &mut erase).is_ok() {
                        effects.remove(&(erase.effect_id as i16));
                        erase.retval = 0;
                        let _ = ioctl_ptr(&file, UI_END_FF_ERASE, &mut erase);
                    }
                }
                (EV_FF, code) if code != FF_GAIN => {
                    let r = if e.value > 0 { effects.get(&(code as i16)).copied().unwrap_or_default() } else { Rumble::default() };
                    *out.lock().unwrap() = Some(r);
                }
                _ => {}
            }
        }
    }
}

/// The gamepad: a full DualSense through /dev/uhid when it can be (the kernel's driver runs it: the
/// light bar and the motors come back), else a uinput one.
pub enum Gamepad {
    Uhid(UhidPad),
    Uinput(UinputPad),
}

impl Gamepad {
    pub fn new() -> Result<Gamepad> {
        match UhidPad::new() {
            Ok(p) => Ok(Gamepad::Uhid(p)),
            Err(e) => {
                tracing::debug!("no uhid DualSense ({e:#}), a uinput one");
                Ok(Gamepad::Uinput(UinputPad::new()?))
            }
        }
    }
    pub fn state(&mut self, s: &PadState) {
        match self {
            Gamepad::Uhid(p) => p.state(s),
            Gamepad::Uinput(p) => p.state(s),
        }
    }
    pub fn motion(&mut self, m: &Motion) {
        match self {
            Gamepad::Uhid(p) => p.motion(m),
            Gamepad::Uinput(p) => p.motion(m),
        }
    }
    pub fn touch(&mut self, t: &[Touch], click: bool) {
        match self {
            Gamepad::Uhid(p) => p.touch(t, click),
            Gamepad::Uinput(p) => p.touch(t, click),
        }
    }
    pub fn rumble(&mut self) -> Option<Rumble> {
        match self {
            Gamepad::Uhid(p) => p.rumble(),
            Gamepad::Uinput(p) => p.rumble(),
        }
    }
    pub fn light(&mut self) -> Option<Light> {
        match self {
            Gamepad::Uhid(p) => p.light(),
            Gamepad::Uinput(_) => None,
        }
    }
    pub fn mute_light(&mut self) -> Option<bool> {
        match self {
            Gamepad::Uhid(p) => p.mute_light(),
            Gamepad::Uinput(_) => None,
        }
    }
    pub fn full(&self) -> bool {
        matches!(self, Gamepad::Uhid(_))
    }
}

pub fn gamepad_available() -> std::result::Result<(), String> {
    if crate::uhid::available() {
        return Ok(());
    }
    OpenOptions::new()
        .write(true)
        .open("/dev/uinput")
        .map(|_| ())
        .map_err(|e| format!("/dev/uinput: {e}"))
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Makes the three devices for a moment (needs /dev/uinput): `cargo test -- --ignored`.
    #[test]
    #[ignore]
    fn devices_appear() {
        let mut pad = UinputPad::new().unwrap();
        pad.state(&PadState { buttons: b::CROSS, lx: 200, ..PadState::default() });
        pad.motion(&Motion { accel: [0.0, 9.8, 0.0], gyro: [0.1, 0.0, 0.0] });
        pad.touch(&[Touch { id: 1, x: 0.5, y: 0.5 }], false);
        std::thread::sleep(std::time::Duration::from_millis(300));
        let devices = std::fs::read_to_string("/proc/bus/input/devices").unwrap();
        assert!(devices.contains("DualSense Wireless Controller\""), "{devices}");
        assert!(devices.contains("DualSense Wireless Controller Motion Sensors"));
        assert!(devices.contains("DualSense Wireless Controller Touchpad"));
        assert!(devices.contains("Vendor=054c Product=0ce6"));
        drop(pad);
        let pointer = Pointer::new().unwrap();
        drop(pointer);
    }
}
