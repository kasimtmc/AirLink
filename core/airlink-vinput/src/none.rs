//! Elsewhere: no virtual input.

use anyhow::{Result, bail};

use crate::{Button, Motion, PadState, Rumble, Touch};

pub struct Pointer;
impl Pointer {
    pub fn new() -> Result<Pointer> {
        bail!("no virtual input on this system")
    }
    pub fn motion(&mut self, _: i32, _: i32) {}
    pub fn button(&mut self, _: Button, _: bool) {}
    pub fn scroll(&mut self, _: i32, _: i32) {}
    pub fn key(&mut self, _: &str, _: bool) -> bool {
        false
    }
}

pub struct Gamepad;
impl Gamepad {
    pub fn new() -> Result<Gamepad> {
        bail!("no virtual gamepad on this system")
    }
    pub fn state(&mut self, _: &PadState) {}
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

pub fn gamepad_available() -> std::result::Result<(), String> {
    Err("unsupported".into())
}
