#pragma once

// The phone as a computer's touchpad and gamepad: its touches turned into the messages the
// computer plays (remote.* and gamepad.*). The screens (ui_remote.cpp) feed them pointer events.

#include <kompoz/kompoz.hpp>

#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "app_icons.hpp"
#include "gamepad_art.hpp"
#include "app_state.hpp"

namespace airlink {

inline int64_t remoteNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ---- Touchpad ---------------------------------------------------------------------------------
// One finger moves the pointer (faster when it moves faster); a tap clicks, a two-finger tap
// right-clicks; a tap and then a press drags (the left button held while the finger moves); two
// fingers scroll, the page following them.
class TouchpadInput {
public:
    explicit TouchpadInput(App app) : app_(std::move(app)) {}

    void feed(const kompoz::PointerEvent& e, float density) {
        const int64_t now = remoteNowMs();
        int down = 0;
        for (const auto& c : e.changes)
            if (c.pressed) ++down;
        if (e.type == kompoz::PointerEventType::Press) {
            if (fingers_ == 0) {
                gestureStart_ = now;
                moved_ = 0;
                maxFingers_ = 0;
                // A press soon after a tap: a drag.
                if (now - lastTap_ < 280 && !dragging_) {
                    dragging_ = true;
                    app_.remoteSend("remote.button", "{\"button\":\"left\",\"down\":true}");
                }
            }
        }
        fingers_ = down;
        maxFingers_ = std::max(maxFingers_, down);
        if (e.type == kompoz::PointerEventType::Move) {
            float dx = 0, dy = 0;
            int n = 0;
            for (const auto& c : e.changes) {
                if (!c.pressed || !c.previousPressed) continue;
                dx += c.position.x - c.previousPosition.x;
                dy += c.position.y - c.previousPosition.y;
                ++n;
            }
            if (n > 0) {
                dx /= float(n) * density;
                dy /= float(n) * density;
                moved_ += std::fabs(dx) + std::fabs(dy);
                if (down >= 2) {
                    // (120 a notch; the page follows the fingers)
                    scrollX_ += -dx * 6.f;
                    scrollY_ += -dy * 6.f;
                    int sx = int(scrollX_), sy = int(scrollY_);
                    if (sx != 0 || sy != 0) {
                        scrollX_ -= float(sx);
                        scrollY_ -= float(sy);
                        app_.remoteSend("remote.scroll", "{\"dx\":" + std::to_string(sx) + ",\"dy\":" + std::to_string(sy) + "}");
                    }
                } else {
                    float speed = std::sqrt(dx * dx + dy * dy);
                    float gain = 1.4f + std::min(speed / 6.f, 2.5f);
                    restX_ += dx * gain;
                    restY_ += dy * gain;
                    int mx = int(restX_), my = int(restY_);
                    if (mx != 0 || my != 0) {
                        restX_ -= float(mx);
                        restY_ -= float(my);
                        app_.remoteSend("remote.move", "{\"dx\":" + std::to_string(mx) + ",\"dy\":" + std::to_string(my) + "}");
                    }
                }
            }
        }
        if ((e.type == kompoz::PointerEventType::Release || e.type == kompoz::PointerEventType::Cancel) && down == 0) {
            bool tap = now - gestureStart_ < 260 && moved_ < 8.f && e.type == kompoz::PointerEventType::Release;
            if (dragging_) {
                dragging_ = false;
                app_.remoteSend("remote.button", "{\"button\":\"left\",\"down\":false}");
                lastTap_ = 0;
            } else if (tap) {
                app_.remoteSend("remote.click", maxFingers_ >= 2 ? "{\"button\":\"right\"}" : "{\"button\":\"left\"}");
                lastTap_ = maxFingers_ >= 2 ? 0 : now;
            }
            fingers_ = 0;
        }
    }

private:
    App app_;
    int fingers_ = 0, maxFingers_ = 0;
    int64_t gestureStart_ = 0, lastTap_ = 0;
    float moved_ = 0, restX_ = 0, restY_ = 0, scrollX_ = 0, scrollY_ = 0;
    bool dragging_ = false;
};

inline std::shared_ptr<TouchpadInput> newTouchpad(const App& app) { return std::make_shared<TouchpadInput>(app); }
inline void touchpadFeed(const std::shared_ptr<TouchpadInput>& t, const kompoz::PointerEvent& e, float density) { t->feed(e, density); }

// ---- Gamepad ----------------------------------------------------------------------------------
// The DualSense's layout across a phone held sideways: L1/L2 and R1/R2 at the top corners, the
// d-pad and the face buttons high on each side, the sticks low between, the touchpad in the
// middle with Create and Options beside it and the PS button under it. Each finger keeps the
// control it went down on (a stick follows it, the d-pad turns with it; a quick second tap on a
// stick is L3/R3 while it stays).

enum class PadKind { Button, Stick, Dpad, Touchpad };

// A control as drawn (dp from the surface's top left), and whether it is held.
struct PadControl {
    std::string id;
    std::string label;
    PadKind kind = PadKind::Button;
    float x = 0, y = 0, w = 0, h = 0;  // its box
    bool round = true;
    bool pressed = false;
    float knobX = 0, knobY = 0;  // a stick's knob, -1..1
    uint32_t bit = 0;
    bool operator==(const PadControl&) const = default;
};

class GamepadInput {
public:
    explicit GamepadInput(App app) : app_(std::move(app)), version_(kompoz::mutableStateOf(0)) {}

    // The controls for a surface this size (dp); read while composing (they change as pressed).
    std::vector<PadControl> controls(float w, float h) {
        (void)version_.get();
        if (w != w_ || h != h_) layout(w, h);
        return controls_;
    }

    void feed(const kompoz::PointerEvent& e, float density) {
        for (const auto& c : e.changes) {
            float x = c.position.x / density, y = c.position.y / density;
            bool wasHeld = owners_.count(c.id) > 0;
            // (a finger is the control's it came down on, to the end: one that came down on none
            // never takes one sliding over it, as a stick's or the touchpad's would jump)
            if (c.pressed && !wasHeld) press(c.id, x, y);
            else if (c.pressed && wasHeld) move(c.id, x, y);
            else if (!c.pressed && wasHeld) release(c.id);
        }
        if (e.type == kompoz::PointerEventType::Cancel)
            for (auto it = owners_.begin(); it != owners_.end();) release((it++)->first);
        send();
    }

private:
    void layout(float w, float h) {
        w_ = w;
        h_ = h;
        controls_.clear();
        auto add = [&](std::string id, std::string label, PadKind kind, float cx, float cy, float bw, float bh, bool round, uint32_t bit) {
            controls_.push_back(PadControl{.id = std::move(id), .label = std::move(label), .kind = kind, .x = cx - bw / 2, .y = cy - bh / 2,
                                           .w = bw, .h = bh, .round = round, .bit = bit});
        };
        // (from a DualSense seen from the front, its width across the screen's)
        float face = std::min(w * 0.064f, h * 0.15f), gap = face * 1.08f;
        add("l2", "L2", PadKind::Button, w * 0.095f, h * 0.075f, w * 0.15f, h * 0.10f, false, PadBits::L2);
        add("l1", "L1", PadKind::Button, w * 0.095f, h * 0.19f, w * 0.15f, h * 0.09f, false, PadBits::L1);
        add("r2", "R2", PadKind::Button, w * 0.905f, h * 0.075f, w * 0.15f, h * 0.10f, false, PadBits::R2);
        add("r1", "R1", PadKind::Button, w * 0.905f, h * 0.19f, w * 0.15f, h * 0.09f, false, PadBits::R1);
        add("dpad", "", PadKind::Dpad, w * 0.14f, h * 0.50f, face * 3.1f, face * 3.1f, false, 0);
        float fx = w * 0.86f, fy = h * 0.50f;
        add("triangle", "△", PadKind::Button, fx, fy - gap, face, face, true, PadBits::TRIANGLE);
        add("circle", "○", PadKind::Button, fx + gap, fy, face, face, true, PadBits::CIRCLE);
        add("cross", "✕", PadKind::Button, fx, fy + gap, face, face, true, PadBits::CROSS);
        add("square", "□", PadKind::Button, fx - gap, fy, face, face, true, PadBits::SQUARE);
        float stick = std::min(w * 0.18f, h * 0.40f);
        add("left", "L3", PadKind::Stick, w * 0.30f, h * 0.76f, stick, stick, true, PadBits::L3);
        add("right", "R3", PadKind::Stick, w * 0.70f, h * 0.76f, stick, stick, true, PadBits::R3);
        add("touchpad", "", PadKind::Touchpad, w * 0.5f, h * 0.27f, w * 0.43f, h * 0.46f, false, PadBits::TOUCHPAD);
        add("create", "Create", PadKind::Button, w * 0.235f, h * 0.10f, 58, 26, false, PadBits::CREATE);
        add("options", "Options", PadKind::Button, w * 0.765f, h * 0.10f, 62, 26, false, PadBits::OPTIONS);
        add("ps", "Home", PadKind::Button, w * 0.5f, h * 0.70f, 44, 44, true, PadBits::PS);
    }

    struct PadBits {
        static constexpr uint32_t CROSS = 1 << 0, CIRCLE = 1 << 1, SQUARE = 1 << 2, TRIANGLE = 1 << 3, L1 = 1 << 4, R1 = 1 << 5,
                                  L2 = 1 << 6, R2 = 1 << 7, CREATE = 1 << 8, OPTIONS = 1 << 9, PS = 1 << 10, L3 = 1 << 11,
                                  R3 = 1 << 12, UP = 1 << 13, DOWN = 1 << 14, LEFT = 1 << 15, RIGHT = 1 << 16, TOUCHPAD = 1 << 17;
    };

    PadControl* at(float x, float y) {
        // Sticks and the d-pad reach a little past what is drawn.
        PadControl* best = nullptr;
        float bestDistance = 1e9f;
        for (auto& c : controls_) {
            float slack = c.kind == PadKind::Stick || c.kind == PadKind::Dpad ? 30.f : c.kind == PadKind::Touchpad ? 0.f : 10.f;
            if (x < c.x - slack || x > c.x + c.w + slack || y < c.y - slack || y > c.y + c.h + slack) continue;
            float dx = x - (c.x + c.w / 2), dy = y - (c.y + c.h / 2), d = dx * dx + dy * dy;
            if (d < bestDistance) {
                best = &c;
                bestDistance = d;
            }
        }
        return best;
    }
    PadControl* byId(const std::string& id) {
        for (auto& c : controls_)
            if (c.id == id) return &c;
        return nullptr;
    }

    void press(int64_t pointer, float x, float y) {
        PadControl* c = at(x, y);
        owners_[pointer] = c ? c->id : std::string();  // (on none: held, as nothing's)
        if (!c) return;
        int64_t now = remoteNowMs();
        if (c->kind == PadKind::Stick) {
            c->pressed = now - lastStickTap_[c->id] < 300;  // (a quick second press: L3 / R3)
            lastStickTap_[c->id] = now;
            app_.gamepadHaptic(c->pressed ? 3 : 0);  // (taken: a tick)
        } else if (c->kind != PadKind::Touchpad) {
            c->pressed = true;
            // Felt by its kind: the triggers heavier, the d-pad lighter (its turns are felt in move).
            if (c->kind == PadKind::Button) app_.gamepadHaptic(c->id == "l2" || c->id == "r2" ? 2 : 1);
        } else {
            touchDown_[pointer] = now;
        }
        move(pointer, x, y);
    }

    void move(int64_t pointer, float x, float y) {
        auto owner = owners_.find(pointer);
        if (owner == owners_.end()) return;
        PadControl* c = byId(owner->second);
        if (!c) return;
        float cx = c->x + c->w / 2, cy = c->y + c->h / 2, radius = c->w / 2;
        if (c->kind == PadKind::Stick) {
            float dx = (x - cx) / radius, dy = (y - cy) / radius, len = std::sqrt(dx * dx + dy * dy);
            if (len > 1) dx /= len, dy /= len;
            c->knobX = dx;
            c->knobY = dy;
        } else if (c->kind == PadKind::Dpad) {
            float dx = x - cx, dy = y - cy;
            dpad_ = 0;
            if (std::sqrt(dx * dx + dy * dy) > radius * 0.18f) {
                float angle = std::atan2(dy, dx) * 180.f / 3.14159265f;  // 0 right, 90 down
                if (angle > -67.5f && angle < 67.5f) dpad_ |= PadBits::RIGHT;
                if (angle > 22.5f && angle < 157.5f) dpad_ |= PadBits::DOWN;
                if (angle > 112.5f || angle < -112.5f) dpad_ |= PadBits::LEFT;
                if (angle > -157.5f && angle < -22.5f) dpad_ |= PadBits::UP;
            }
            c->pressed = dpad_ != 0;
            if (dpad_ != 0 && dpad_ != lastDpad_) app_.gamepadHaptic(0);  // (each new direction)
            lastDpad_ = dpad_;
        } else if (c->kind == PadKind::Touchpad) {
            // Only inside it: a finger leaving it is lifted there, and touches again coming back.
            bool inside = x >= c->x && x <= c->x + c->w && y >= c->y && y <= c->y + c->h;
            if (inside) touches_[pointer] = {std::clamp((x - c->x) / c->w, 0.f, 1.f), std::clamp((y - c->y) / c->h, 0.f, 1.f)};
            else {
                touches_.erase(pointer);
                touchDown_[pointer] = 0;  // (no click from it)
            }
            touchChanged_ = true;
        }
        changed_ = true;
    }

    void release(int64_t pointer) {
        auto owner = owners_.find(pointer);
        if (owner == owners_.end()) return;
        PadControl* c = byId(owner->second);
        owners_.erase(owner);
        if (!c) return;
        if (c->kind == PadKind::Stick) {
            c->knobX = c->knobY = 0;
            c->pressed = false;
        } else if (c->kind == PadKind::Dpad) {
            dpad_ = 0;
            lastDpad_ = 0;
            c->pressed = false;
        } else if (c->kind == PadKind::Touchpad) {
            // A quick tap on it: its press (a click).
            if (remoteNowMs() - touchDown_[pointer] < 220) clickUntil_ = remoteNowMs() + 120;
            touches_.erase(pointer);
            touchDown_.erase(pointer);
            touchChanged_ = true;
        } else {
            c->pressed = false;
        }
        changed_ = true;
    }

    static int axis(float v) { return std::clamp(int(std::lround(128 + v * 127)), 0, 255); }

    void send() {
        bool click = remoteNowMs() < clickUntil_;
        if (click != clicking_) {
            clicking_ = click;
            changed_ = true;
        }
        if (!changed_) return;
        changed_ = false;
        uint32_t buttons = dpad_;
        int lx = 128, ly = 128, rx = 128, ry = 128, l2 = 0, r2 = 0;
        for (const auto& c : controls_) {
            if (c.kind == PadKind::Stick && c.id == "left") lx = axis(c.knobX), ly = axis(c.knobY);
            if (c.kind == PadKind::Stick && c.id == "right") rx = axis(c.knobX), ry = axis(c.knobY);
            if (c.pressed && c.kind != PadKind::Dpad) buttons |= c.bit;
        }
        if (clicking_) buttons |= PadBits::TOUCHPAD;
        if (buttons & PadBits::L2) l2 = 255;
        if (buttons & PadBits::R2) r2 = 255;
        char body[160];
        std::snprintf(body, sizeof body, "\"b\":%u,\"lx\":%d,\"ly\":%d,\"rx\":%d,\"ry\":%d,\"l2\":%d,\"r2\":%d", buttons, lx, ly, rx, ry, l2, r2);
        if (body != lastSent_) {
            lastSent_ = body;
            // (numbered: messages may arrive out of order, and the computer drops one older than it has)
            app_.remoteSend("gamepad.state", "{\"s\":" + std::to_string(++stateSeq_) + "," + body + "}");
        }
        if (touchChanged_) {
            touchChanged_ = false;
            std::string t = "{\"t\":[";
            bool first = true;
            for (const auto& [id, p] : touches_) {
                char one[96];
                std::snprintf(one, sizeof one, "%s{\"id\":%lld,\"x\":%.4f,\"y\":%.4f}", first ? "" : ",", (long long)id, p.first, p.second);
                t += one;
                first = false;
            }
            app_.remoteSend("gamepad.touch", t + "],\"s\":" + std::to_string(++touchSeq_) + "}");
        }
        version_.set(version_.peek() + 1);
    }

public:
    // Whether a d-pad direction is held: 0 up, 1 right, 2 down, 3 left.
    bool dpadHeld(int direction) const {
        static constexpr uint32_t bits[] = {PadBits::UP, PadBits::RIGHT, PadBits::DOWN, PadBits::LEFT};
        return direction >= 0 && direction < 4 && (dpad_ & bits[direction]);
    }
    // The touchpad's click ends on its own: looked at now and then by the screen.
    void tick() { send(); }

private:
    App app_;
    kompoz::MutableState<int> version_;
    float w_ = 0, h_ = 0;
    std::vector<PadControl> controls_;
    std::map<int64_t, std::string> owners_;
    std::map<std::string, int64_t> lastStickTap_;
    std::map<int64_t, std::pair<float, float>> touches_;
    std::map<int64_t, int64_t> touchDown_;
    uint32_t dpad_ = 0, lastDpad_ = 0;
    int64_t clickUntil_ = 0;
    bool clicking_ = false, changed_ = false, touchChanged_ = false;
    std::string lastSent_;
    int64_t stateSeq_ = 0, touchSeq_ = 0;  // (each kind counted from 1: the computer takes 1 as a new start)
};

inline std::shared_ptr<GamepadInput> newGamepad(const App& app) { return std::make_shared<GamepadInput>(app); }
inline void gamepadFeed(const std::shared_ptr<GamepadInput>& g, const kompoz::PointerEvent& e, float density) { g->feed(e, density); }
inline std::vector<PadControl> gamepadControls(const std::shared_ptr<GamepadInput>& g, float w, float h) { return g->controls(w, h); }
inline void gamepadTick(const std::shared_ptr<GamepadInput>& g) { g->tick(); }
inline bool dpadHeld(const std::shared_ptr<GamepadInput>& g, int direction) { return g->dpadHeld(direction); }
inline bool isFaceButton(const std::string& id) { return id == "triangle" || id == "circle" || id == "cross" || id == "square" || id == "ps"; }
inline const kompoz::ImageVector& faceIcon(const std::string& id) {
    if (id == "ps") return kompoz::Icons::Filled::Home;  // (the controller's home button: the game's or Steam's menu)
    if (id == "triangle") return AppIcons::PadTriangle;
    if (id == "circle") return AppIcons::PadCircle;
    if (id == "cross") return AppIcons::PadCross;
    return AppIcons::PadSquare;
}
inline std::string dpadArrow(int direction) {
    static const char* const arrows[] = {"▲", "▶", "▼", "◀"};
    return direction >= 0 && direction < 4 ? arrows[direction] : "";
}

}  // namespace airlink
