//! AirLink's virtual input on a computer, driven by a paired phone:
//!
//! - [`Pointer`]: a mouse and keyboard (the phone as a touchpad or a presenter): relative motion,
//!   buttons, smooth scrolling and named keys.
//! - [`Gamepad`]: a controller laid out as Sony's DualSense: sticks, triggers, the buttons, its
//!   motion sensors and touchpad, and rumble back to the phone.
//!
//! Linux: uinput devices (as the kernel's hid-playstation makes a real DualSense's: a gamepad, its
//! "Motion Sensors" and "Touchpad"). Windows: SendInput, and ViGEmBus's DualShock 4 (sticks,
//! triggers and buttons; ViGEm has no DualSense).

#[cfg(target_os = "linux")]
mod linux;
#[cfg(target_os = "linux")]
mod uhid;
#[cfg(target_os = "linux")]
use linux as imp;

#[cfg(windows)]
mod windows;
#[cfg(windows)]
use self::windows as imp;

#[cfg(not(any(target_os = "linux", windows)))]
mod none;
#[cfg(not(any(target_os = "linux", windows)))]
use none as imp;

use anyhow::Result;

/// A mouse button.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Button {
    Left,
    Right,
    Middle,
}

impl Button {
    pub fn parse(name: &str) -> Button {
        match name {
            "right" => Button::Right,
            "middle" => Button::Middle,
            _ => Button::Left,
        }
    }
}

/// A virtual mouse and keyboard.
pub struct Pointer(imp::Pointer);

impl Pointer {
    pub fn new() -> Result<Pointer> {
        Ok(Pointer(imp::Pointer::new()?))
    }
    /// Moves by pixels.
    pub fn motion(&mut self, dx: i32, dy: i32) {
        self.0.motion(dx, dy)
    }
    pub fn button(&mut self, button: Button, down: bool) {
        self.0.button(button, down)
    }
    /// Scrolls by 120ths of a wheel notch (down and right positive).
    pub fn scroll(&mut self, dx: i32, dy: i32) {
        self.0.scroll(dx, dy)
    }
    /// Presses or lets go of a key by its name (`Enter`, `Left`, `PageDown`, `F5`, `a`, …;
    /// [`key_names`]). False: no such key.
    pub fn key(&mut self, name: &str, down: bool) -> bool {
        self.0.key(name, down)
    }
}

/// The names [`Pointer::key`] knows.
pub fn key_names() -> &'static [&'static str] {
    KEY_NAMES
}

const KEY_NAMES: &[&str] = &[
    "Enter", "Escape", "Backspace", "Tab", "Space", "Delete", "Insert", "Home", "End", "PageUp", "PageDown", "Left", "Right",
    "Up", "Down", "Shift", "Control", "Alt", "Super", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11",
    "F12", "VolumeUp", "VolumeDown", "Mute", "PlayPause", "NextTrack", "PreviousTrack", "a", "b", "c", "d", "e", "f", "g",
    "h", "i", "j", "k", "l", "m", "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z", "0", "1", "2", "3",
    "4", "5", "6", "7", "8", "9", ".", ",", "-", "=",
];

/// The gamepad's buttons, as bits of [`PadState::buttons`] (DualSense names).
pub mod buttons {
    pub const CROSS: u32 = 1 << 0;
    pub const CIRCLE: u32 = 1 << 1;
    pub const SQUARE: u32 = 1 << 2;
    pub const TRIANGLE: u32 = 1 << 3;
    pub const L1: u32 = 1 << 4;
    pub const R1: u32 = 1 << 5;
    pub const L2: u32 = 1 << 6;
    pub const R2: u32 = 1 << 7;
    pub const CREATE: u32 = 1 << 8;
    pub const OPTIONS: u32 = 1 << 9;
    pub const PS: u32 = 1 << 10;
    pub const L3: u32 = 1 << 11;
    pub const R3: u32 = 1 << 12;
    pub const UP: u32 = 1 << 13;
    pub const DOWN: u32 = 1 << 14;
    pub const LEFT: u32 = 1 << 15;
    pub const RIGHT: u32 = 1 << 16;
    pub const TOUCHPAD: u32 = 1 << 17;
    pub const MUTE: u32 = 1 << 18;
}

/// The sticks (0–255, 128 the middle; y down) and triggers (0–255) with the buttons held.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct PadState {
    pub buttons: u32,
    pub lx: u8,
    pub ly: u8,
    pub rx: u8,
    pub ry: u8,
    pub l2: u8,
    pub r2: u8,
}

impl Default for PadState {
    fn default() -> Self {
        PadState { buttons: 0, lx: 128, ly: 128, rx: 128, ry: 128, l2: 0, r2: 0 }
    }
}

/// The phone's motion as the controller's: acceleration (m/s², gravity included) and turning
/// (rad/s), in the controller's axes (x right, y up, z toward the player).
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct Motion {
    pub accel: [f32; 3],
    pub gyro: [f32; 3],
}

/// A finger on the touchpad: its id, and where (0–1 from the top left).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Touch {
    pub id: u32,
    pub x: f32,
    pub y: f32,
}

/// Rumble the game asked for: the strong (left, low) and weak (right, high) motors, 0–255.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct Rumble {
    pub strong: u8,
    pub weak: u8,
}

/// The light bar's colour a game set.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct Light {
    pub r: u8,
    pub g: u8,
    pub b: u8,
}

/// A virtual DualSense-like controller.
pub struct Gamepad(imp::Gamepad);

impl Gamepad {
    pub fn new() -> Result<Gamepad> {
        Ok(Gamepad(imp::Gamepad::new()?))
    }
    pub fn state(&mut self, state: &PadState) {
        self.0.state(state)
    }
    pub fn motion(&mut self, motion: &Motion) {
        self.0.motion(motion)
    }
    /// The fingers on the touchpad (at most two) and whether it is pressed.
    pub fn touch(&mut self, touches: &[Touch], click: bool) {
        self.0.touch(touches, click)
    }
    /// The rumble asked for since the last call (the latest), if it changed.
    pub fn rumble(&mut self) -> Option<Rumble> {
        self.0.rumble()
    }
    /// The light bar's colour a game set since the last call, if it changed (only a controller the
    /// kernel's DualSense driver runs gets one: Linux with /dev/uhid).
    pub fn light(&mut self) -> Option<Light> {
        self.0.light()
    }
    /// The microphone's mute light a game (or the system) set since the last call, if it changed.
    pub fn mute_light(&mut self) -> Option<bool> {
        self.0.mute_light()
    }
    /// Whether games can talk to it as to a real DualSense (light bar, motors through its driver).
    pub fn full(&self) -> bool {
        self.0.full()
    }
}

/// Linux: whether /dev/uhid is writable, so the gamepad is a full DualSense (its light bar comes
/// back); false elsewhere.
pub fn full_gamepad_available() -> bool {
    #[cfg(target_os = "linux")]
    return uhid::available();
    #[cfg(not(target_os = "linux"))]
    false
}

/// Whether a gamepad can be made here, and why not (Linux: /dev/uinput not writable; Windows:
/// ViGEmBus not installed).
pub fn gamepad_available() -> std::result::Result<(), String> {
    imp::gamepad_available()
}
