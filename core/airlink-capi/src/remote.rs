//! A paired phone as this computer's touchpad, presenter or gamepad: its `remote.*` and
//! `gamepad.*` messages played on airlink-vinput's virtual devices (one set a phone), and the
//! gamepad's rumble back to it (`gamepad.rumble`). The app decides which phones may (it passes
//! their messages on only then).

#[cfg(not(target_os = "android"))]
mod imp {
    use std::collections::HashMap;
    use std::sync::Mutex;

    use airlink_vinput::{Button, Gamepad, Motion, PadState, Pointer, Touch};
    use serde_json::{Value, json};

    #[derive(Default)]
    struct Devices {
        pointer: Option<Pointer>,
        gamepad: Option<Gamepad>,
    }

    static PEERS: Mutex<Option<HashMap<String, Devices>>> = Mutex::new(None);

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
        let v: Value = serde_json::from_str(body).unwrap_or(Value::Null);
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
                    lx: u8_of(&v, "lx", 128),
                    ly: u8_of(&v, "ly", 128),
                    rx: u8_of(&v, "rx", 128),
                    ry: u8_of(&v, "ry", 128),
                    l2: u8_of(&v, "l2", 0),
                    r2: u8_of(&v, "r2", 0),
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
                if let Some(pad) = d.gamepad.as_mut()
                    && let Some(r) = pad.rumble()
                {
                    out.push(json!({ "peer": peer, "kind": "gamepad.rumble", "body": { "strong": r.strong, "weak": r.weak } }));
                }
            }
        }
        Value::Array(out)
    }

    pub fn stop_all() {
        *PEERS.lock().unwrap() = None;
    }

    pub fn available() -> Value {
        json!({ "pointer": true, "gamepad": airlink_vinput::gamepad_available().err().unwrap_or_default() })
    }
}

#[cfg(target_os = "android")]
mod imp {
    use serde_json::{Value, json};
    pub fn message(_: &str, _: &str, _: &str) -> Result<(), String> {
        Err("unsupported".into())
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
