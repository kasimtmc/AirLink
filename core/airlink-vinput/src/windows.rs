//! Windows: the mouse and keyboard through SendInput; the gamepad as ViGEmBus's DualShock 4
//! (sticks, triggers, buttons, the touchpad's press: ViGEm's client has neither DualSense nor the
//! DualShock 4's motion, touch and rumble reports).

use anyhow::{Context, Result};
use vigem_client::{Client, DS4Report, DualShock4Wired, TargetId};
use windows::Win32::UI::Input::KeyboardAndMouse::{
    INPUT, INPUT_0, INPUT_KEYBOARD, INPUT_MOUSE, KEYBD_EVENT_FLAGS, KEYBDINPUT, KEYEVENTF_EXTENDEDKEY, KEYEVENTF_KEYUP,
    MOUSE_EVENT_FLAGS, MOUSEEVENTF_HWHEEL, MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP, MOUSEEVENTF_MIDDLEDOWN, MOUSEEVENTF_MIDDLEUP,
    MOUSEEVENTF_MOVE, MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_WHEEL, MOUSEINPUT, SendInput, VIRTUAL_KEY,
};

use crate::{Button, Motion, PadState, Rumble, Touch, buttons as b};

fn mouse(flags: MOUSE_EVENT_FLAGS, dx: i32, dy: i32, data: i32) {
    let input = INPUT {
        r#type: INPUT_MOUSE,
        Anonymous: INPUT_0 { mi: MOUSEINPUT { dx, dy, mouseData: data as u32, dwFlags: flags, time: 0, dwExtraInfo: 0 } },
    };
    // SAFETY: one INPUT of its own size.
    unsafe { SendInput(&[input], std::mem::size_of::<INPUT>() as i32) };
}

/// A key's virtual-key code, and whether it is an extended key.
fn vk(name: &str) -> Option<(u16, bool)> {
    Some(match name {
        "Enter" => (0x0D, false),
        "Escape" => (0x1B, false),
        "Backspace" => (0x08, false),
        "Tab" => (0x09, false),
        "Space" => (0x20, false),
        "Delete" => (0x2E, true),
        "Insert" => (0x2D, true),
        "Home" => (0x24, true),
        "End" => (0x23, true),
        "PageUp" => (0x21, true),
        "PageDown" => (0x22, true),
        "Left" => (0x25, true),
        "Up" => (0x26, true),
        "Right" => (0x27, true),
        "Down" => (0x28, true),
        "Shift" => (0x10, false),
        "Control" => (0x11, false),
        "Alt" => (0x12, false),
        "Super" => (0x5B, true),
        "VolumeUp" => (0xAF, true),
        "VolumeDown" => (0xAE, true),
        "Mute" => (0xAD, true),
        "PlayPause" => (0xB3, true),
        "NextTrack" => (0xB0, true),
        "PreviousTrack" => (0xB1, true),
        "." => (0xBE, false),
        "," => (0xBC, false),
        "-" => (0xBD, false),
        "=" => (0xBB, false),
        f if f.len() >= 2 && f.starts_with('F') && f[1..].parse::<u16>().is_ok_and(|n| (1..=12).contains(&n)) => {
            (0x70 + f[1..].parse::<u16>().unwrap() - 1, false)
        }
        c if c.len() == 1 && c.chars().next().unwrap().is_ascii_alphanumeric() => (c.to_ascii_uppercase().as_bytes()[0] as u16, false),
        _ => return None,
    })
}

pub struct Pointer;

impl Pointer {
    pub fn new() -> Result<Pointer> {
        Ok(Pointer)
    }
    pub fn motion(&mut self, dx: i32, dy: i32) {
        mouse(MOUSEEVENTF_MOVE, dx, dy, 0);
    }
    pub fn button(&mut self, button: Button, down: bool) {
        let flags = match (button, down) {
            (Button::Left, true) => MOUSEEVENTF_LEFTDOWN,
            (Button::Left, false) => MOUSEEVENTF_LEFTUP,
            (Button::Right, true) => MOUSEEVENTF_RIGHTDOWN,
            (Button::Right, false) => MOUSEEVENTF_RIGHTUP,
            (Button::Middle, true) => MOUSEEVENTF_MIDDLEDOWN,
            (Button::Middle, false) => MOUSEEVENTF_MIDDLEUP,
        };
        mouse(flags, 0, 0, 0);
    }
    pub fn scroll(&mut self, dx: i32, dy: i32) {
        // (WHEEL_DELTA is 120 a notch, as here; Windows' wheel is up positive)
        if dy != 0 {
            mouse(MOUSEEVENTF_WHEEL, 0, 0, -dy);
        }
        if dx != 0 {
            mouse(MOUSEEVENTF_HWHEEL, 0, 0, dx);
        }
    }
    pub fn key(&mut self, name: &str, down: bool) -> bool {
        let Some((code, extended)) = vk(name) else {
            return false;
        };
        let mut flags = KEYBD_EVENT_FLAGS(0);
        if extended {
            flags |= KEYEVENTF_EXTENDEDKEY;
        }
        if !down {
            flags |= KEYEVENTF_KEYUP;
        }
        let input = INPUT {
            r#type: INPUT_KEYBOARD,
            Anonymous: INPUT_0 { ki: KEYBDINPUT { wVk: VIRTUAL_KEY(code), wScan: 0, dwFlags: flags, time: 0, dwExtraInfo: 0 } },
        };
        // SAFETY: one INPUT of its own size.
        unsafe { SendInput(&[input], std::mem::size_of::<INPUT>() as i32) };
        true
    }
}

pub struct Gamepad {
    target: DualShock4Wired<Client>,
}

impl Gamepad {
    pub fn new() -> Result<Gamepad> {
        let client = Client::connect().context("ViGEmBus is not installed")?;
        let mut target = DualShock4Wired::new(client, TargetId::DUALSHOCK4_WIRED);
        target.plugin().context("ViGEmBus: plugging in the controller")?;
        let _ = target.wait_ready();
        Ok(Gamepad { target })
    }
    pub fn state(&mut self, s: &PadState) {
        let held = |bit: u32| s.buttons & bit != 0;
        // The d-pad as a hat: 0 up, clockwise to 7; 8 none.
        let (up, down, left, right) = (held(b::UP), held(b::DOWN), held(b::LEFT), held(b::RIGHT));
        let hat: u16 = match (up, right, down, left) {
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
        let mut buttons = hat;
        for (bit, ds4) in [
            (b::SQUARE, 1 << 4),
            (b::CROSS, 1 << 5),
            (b::CIRCLE, 1 << 6),
            (b::TRIANGLE, 1 << 7),
            (b::L1, 1 << 8),
            (b::R1, 1 << 9),
            (b::L2, 1 << 10),
            (b::R2, 1 << 11),
            (b::CREATE, 1 << 12),
            (b::OPTIONS, 1 << 13),
            (b::L3, 1 << 14),
            (b::R3, 1 << 15),
        ] {
            if held(bit) {
                buttons |= ds4;
            }
        }
        let special = (held(b::PS) as u8) | ((held(b::TOUCHPAD) as u8) << 1);
        let report = DS4Report {
            thumb_lx: s.lx,
            thumb_ly: s.ly,
            thumb_rx: s.rx,
            thumb_ry: s.ry,
            buttons,
            special,
            trigger_l: s.l2,
            trigger_r: s.r2,
        };
        let _ = self.target.update(&report);
    }
    pub fn motion(&mut self, _: &Motion) {}
    pub fn touch(&mut self, _: &[Touch], _: bool) {}
    pub fn rumble(&mut self) -> Option<Rumble> {
        None
    }
    pub fn light(&mut self) -> Option<crate::Light> {
        None
    }
    pub fn full(&self) -> bool {
        false
    }
    pub fn mute_light(&mut self) -> Option<bool> {
        None
    }
}

impl Drop for Gamepad {
    fn drop(&mut self) {
        let _ = self.target.unplug();
    }
}

pub fn gamepad_available() -> std::result::Result<(), String> {
    Client::connect().map(|_| ()).map_err(|_| "ViGEmBus".to_string())
}
