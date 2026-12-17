//! Linux on X11 without the remote desktop portal (Cinnamon, MATE, Xfce and other X11 desktops
//! whose portal has no RemoteDesktop/ScreenCast): the screen is read straight from the X server
//! (MIT-SHM when it can, GetImage otherwise) with the pointer drawn in (XFixes), and input is
//! played with XTest. There is no desktop dialog here: AirLink's own question (or a trusted
//! device) is the consent.

use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use anyhow::{Context, bail};
use x11rb::connection::{Connection, RequestConnection};
use x11rb::protocol::randr::ConnectionExt as _;
use x11rb::protocol::shm::ConnectionExt as _;
use x11rb::protocol::xfixes::ConnectionExt as _;
use x11rb::protocol::xproto::{self, ConnectionExt as _, ImageFormat, ImageOrder, Window};
use x11rb::protocol::xtest::ConnectionExt as _;
use x11rb::rust_connection::RustConnection;

use crate::input::{Button, Input};
use crate::linux::{char_keysym, keysym};
use crate::{Backend, FrameSlot, Options, RawFrame, Sink};

/// Whether this session is X11 (and not Wayland, where XWayland would show only X windows).
pub(crate) fn is_session() -> bool {
    let wayland = std::env::var_os("WAYLAND_DISPLAY").is_some_and(|v| !v.is_empty())
        || std::env::var("XDG_SESSION_TYPE").is_ok_and(|t| t.eq_ignore_ascii_case("wayland"));
    !wayland && std::env::var_os("DISPLAY").is_some_and(|v| !v.is_empty())
}

/// The part of the root window that is shared: the primary monitor, or the whole screen.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct Area {
    x: i16,
    y: i16,
    width: u16,
    height: u16,
}

pub(crate) struct X11Share {
    input: Mutex<Player>,
    stopped: Arc<AtomicBool>,
}

impl Backend for X11Share {
    fn input(&self, input: Input) {
        let mut p = self.input.lock().unwrap();
        if let Err(e) = p.play(input) {
            eprintln!("airlink: desktop input (X11): {e}");
        }
    }

    fn stop(&self) {
        if !self.stopped.swap(true, Ordering::SeqCst) {
            self.input.lock().unwrap().release();
        }
    }
}

pub(crate) fn start(
    options: &Options,
    slot: Arc<FrameSlot>,
    sink: Arc<dyn Sink>,
) -> anyhow::Result<(X11Share, u32, u32)> {
    let (conn, screen) = x11rb::connect(None).context("cannot connect to the X server")?;
    let conn = Arc::new(conn);
    let root = conn.setup().roots[screen].root;
    if conn
        .extension_information(x11rb::protocol::xtest::X11_EXTENSION_NAME)?
        .is_none()
    {
        bail!("the X server has no XTEST extension, so input cannot be played");
    }
    let area = primary_area(&conn, root)?;
    let mut grabber = Grabber::new(conn.clone(), root, area)?;
    // One picture now, so a capture that cannot work fails here and not on the phone.
    let first = grabber.grab()?;

    let stopped = Arc::new(AtomicBool::new(false));
    let interval = Duration::from_millis(1000 / u64::from(options.fps.clamp(1, 60)));
    {
        let (slot, sink, stopped) = (slot.clone(), sink.clone(), stopped.clone());
        std::thread::Builder::new()
            .name("airlink-desktop-x11".into())
            .spawn(move || {
                slot.put(first);
                loop {
                    let began = Instant::now();
                    if slot.closed() || stopped.load(Ordering::SeqCst) {
                        return;
                    }
                    match grabber.grab() {
                        Ok(frame) => slot.put(frame),
                        Err(e) => {
                            eprintln!("airlink: screen capture (X11): {e:#}");
                            if !slot.closed() {
                                slot.close();
                                sink.ended("failed");
                            }
                            return;
                        }
                    }
                    if let Some(rest) = interval.checked_sub(began.elapsed()) {
                        std::thread::sleep(rest);
                    }
                }
            })?;
    }
    let player = Player::new(conn, root, area)?;
    let share = X11Share {
        input: Mutex::new(player),
        stopped,
    };
    Ok((share, u32::from(area.width), u32::from(area.height)))
}

/// The primary monitor (RandR), else the first one, else the whole root window.
fn primary_area(conn: &RustConnection, root: Window) -> anyhow::Result<Area> {
    let geometry = conn.get_geometry(root)?.reply()?;
    let whole = Area {
        x: 0,
        y: 0,
        width: geometry.width,
        height: geometry.height,
    };
    let has_randr = conn
        .extension_information(x11rb::protocol::randr::X11_EXTENSION_NAME)?
        .is_some();
    if !has_randr {
        return Ok(whole);
    }
    let Ok(Ok(monitors)) = conn.randr_get_monitors(root, true).map(|c| c.reply()) else {
        return Ok(whole);
    };
    let pick = monitors
        .monitors
        .iter()
        .find(|m| m.primary)
        .or_else(|| monitors.monitors.first());
    Ok(pick
        .map(|m| Area {
            x: m.x,
            y: m.y,
            width: m.width,
            height: m.height,
        })
        .filter(|a| a.width > 0 && a.height > 0)
        .unwrap_or(whole))
}

/// Reads the shared area, with the pointer drawn in.
struct Grabber {
    conn: Arc<RustConnection>,
    root: Window,
    area: Area,
    shm: Option<Shm>,
    cursor: bool,
}

/// A System V shared memory segment the X server writes the picture into.
struct Shm {
    seg: u32,
    addr: *mut u8,
    len: usize,
}

// SAFETY: the mapping belongs to the Shm alone and is only read through &mut Grabber.
unsafe impl Send for Shm {}

impl Shm {
    fn new(conn: &RustConnection, len: usize) -> anyhow::Result<Shm> {
        // SAFETY: plain System V calls; the segment is marked for removal right after both sides
        // have attached it, so it goes away with the last detach even if we crash.
        unsafe {
            let id = libc::shmget(libc::IPC_PRIVATE, len, libc::IPC_CREAT | 0o600);
            if id < 0 {
                bail!("shmget: {}", std::io::Error::last_os_error());
            }
            let addr = libc::shmat(id, std::ptr::null(), libc::SHM_RDONLY);
            if addr as isize == -1 {
                let e = std::io::Error::last_os_error();
                libc::shmctl(id, libc::IPC_RMID, std::ptr::null_mut());
                bail!("shmat: {e}");
            }
            let seg = conn.generate_id()?;
            let attached = conn
                .shm_attach(seg, id as u32, false)
                .map_err(anyhow::Error::from)
                .and_then(|c| c.check().map_err(anyhow::Error::from));
            libc::shmctl(id, libc::IPC_RMID, std::ptr::null_mut());
            if let Err(e) = attached {
                libc::shmdt(addr);
                return Err(e.context("the X server cannot attach shared memory"));
            }
            Ok(Shm {
                seg,
                addr: addr.cast(),
                len,
            })
        }
    }
}

impl Drop for Shm {
    fn drop(&mut self) {
        // SAFETY: addr came from shmat and is detached once.
        unsafe {
            libc::shmdt(self.addr.cast());
        }
    }
}

impl Grabber {
    fn new(conn: Arc<RustConnection>, root: Window, area: Area) -> anyhow::Result<Grabber> {
        let local = std::env::var("DISPLAY").is_ok_and(|d| d.starts_with(':'));
        let has_shm = local
            && conn
                .extension_information(x11rb::protocol::shm::X11_EXTENSION_NAME)?
                .is_some();
        let shm = if has_shm {
            let len = usize::from(area.width) * usize::from(area.height) * 4;
            Shm::new(&conn, len)
                .inspect_err(|e| eprintln!("airlink: X11 capture without shared memory: {e:#}"))
                .ok()
        } else {
            None
        };
        let cursor = conn
            .extension_information(x11rb::protocol::xfixes::X11_EXTENSION_NAME)?
            .is_some()
            && conn
                .xfixes_query_version(4, 0)
                .ok()
                .and_then(|c| c.reply().ok())
                .is_some();
        if conn.setup().image_byte_order != ImageOrder::LSB_FIRST {
            bail!("the X server's pictures are big-endian, which is not supported");
        }
        Ok(Grabber {
            conn,
            root,
            area,
            shm,
            cursor,
        })
    }

    fn grab(&mut self) -> anyhow::Result<RawFrame> {
        let Area {
            x,
            y,
            width,
            height,
        } = self.area;
        let (w, h) = (usize::from(width), usize::from(height));
        let (depth, mut data) = match &self.shm {
            Some(shm) => {
                let reply = self
                    .conn
                    .shm_get_image(
                        self.root,
                        x,
                        y,
                        width,
                        height,
                        !0,
                        ImageFormat::Z_PIXMAP.into(),
                        shm.seg,
                        0,
                    )?
                    .reply()?;
                let len = (reply.size as usize).min(shm.len);
                // SAFETY: the server has written `size` bytes into our read-only mapping.
                let bytes = unsafe { std::slice::from_raw_parts(shm.addr, len) };
                (reply.depth, bytes.to_vec())
            }
            None => {
                let reply = self
                    .conn
                    .get_image(ImageFormat::Z_PIXMAP, self.root, x, y, width, height, !0)?
                    .reply()?;
                (reply.depth, reply.data)
            }
        };
        if !(depth == 24 || depth == 32) || data.len() < w * h * 4 {
            bail!("unsupported screen format (depth {depth}, {} bytes)", data.len());
        }
        data.truncate(w * h * 4);
        if self.cursor {
            self.draw_cursor(&mut data, w, h);
        }
        Ok(RawFrame {
            width: w,
            height: h,
            stride: w * 4,
            rgb_order: false,
            data,
        })
    }

    /// Blends the pointer's picture (premultiplied ARGB) into the BGRx frame.
    fn draw_cursor(&self, data: &mut [u8], w: usize, h: usize) {
        let Ok(Ok(c)) = self.conn.xfixes_get_cursor_image().map(|c| c.reply()) else {
            return;
        };
        let left = i32::from(c.x) - i32::from(c.xhot) - i32::from(self.area.x);
        let top = i32::from(c.y) - i32::from(c.yhot) - i32::from(self.area.y);
        blend_cursor(
            data,
            w,
            h,
            left,
            top,
            usize::from(c.width),
            usize::from(c.height),
            &c.cursor_image,
        );
    }
}

#[allow(clippy::too_many_arguments)]
fn blend_cursor(
    data: &mut [u8],
    w: usize,
    h: usize,
    left: i32,
    top: i32,
    cw: usize,
    ch: usize,
    pixels: &[u32],
) {
    for cy in 0..ch {
        let fy = top + cy as i32;
        if fy < 0 || fy as usize >= h {
            continue;
        }
        for cx in 0..cw {
            let fx = left + cx as i32;
            if fx < 0 || fx as usize >= w {
                continue;
            }
            let Some(&argb) = pixels.get(cy * cw + cx) else {
                return;
            };
            let a = argb >> 24;
            if a == 0 {
                continue;
            }
            let i = (fy as usize * w + fx as usize) * 4;
            let src = [argb & 0xff, (argb >> 8) & 0xff, (argb >> 16) & 0xff]; // b, g, r
            for (k, s) in src.into_iter().enumerate() {
                let d = u32::from(data[i + k]);
                data[i + k] = (s + d * (255 - a) / 255).min(255) as u8;
            }
        }
    }
}

/// Plays the viewer's input with XTest.
struct Player {
    conn: Arc<RustConnection>,
    root: Window,
    area: Area,
    keymap: Keymap,
    /// Wheel fractions not yet a whole notch.
    scroll: (f64, f64),
    /// Buttons and keys now held, released on stop.
    held_buttons: Vec<u8>,
    held_keys: Vec<u8>,
}

impl Player {
    fn new(conn: Arc<RustConnection>, root: Window, area: Area) -> anyhow::Result<Player> {
        let keymap = Keymap::load(&conn)?;
        Ok(Player {
            conn,
            root,
            area,
            keymap,
            scroll: (0.0, 0.0),
            held_buttons: Vec::new(),
            held_keys: Vec::new(),
        })
    }

    fn fake(&self, kind: u8, detail: u8, x: i16, y: i16) -> anyhow::Result<()> {
        self.conn
            .xtest_fake_input(kind, detail, x11rb::CURRENT_TIME, self.root, x, y, 0)?;
        Ok(())
    }

    fn at(&self, x: f64, y: f64) -> anyhow::Result<()> {
        let px = f64::from(self.area.x) + x * f64::from(self.area.width.saturating_sub(1));
        let py = f64::from(self.area.y) + y * f64::from(self.area.height.saturating_sub(1));
        self.fake(
            xproto::MOTION_NOTIFY_EVENT,
            0,
            px.round() as i16,
            py.round() as i16,
        )
    }

    fn button(&mut self, b: u8, down: bool) -> anyhow::Result<()> {
        if down {
            self.fake(xproto::BUTTON_PRESS_EVENT, b, 0, 0)?;
            if !self.held_buttons.contains(&b) {
                self.held_buttons.push(b);
            }
        } else {
            self.fake(xproto::BUTTON_RELEASE_EVENT, b, 0, 0)?;
            self.held_buttons.retain(|&h| h != b);
        }
        Ok(())
    }

    fn key(&mut self, code: u8, down: bool) -> anyhow::Result<()> {
        if down {
            self.fake(xproto::KEY_PRESS_EVENT, code, 0, 0)?;
            if !self.held_keys.contains(&code) {
                self.held_keys.push(code);
            }
        } else {
            self.fake(xproto::KEY_RELEASE_EVENT, code, 0, 0)?;
            self.held_keys.retain(|&h| h != code);
        }
        Ok(())
    }

    /// Presses (or releases) a keysym, with Shift around it when it sits on the shifted level.
    fn keysym(&mut self, sym: u32, down: Option<bool>) -> anyhow::Result<()> {
        let Some((code, shifted)) = self.keymap.code(&self.conn, sym)? else {
            return Ok(());
        };
        let shift = if shifted {
            self.keymap.code(&self.conn, 0xffe1)?.map(|(c, _)| c)
        } else {
            None
        };
        match down {
            Some(d) => {
                if let Some(s) = shift.filter(|_| d) {
                    self.key(s, true)?;
                }
                self.key(code, d)?;
                if let Some(s) = shift.filter(|_| !d) {
                    self.key(s, false)?;
                }
            }
            None => {
                if let Some(s) = shift {
                    self.key(s, true)?;
                }
                self.key(code, true)?;
                self.key(code, false)?;
                if let Some(s) = shift {
                    self.key(s, false)?;
                }
            }
        }
        Ok(())
    }

    fn play(&mut self, input: Input) -> anyhow::Result<()> {
        match input {
            Input::Move { x, y } => self.at(x, y)?,
            Input::Button { button, down, x, y } => {
                self.at(x, y)?;
                self.button(button_number(button), down)?;
            }
            Input::Click {
                button,
                x,
                y,
                count,
            } => {
                self.at(x, y)?;
                let b = button_number(button);
                for _ in 0..count.min(3) {
                    self.button(b, true)?;
                    self.button(b, false)?;
                }
            }
            Input::Scroll { x, y, dx, dy } => {
                self.at(x, y)?;
                self.scroll.0 += dx;
                self.scroll.1 += dy;
                let (sx, sy) = (self.scroll.0.trunc(), self.scroll.1.trunc());
                self.scroll.0 -= sx;
                self.scroll.1 -= sy;
                // X wheel buttons: 4 up, 5 down, 6 left, 7 right.
                let notches = [(sy, 5u8, 4u8), (sx, 7, 6)];
                for (n, positive, negative) in notches {
                    let b = if n > 0.0 { positive } else { negative };
                    for _ in 0..(n.abs() as u32).min(20) {
                        self.button(b, true)?;
                        self.button(b, false)?;
                    }
                }
            }
            Input::Key {
                key: name,
                down,
                modifiers,
            } => {
                let Some(sym) = keysym(&name) else {
                    return Ok(());
                };
                let sym = sym as u32;
                if down.is_some() {
                    self.keysym(sym, down)?;
                } else {
                    let mods: Vec<u32> = modifiers
                        .iter()
                        .filter_map(|m| keysym(m))
                        .map(|m| m as u32)
                        .collect();
                    for &m in &mods {
                        self.keysym(m, Some(true))?;
                    }
                    self.keysym(sym, None)?;
                    for &m in mods.iter().rev() {
                        self.keysym(m, Some(false))?;
                    }
                }
            }
            Input::Text { text } => {
                for c in text.chars() {
                    self.keysym(char_keysym(c) as u32, None)?;
                    // A character on a borrowed key needs the clients to see each press.
                    round_trip(&self.conn)?;
                }
            }
        }
        self.conn.flush()?;
        Ok(())
    }

    /// Lets go of whatever is held and gives the borrowed keys back.
    fn release(&mut self) {
        for b in std::mem::take(&mut self.held_buttons) {
            let _ = self.fake(xproto::BUTTON_RELEASE_EVENT, b, 0, 0);
        }
        for k in std::mem::take(&mut self.held_keys) {
            let _ = self.fake(xproto::KEY_RELEASE_EVENT, k, 0, 0);
        }
        self.keymap.restore(&self.conn);
        let _ = self.conn.flush();
    }
}

impl Drop for Player {
    fn drop(&mut self) {
        self.release();
    }
}

fn button_number(b: Button) -> u8 {
    match b {
        Button::Left => 1,
        Button::Middle => 2,
        Button::Right => 3,
    }
}

/// The keyboard's keysyms by keycode. A keysym the layout lacks (a character of another
/// language) is put on a free keycode for as long as the share lasts.
struct Keymap {
    per: u8,
    /// keysym → (keycode, on the shifted level)
    codes: HashMap<u32, (u8, bool)>,
    /// Keycodes with nothing on them, to borrow; and the ones borrowed, in order of use.
    free: Vec<u8>,
    borrowed: Vec<(u8, u32)>,
}

impl Keymap {
    fn load(conn: &RustConnection) -> anyhow::Result<Keymap> {
        let (min, max) = (conn.setup().min_keycode, conn.setup().max_keycode);
        let count = max - min + 1;
        let reply = conn.get_keyboard_mapping(min, count)?.reply()?;
        let per = reply.keysyms_per_keycode;
        let mut codes = HashMap::new();
        let mut free = Vec::new();
        for (i, syms) in reply.keysyms.chunks(usize::from(per.max(1))).enumerate() {
            let code = min + i as u8;
            if syms.iter().all(|&s| s == 0) {
                free.push(code);
                continue;
            }
            for (level, &s) in syms.iter().take(2).enumerate() {
                if s != 0 {
                    codes.entry(s).or_insert((code, level == 1));
                }
            }
        }
        // Borrow from the top, away from the keys real keyboards use.
        free.reverse();
        Ok(Keymap {
            per,
            codes,
            free,
            borrowed: Vec::new(),
        })
    }

    fn code(&mut self, conn: &RustConnection, sym: u32) -> anyhow::Result<Option<(u8, bool)>> {
        if let Some(&c) = self.codes.get(&sym) {
            return Ok(Some(c));
        }
        if let Some(&(code, _)) = self.borrowed.iter().find(|(_, s)| *s == sym) {
            return Ok(Some((code, false)));
        }
        // Take a free keycode, or reuse the one borrowed longest ago.
        let code = match self.free.pop() {
            Some(c) => c,
            None if !self.borrowed.is_empty() => self.borrowed.remove(0).0,
            None => return Ok(None),
        };
        self.set(conn, code, sym)?;
        round_trip(conn)?;
        self.borrowed.push((code, sym));
        Ok(Some((code, false)))
    }

    fn set(&self, conn: &RustConnection, code: u8, sym: u32) -> anyhow::Result<()> {
        let mut syms = vec![0u32; usize::from(self.per.max(1))];
        syms[0] = sym;
        if syms.len() > 1 {
            syms[1] = sym;
        }
        conn.change_keyboard_mapping(1, code, self.per.max(1), &syms)?;
        Ok(())
    }

    fn restore(&mut self, conn: &RustConnection) {
        for (code, _) in std::mem::take(&mut self.borrowed) {
            let _ = self.set(conn, code, 0);
            self.free.push(code);
        }
        let _ = round_trip(conn);
    }
}

/// A round trip: everything sent before has been handled by the server.
fn round_trip(conn: &RustConnection) -> anyhow::Result<()> {
    conn.get_input_focus()?.reply()?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn cursor_blends_and_clips() {
        // A 2×2 black frame, a 2×2 cursor at (1, 1): only its top-left pixel lands.
        let mut data = vec![0u8; 2 * 2 * 4];
        let white = 0xffff_ffffu32;
        let half_red = 0x8080_0000u32; // premultiplied: alpha 0x80, red 0x80
        blend_cursor(&mut data, 2, 2, 1, 1, 2, 2, &[white, half_red, half_red, half_red]);
        assert_eq!(&data[12..15], &[255, 255, 255]);
        assert_eq!(&data[0..12], &[0u8; 12]);
        // Half red over white.
        let mut data = vec![255u8; 4];
        blend_cursor(&mut data, 1, 1, 0, 0, 1, 1, &[half_red]);
        assert_eq!(&data[0..3], &[127, 127, 255]);
    }
}
