//! A paired phone as this computer's touchpad, presenter or gamepad: its `remote.*` and
//! `gamepad.*` messages played on airlink-vinput's virtual devices (one set a phone), and the
//! gamepad's rumble back to it (`gamepad.rumble`). The app decides which phones may
//! (`allow`); their input is then played as it arrives ([`play_now`]), not when the app's event
//! loop next comes round (every 50 ms or so), and anything else goes to the app as before.

use serde_json::Value;

/// Input played on a virtual device the moment it arrives: every kind the app passes on but
/// `remote.stop`, which the app hears to forget the phone.
fn plays_here(kind: &str) -> bool {
    matches!(kind, "remote.move" | "remote.button" | "remote.click" | "remote.scroll" | "remote.key")
        || kind.starts_with("gamepad.") && !matches!(kind, "gamepad.rumble" | "gamepad.light" | "gamepad.mute_light" | "gamepad.theme")
}

/// An event from the node, played here if it is an allowed phone's input: true when it was, and
/// the app need not hear it. A failure (no gamepad could be made) goes to the app, which plays
/// it again and tells the phone why.
pub fn play_now(ev: &Value) -> bool {
    if ev["event"] != "app_message" {
        return false;
    }
    let (Some(peer), Some(kind)) = (ev["peer"]["id"].as_str(), ev["kind"].as_str()) else { return false };
    if kind == "remote.stop" {
        allow(peer, false);
        return false;
    }
    plays_here(kind) && allowed(peer) && play(peer, kind, &ev["body"]).is_ok()
}

#[cfg(not(target_os = "android"))]
mod imp {
    use std::collections::{HashMap, HashSet};
    use std::sync::Mutex;

    use airlink_vinput::{Button, Gamepad, Motion, PadState, Pointer, Touch};
    use serde_json::{Value, json};

    #[derive(Default)]
    struct Devices {
        pointer: Option<Pointer>,
        gamepad: Option<Gamepad>,
    }

    static PEERS: Mutex<Option<HashMap<String, Devices>>> = Mutex::new(None);
    /// The phones the app lets drive this computer.
    static ALLOWED: Mutex<Option<HashSet<String>>> = Mutex::new(None);

    pub fn allow(peer: &str, on: bool) {
        let mut a = ALLOWED.lock().unwrap();
        let set = a.get_or_insert_with(HashSet::new);
        if on {
            set.insert(peer.to_owned());
        } else {
            set.remove(peer);
        }
    }

    pub fn allowed(peer: &str) -> bool {
        ALLOWED.lock().unwrap().as_ref().is_some_and(|s| s.contains(peer))
    }
    /// The newest number seen of each phone's numbered message kinds: app messages travel side by
    /// side and may come out of order, and a touchpad or stick position older than the one played
    /// would make the pointer jump back.
    static LAST: Mutex<Option<HashMap<(String, String), u64>>> = Mutex::new(None);

    fn stale(peer: &str, kind: &str, v: &Value) -> bool {
        let Some(s) = v["s"].as_u64() else { return false };
        let mut last = LAST.lock().unwrap();
        let map = last.get_or_insert_with(HashMap::new);
        let key = (peer.to_owned(), kind.to_owned());
        match map.get(&key) {
            // (1, or far smaller: the phone started counting again, a new gamepad screen)
            Some(&l) if s > 1 && s <= l && l - s < 100_000 => true,
            _ => {
                map.insert(key, s);
                false
            }
        }
    }

    fn u8_of(v: &Value, key: &str, fallback: u8) -> u8 {
        v[key].as_u64().map(|n| n.min(255) as u8).unwrap_or(fallback)
    }

    fn f32s(v: &Value) -> [f32; 3] {
        let a = v.as_array();
        let at = |i: usize| a.and_then(|a| a.get(i)).and_then(Value::as_f64).unwrap_or(0.0) as f32;
        [at(0), at(1), at(2)]
    }

    /// Plays one message; an error is said back to the app (a device that couldn't be made).
    pub fn message(peer: &str, kind: &str, body: &str) -> Result<(), String> {
        play(peer, kind, &serde_json::from_str(body).unwrap_or(Value::Null))
    }

    pub fn play(peer: &str, kind: &str, v: &Value) -> Result<(), String> {
        if stale(peer, kind, v) {
            return Ok(());
        }
        let mut peers = PEERS.lock().unwrap();
        let devices = peers.get_or_insert_with(HashMap::new).entry(peer.to_owned()).or_default();
        if kind == "remote.stop" {
            peers.as_mut().unwrap().remove(peer);
            return Ok(());
        }
        if kind.starts_with("gamepad.") {
            if devices.gamepad.is_none() {
                devices.gamepad = Some(Gamepad::new().map_err(|e| format!("{e:#}"))?);
            }
            let pad = devices.gamepad.as_mut().unwrap();
            match kind {
                "gamepad.state" => pad.state(&PadState {
                    buttons: v["b"].as_u64().unwrap_or(0) as u32,
                    lx: u8_of(v, "lx", 128),
                    ly: u8_of(v, "ly", 128),
                    rx: u8_of(v, "rx", 128),
                    ry: u8_of(v, "ry", 128),
                    l2: u8_of(v, "l2", 0),
                    r2: u8_of(v, "r2", 0),
                }),
                "gamepad.motion" => pad.motion(&Motion { accel: f32s(&v["a"]), gyro: f32s(&v["g"]) }),
                "gamepad.touch" => {
                    let touches: Vec<Touch> = v["t"]
                        .as_array()
                        .map(|a| {
                            a.iter()
                                .map(|t| Touch {
                                    id: t["id"].as_u64().unwrap_or(0) as u32,
                                    x: t["x"].as_f64().unwrap_or(0.0) as f32,
                                    y: t["y"].as_f64().unwrap_or(0.0) as f32,
                                })
                                .collect()
                        })
                        .unwrap_or_default();
                    pad.touch(&touches, v["click"].as_bool().unwrap_or(false));
                }
                "gamepad.close" => devices.gamepad = None,
                _ => {}
            }
            return Ok(());
        }
        if devices.pointer.is_none() {
            devices.pointer = Some(Pointer::new().map_err(|e| format!("{e:#}"))?);
        }
        let p = devices.pointer.as_mut().unwrap();
        let int = |key: &str| v[key].as_f64().unwrap_or(0.0).round() as i32;
        match kind {
            "remote.move" => p.motion(int("dx"), int("dy")),
            "remote.button" => p.button(Button::parse(v["button"].as_str().unwrap_or("left")), v["down"].as_bool().unwrap_or(false)),
            "remote.click" => {
                let button = Button::parse(v["button"].as_str().unwrap_or("left"));
                for _ in 0..v["count"].as_u64().unwrap_or(1).clamp(1, 3) {
                    p.button(button, true);
                    p.button(button, false);
                }
            }
            "remote.scroll" => p.scroll(int("dx"), int("dy")),
            "remote.key" => {
                // A key, with the modifiers held around it; `down` absent: pressed and let go.
                let key = v["key"].as_str().unwrap_or("");
                let mods: Vec<&str> = v["modifiers"].as_array().map(|m| m.iter().filter_map(Value::as_str).collect()).unwrap_or_default();
                match v["down"].as_bool() {
                    Some(down) => {
                        p.key(key, down);
                    }
                    None => {
                        for m in &mods {
                            p.key(m, true);
                        }
                        p.key(key, true);
                        p.key(key, false);
                        for m in mods.iter().rev() {
                            p.key(m, false);
                        }
                    }
                }
            }
            _ => {}
        }
        Ok(())
    }

    /// The rumble each phone's gamepad was asked for since the last call, as messages to send.
    pub fn poll() -> Value {
        let mut out = Vec::new();
        if let Some(peers) = PEERS.lock().unwrap().as_mut() {
            for (peer, d) in peers.iter_mut() {
                if let Some(pad) = d.gamepad.as_mut() {
                    if let Some(r) = pad.rumble() {
                        out.push(json!({ "peer": peer, "kind": "gamepad.rumble", "body": { "strong": r.strong, "weak": r.weak } }));
                    }
                    // The light bar's colour a game set: the phone's touchpad frame takes it.
                    if let Some(l) = pad.light() {
                        out.push(json!({ "peer": peer, "kind": "gamepad.light", "body": { "r": l.r, "g": l.g, "b": l.b } }));
                    }
                    if let Some(on) = pad.mute_light() {
                        out.push(json!({ "peer": peer, "kind": "gamepad.mute_light", "body": { "on": on } }));
                    }
                }
            }
        }
        Value::Array(out)
    }

    pub fn stop_all() {
        *PEERS.lock().unwrap() = None;
        *ALLOWED.lock().unwrap() = None;
    }

    pub fn available() -> Value {
        json!({ "pointer": true, "gamepad": airlink_vinput::gamepad_available().err().unwrap_or_default(),
                "full": airlink_vinput::full_gamepad_available() })
    }
}

#[cfg(target_os = "android")]
mod imp {
    use serde_json::{Value, json};
    pub fn message(_: &str, _: &str, _: &str) -> Result<(), String> {
        Err("unsupported".into())
    }
    pub fn play(_: &str, _: &str, _: &Value) -> Result<(), String> {
        Err("unsupported".into())
    }
    pub fn allow(_: &str, _: bool) {}
    pub fn allowed(_: &str) -> bool {
        false
    }
    pub fn poll() -> Value {
        Value::Array(vec![])
    }
    pub fn stop_all() {}
    pub fn available() -> Value {
        json!({ "pointer": false, "gamepad": "unsupported" })
    }
}

pub use imp::*;

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn msg(peer: &str, kind: &str) -> Value {
        json!({ "event": "app_message", "peer": { "id": peer, "name": "phone" }, "kind": kind, "body": { "s": 1 } })
    }

    #[test]
    fn plays_input_kinds_only() {
        for k in ["gamepad.state", "gamepad.motion", "gamepad.touch", "gamepad.close", "remote.move", "remote.key"] {
            assert!(plays_here(k), "{k}");
        }
        for k in ["gamepad.rumble", "gamepad.light", "gamepad.mute_light", "gamepad.theme", "remote.start", "remote.stop", "remote.started", "media.state"] {
            assert!(!plays_here(k), "{k}");
        }
    }

    #[test]
    fn leaves_to_the_app_what_it_must_hear() {
        // a phone not allowed: the app hears it (and drops it, as before)
        assert!(!play_now(&msg("stranger", "gamepad.state")));
        // other events and kinds always go to the app
        assert!(!play_now(&json!({ "event": "peer_online", "peer": { "id": "p" } })));
        allow("p-allowed", true);
        assert!(allowed("p-allowed"));
        assert!(!play_now(&msg("p-allowed", "remote.start")));
        assert!(!play_now(&msg("p-allowed", "gamepad.theme")));
        // remote.stop: the app hears it, and the phone is no longer allowed
        assert!(!play_now(&msg("p-allowed", "remote.stop")));
        assert!(!allowed("p-allowed"));
    }
}
