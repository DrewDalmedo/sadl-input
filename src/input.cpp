#include "input/input.h"

#include <cmath>
#include <initializer_list>

namespace input {
namespace {

constexpr float axis_max = 32767.0f;
constexpr float trigger_threshold = 0.35f;
constexpr float nav_threshold = 0.55f;   // left stick tilt that counts as a menu direction
constexpr float tap_slop_dp = 12.0f;     // a finger that moved further is a drag, not a tap
constexpr Uint64 tap_max_ns = 400'000'000ull;
constexpr float mouse_switch_px = 3.0f;  // mouse motion that takes over from another device

float len(Vec v) { return std::sqrt(v.x * v.x + v.y * v.y); }
Vec sub(Vec a, Vec b) { return {a.x - b.x, a.y - b.y}; }
Vec scale(Vec v, float s) { return {v.x * s, v.y * s}; }
float dist(Vec a, Vec b) { return len(sub(a, b)); }

Vec normalized(Vec v)
{
    const float l = len(v);
    return l > 1e-6f ? scale(v, 1.0f / l) : Vec{};
}

std::uint16_t bit(Action a) { return Frame::bit(a); }

// A radial dead zone with a response curve: tilt below dead_zone is zero,
// tilt above outer is full, and the range between is remapped and curved.
Vec shape_stick(Vec raw, const StickSettings &s)
{
    const float l = len(raw);
    if (l <= s.dead_zone || l < 1e-6f) {
        return {};
    }
    float t = (l - s.dead_zone) / (s.outer - s.dead_zone);
    t = t > 1.0f ? 1.0f : t;
    t = std::pow(t, s.curve);
    return scale(raw, t / l);
}

const char *pad_label(SDL_Gamepad *pad, SDL_GamepadButton b)
{
    if (pad != nullptr) {
        switch (SDL_GetGamepadButtonLabel(pad, b)) {
        case SDL_GAMEPAD_BUTTON_LABEL_A: return "A";
        case SDL_GAMEPAD_BUTTON_LABEL_B: return "B";
        case SDL_GAMEPAD_BUTTON_LABEL_X: return "X";
        case SDL_GAMEPAD_BUTTON_LABEL_Y: return "Y";
        case SDL_GAMEPAD_BUTTON_LABEL_CROSS: return "Cross";
        case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE: return "Circle";
        case SDL_GAMEPAD_BUTTON_LABEL_SQUARE: return "Square";
        case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE: return "Triangle";
        default: break;
        }
    }
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return "A";
    case SDL_GAMEPAD_BUTTON_EAST: return "B";
    case SDL_GAMEPAD_BUTTON_WEST: return "X";
    case SDL_GAMEPAD_BUTTON_NORTH: return "Y";
    case SDL_GAMEPAD_BUTTON_BACK: return "Back";
    case SDL_GAMEPAD_BUTTON_START: return "Start";
    case SDL_GAMEPAD_BUTTON_GUIDE: return "Guide";
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "LB";
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "RB";
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "LS";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "RS";
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return "Up";
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "Down";
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "Left";
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "Right";
    default: return "?";
    }
}

const char *mouse_label(std::uint8_t b)
{
    switch (b) {
    case SDL_BUTTON_LEFT: return "Left click";
    case SDL_BUTTON_RIGHT: return "Right click";
    case SDL_BUTTON_MIDDLE: return "Middle click";
    default: return "Mouse";
    }
}

} // namespace

Bindings Bindings::defaults()
{
    Bindings b;
    auto key = [&](Action a, int slot, SDL_Scancode sc) { b.keys[static_cast<int>(a)][slot] = sc; };
    auto pad = [&](Action a, int slot, PadInput::Kind kind, int code) {
        b.pad[static_cast<int>(a)][slot] = PadInput{kind, code};
    };
    using K = PadInput::Kind;

    key(Action::Dash, 0, SDL_SCANCODE_SPACE);
    key(Action::Dash, 1, SDL_SCANCODE_LSHIFT);
    key(Action::Pause, 0, SDL_SCANCODE_ESCAPE);
    key(Action::Pause, 1, SDL_SCANCODE_P);
    key(Action::Confirm, 0, SDL_SCANCODE_RETURN);
    key(Action::Confirm, 1, SDL_SCANCODE_KP_ENTER);
    key(Action::Confirm, 2, SDL_SCANCODE_SPACE);
    key(Action::Back, 0, SDL_SCANCODE_ESCAPE);
    key(Action::Back, 1, SDL_SCANCODE_BACKSPACE);
    key(Action::Up, 0, SDL_SCANCODE_UP);
    key(Action::Up, 1, SDL_SCANCODE_W);
    key(Action::Down, 0, SDL_SCANCODE_DOWN);
    key(Action::Down, 1, SDL_SCANCODE_S);
    key(Action::Left, 0, SDL_SCANCODE_LEFT);
    key(Action::Left, 1, SDL_SCANCODE_A);
    key(Action::Right, 0, SDL_SCANCODE_RIGHT);
    key(Action::Right, 1, SDL_SCANCODE_D);

    b.mouse[static_cast<int>(Action::Dash)] = SDL_BUTTON_RIGHT;

    pad(Action::Dash, 0, K::Button, SDL_GAMEPAD_BUTTON_SOUTH);
    pad(Action::Dash, 1, K::Trigger, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    pad(Action::Pause, 0, K::Button, SDL_GAMEPAD_BUTTON_START);
    pad(Action::Confirm, 0, K::Button, SDL_GAMEPAD_BUTTON_SOUTH);
    pad(Action::Back, 0, K::Button, SDL_GAMEPAD_BUTTON_EAST);
    pad(Action::Up, 0, K::Button, SDL_GAMEPAD_BUTTON_DPAD_UP);
    pad(Action::Down, 0, K::Button, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    pad(Action::Left, 0, K::Button, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    pad(Action::Right, 0, K::Button, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    return b;
}

System::System() = default;

System::~System()
{
    if (pad_ != nullptr) {
        SDL_CloseGamepad(pad_);
    }
}

void System::set_hints()
{
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
}

void System::set_view(const View &view)
{
    view_ = view;
    update_layout();
}

void System::update_layout()
{
    const float dp = view_.px_per_dp;
    SDL_FRect s = view_.safe;
    if (s.w <= 0.0f || s.h <= 0.0f) {
        s = {0.0f, 0.0f, view_.width, view_.height};
    }
    const float margin = 20.0f * dp;
    layout_.dash_radius = 40.0f * dp;
    layout_.dash_centre = {s.x + s.w - margin - layout_.dash_radius,
                           s.y + s.h - margin - layout_.dash_radius};
    layout_.pause_radius = 24.0f * dp; // a 48 dp target
    layout_.pause_centre = {s.x + s.w - 12.0f * dp - layout_.pause_radius,
                            s.y + 12.0f * dp + layout_.pause_radius};
    layout_.stick_radius = 56.0f * dp;
}

void System::open_gamepad(SDL_JoystickID id)
{
    if (pad_ != nullptr) {
        return; // one gamepad at a time; the first connected stays in use
    }
    pad_ = SDL_OpenGamepad(id);
    if (pad_ == nullptr) {
        SDL_Log("input: could not open gamepad %u: %s", static_cast<unsigned>(id), SDL_GetError());
        return;
    }
    pad_id_ = id;
    SDL_Log("input: gamepad connected: %s", SDL_GetGamepadName(pad_));
}

void System::close_gamepad(SDL_JoystickID id)
{
    if (pad_ == nullptr || id != pad_id_) {
        return;
    }
    SDL_Log("input: gamepad disconnected: %s", SDL_GetGamepadName(pad_));
    SDL_CloseGamepad(pad_);
    pad_ = nullptr;
    pad_id_ = 0;
    if (device_ == Device::Gamepad) {
        gamepad_lost_ = true;
    }
    // Another gamepad that is still connected takes over.
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    if (ids != nullptr) {
        if (count > 0) {
            open_gamepad(ids[0]);
        }
        SDL_free(ids);
    }
}

const char *System::gamepad_name() const
{
    return pad_ != nullptr ? SDL_GetGamepadName(pad_) : nullptr;
}

void System::switch_to(Device d)
{
    if (device_ == d) {
        return;
    }
    // Buttons held on the device being left should not stay held.
    if (device_ == Device::Touch) {
        for (Finger &f : fingers_) {
            f = Finger{};
        }
    }
    device_ = d;
}

int System::touch_finger_slot(SDL_FingerID id) const
{
    for (int i = 0; i < max_fingers; ++i) {
        if (fingers_[i].used && fingers_[i].id == id) {
            return i;
        }
    }
    return -1;
}

void System::begin_capture(Action action, int slot)
{
    capture_action_ = static_cast<int>(action);
    capture_slot_ = slot < 0 ? 0 : (slot >= Bindings::slots ? Bindings::slots - 1 : slot);
    capture_ = {};
    capture_.action = action;
}

void System::cancel_capture()
{
    if (capturing()) {
        capture_.cancelled = true;
        finish_capture(device_);
    }
}

void System::finish_capture(Device device)
{
    capture_.done = true;
    capture_.device = device;
    capture_action_ = -1;
    // Whatever is down now (the press that was just bound included) stays
    // quiet until it is let go.
    swallow_ |= held_mask();
}

void System::bind_pad(PadInput input)
{
    PadInput *pads = bindings.pad[capture_action_];
    for (int i = 0; i < Bindings::slots; ++i) {
        if (pads[i].kind == input.kind && pads[i].code == input.code) {
            pads[i] = {};
        }
    }
    pads[capture_slot_] = input;
    finish_capture(Device::Gamepad);
}

void System::handle_event(const SDL_Event &e)
{
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN: {
        if (e.key.scancode < SDL_SCANCODE_COUNT) {
            keys_[e.key.scancode] = true;
        }
        if (e.key.repeat) {
            break;
        }
        switch_to(Device::KeyboardMouse);
        if (capturing()) {
            if (e.key.scancode == SDL_SCANCODE_ESCAPE) {
                capture_.cancelled = true;
            } else if (e.key.scancode < SDL_SCANCODE_COUNT) {
                SDL_Scancode *keys = bindings.keys[capture_action_];
                for (int i = 0; i < Bindings::slots; ++i) {
                    if (keys[i] == e.key.scancode) {
                        keys[i] = SDL_SCANCODE_UNKNOWN;
                    }
                }
                keys[capture_slot_] = e.key.scancode;
            }
            finish_capture(Device::KeyboardMouse);
            break;
        }
        if (e.key.scancode == SDL_SCANCODE_TAB) {
            // Tab and Shift+Tab move through menus.
            event_pressed_ |= (e.key.mod & SDL_KMOD_SHIFT) ? bit(Action::Up) : bit(Action::Down);
        }
        for (int a = 0; a < action_count; ++a) {
            for (SDL_Scancode sc : bindings.keys[a]) {
                if (sc != SDL_SCANCODE_UNKNOWN && sc == e.key.scancode) {
                    event_pressed_ |= static_cast<std::uint16_t>(1u << a);
                }
            }
        }
        break;
    }
    case SDL_EVENT_KEY_UP:
        if (e.key.scancode < SDL_SCANCODE_COUNT) {
            keys_[e.key.scancode] = false;
        }
        break;

    case SDL_EVENT_MOUSE_MOTION: {
        if (e.motion.which == SDL_TOUCH_MOUSEID) {
            break;
        }
        const Vec p{e.motion.x, e.motion.y};
        if (device_ != Device::KeyboardMouse) {
            // Small jitters (a desk knock) do not take over from a pad or a finger.
            if (std::fabs(e.motion.xrel) + std::fabs(e.motion.yrel) < mouse_switch_px) {
                mouse_ = p;
                mouse_known_ = true;
                break;
            }
            switch_to(Device::KeyboardMouse);
        }
        mouse_ = p;
        mouse_known_ = true;
        pointer_moved_ = true;
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e.button.which == SDL_TOUCH_MOUSEID) {
            break;
        }
        switch_to(Device::KeyboardMouse);
        mouse_ = {e.button.x, e.button.y};
        mouse_known_ = true;
        mouse_buttons_ |= SDL_BUTTON_MASK(e.button.button);
        if (capturing()) {
            bindings.mouse[capture_action_] = e.button.button;
            swallow_click_ = e.button.button;
            finish_capture(Device::KeyboardMouse);
            break;
        }
        for (int a = 0; a < action_count; ++a) {
            if (bindings.mouse[a] != 0 && bindings.mouse[a] == e.button.button) {
                event_pressed_ |= static_cast<std::uint16_t>(1u << a);
            }
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.which == SDL_TOUCH_MOUSEID) {
            break;
        }
        mouse_buttons_ &= ~SDL_BUTTON_MASK(e.button.button);
        if (e.button.button == swallow_click_) {
            swallow_click_ = 0;
        } else if (e.button.button == SDL_BUTTON_LEFT) {
            pointer_clicked_ = true;
            click_pos_ = {e.button.x, e.button.y};
        }
        break;

    case SDL_EVENT_GAMEPAD_ADDED:
        open_gamepad(e.gdevice.which);
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        close_gamepad(e.gdevice.which);
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (pad_ != nullptr && e.gbutton.which == pad_id_) {
            switch_to(Device::Gamepad);
            if (capturing()) {
                bind_pad({PadInput::Kind::Button, e.gbutton.button});
                break;
            }
            for (int a = 0; a < action_count; ++a) {
                for (const PadInput &p : bindings.pad[a]) {
                    if (p.kind == PadInput::Kind::Button && p.code == e.gbutton.button) {
                        event_pressed_ |= static_cast<std::uint16_t>(1u << a);
                    }
                }
            }
        }
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (pad_ != nullptr && e.gaxis.which == pad_id_) {
            const float v = std::fabs(static_cast<float>(e.gaxis.value) / axis_max);
            const bool trigger = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ||
                                 e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
            if (v > (trigger ? trigger_threshold : settings.move_stick.dead_zone + 0.15f)) {
                switch_to(Device::Gamepad);
                if (trigger && capturing()) {
                    bind_pad({PadInput::Kind::Trigger, e.gaxis.axis});
                }
            }
        }
        break;

    case SDL_EVENT_FINGER_DOWN: {
        switch_to(Device::Touch);
        int slot = -1;
        for (int i = 0; i < max_fingers; ++i) {
            if (!fingers_[i].used) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            break;
        }
        Finger &f = fingers_[slot];
        f = Finger{};
        f.used = true;
        f.id = e.tfinger.fingerID;
        f.start = f.pos = {e.tfinger.x, e.tfinger.y};
        f.down_ns = e.tfinger.timestamp;

        bool stick_taken = false;
        for (const Finger &o : fingers_) {
            if (&o != &f && o.used && o.role == Finger::Role::Stick) {
                stick_taken = true;
            }
        }
        if (dist(f.pos, layout_.pause_centre) <= layout_.pause_radius * 1.2f) {
            f.role = Finger::Role::Pause;
            event_pressed_ |= bit(Action::Pause);
        } else if (dist(f.pos, layout_.dash_centre) <= layout_.dash_radius * 1.25f) {
            f.role = Finger::Role::Dash;
            event_pressed_ |= bit(Action::Dash);
        } else if (f.pos.x < view_.width * 0.5f && !stick_taken) {
            f.role = Finger::Role::Stick;
        }
        break;
    }
    case SDL_EVENT_FINGER_MOTION: {
        const int slot = touch_finger_slot(e.tfinger.fingerID);
        if (slot >= 0) {
            fingers_[slot].pos = {e.tfinger.x, e.tfinger.y};
        }
        break;
    }
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED: {
        const int slot = touch_finger_slot(e.tfinger.fingerID);
        if (slot >= 0) {
            Finger &f = fingers_[slot];
            const Vec p{e.tfinger.x, e.tfinger.y};
            // The pause and dash buttons are buttons, never menu taps.
            const bool on_button = f.role == Finger::Role::Pause || f.role == Finger::Role::Dash;
            const bool tap = e.type == SDL_EVENT_FINGER_UP && !on_button &&
                             dist(p, f.start) <= tap_slop_dp * view_.px_per_dp &&
                             e.tfinger.timestamp - f.down_ns <= tap_max_ns;
            if (tap) {
                pointer_clicked_ = true;
                click_pos_ = p;
            }
            f = Finger{};
        }
        break;
    }

    case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_WILL_ENTER_BACKGROUND:
        focus_lost_ = true;
        for (bool &k : keys_) {
            k = false;
        }
        mouse_buttons_ = 0;
        for (Finger &f : fingers_) {
            f = Finger{};
        }
        break;
    default:
        break;
    }
}

Vec System::pad_stick(SDL_GamepadAxis ax, SDL_GamepadAxis ay, const StickSettings &s) const
{
    if (pad_ == nullptr) {
        return {};
    }
    const Vec raw{static_cast<float>(SDL_GetGamepadAxis(pad_, ax)) / axis_max,
                  static_cast<float>(SDL_GetGamepadAxis(pad_, ay)) / axis_max};
    return shape_stick(raw, s);
}

bool System::pad_input_down(const PadInput &p) const
{
    if (pad_ == nullptr) {
        return false;
    }
    switch (p.kind) {
    case PadInput::Kind::Button:
        return SDL_GetGamepadButton(pad_, static_cast<SDL_GamepadButton>(p.code));
    case PadInput::Kind::Trigger:
        return static_cast<float>(SDL_GetGamepadAxis(pad_, static_cast<SDL_GamepadAxis>(p.code))) /
                   axis_max >
               trigger_threshold;
    case PadInput::Kind::None:
        break;
    }
    return false;
}

std::uint16_t System::held_mask() const
{
    std::uint16_t held = 0;
    for (int a = 0; a < action_count; ++a) {
        bool down = false;
        for (SDL_Scancode sc : bindings.keys[a]) {
            down = down || (sc != SDL_SCANCODE_UNKNOWN && keys_[sc]);
        }
        if (bindings.mouse[a] != 0) {
            down = down || (mouse_buttons_ & SDL_BUTTON_MASK(bindings.mouse[a])) != 0;
        }
        for (const PadInput &p : bindings.pad[a]) {
            down = down || pad_input_down(p);
        }
        if (down) {
            held |= static_cast<std::uint16_t>(1u << a);
        }
    }
    // The left stick navigates menus too.
    if (pad_ != nullptr) {
        const float x = static_cast<float>(SDL_GetGamepadAxis(pad_, SDL_GAMEPAD_AXIS_LEFTX)) / axis_max;
        const float y = static_cast<float>(SDL_GetGamepadAxis(pad_, SDL_GAMEPAD_AXIS_LEFTY)) / axis_max;
        if (y < -nav_threshold) held |= bit(Action::Up);
        if (y > nav_threshold) held |= bit(Action::Down);
        if (x < -nav_threshold) held |= bit(Action::Left);
        if (x > nav_threshold) held |= bit(Action::Right);
    }
    for (const Finger &f : fingers_) {
        if (f.used && f.role == Finger::Role::Dash) held |= bit(Action::Dash);
        if (f.used && f.role == Finger::Role::Pause) held |= bit(Action::Pause);
    }
    return held;
}

TouchStick System::touch_stick() const
{
    TouchStick s;
    for (const Finger &f : fingers_) {
        if (f.used && f.role == Finger::Role::Stick) {
            s.active = true;
            s.origin = f.start;
            Vec d = sub(f.pos, f.start);
            const float l = len(d);
            if (l > layout_.stick_radius && l > 0.0f) {
                d = scale(d, layout_.stick_radius / l);
            }
            s.knob = {f.start.x + d.x, f.start.y + d.y};
        }
    }
    return s;
}

bool System::touch_dash_down() const
{
    for (const Finger &f : fingers_) {
        if (f.used && f.role == Finger::Role::Dash) {
            return true;
        }
    }
    return false;
}

AimMode System::aim_mode() const
{
    switch (device_) {
    case Device::Gamepad:
        return settings.manual_aim_gamepad && aim_rest_ < settings.aim_rest_seconds ? AimMode::Manual
                                                                                    : AimMode::Auto;
    case Device::KeyboardMouse:
        return settings.manual_aim_mouse && mouse_known_ ? AimMode::Manual : AimMode::Auto;
    case Device::Touch:
        break;
    }
    return AimMode::Auto;
}

Frame System::poll(float dt)
{
    Frame f;
    f.device = device_;

    // Movement: every device adds in, so a key and a stick never fight; the
    // result is capped at length 1.
    Vec move{};
    auto key = [&](SDL_Scancode a, SDL_Scancode b) { return keys_[a] || keys_[b]; };
    if (key(SDL_SCANCODE_A, SDL_SCANCODE_LEFT)) move.x -= 1.0f;
    if (key(SDL_SCANCODE_D, SDL_SCANCODE_RIGHT)) move.x += 1.0f;
    if (key(SDL_SCANCODE_W, SDL_SCANCODE_UP)) move.y -= 1.0f;
    if (key(SDL_SCANCODE_S, SDL_SCANCODE_DOWN)) move.y += 1.0f;
    move = normalized(move);
    if (pad_ != nullptr) {
        const Vec s = pad_stick(SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, settings.move_stick);
        move.x += s.x;
        move.y += s.y;
        Vec d{};
        if (SDL_GetGamepadButton(pad_, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) d.x -= 1.0f;
        if (SDL_GetGamepadButton(pad_, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) d.x += 1.0f;
        if (SDL_GetGamepadButton(pad_, SDL_GAMEPAD_BUTTON_DPAD_UP)) d.y -= 1.0f;
        if (SDL_GetGamepadButton(pad_, SDL_GAMEPAD_BUTTON_DPAD_DOWN)) d.y += 1.0f;
        d = normalized(d);
        move.x += d.x;
        move.y += d.y;
    }
    const TouchStick ts = touch_stick();
    if (ts.active && layout_.stick_radius > 0.0f) {
        const Vec d = sub(ts.knob, ts.origin);
        // The touch stick gets a small dead zone of its own, then is linear.
        const Vec raw = scale(d, 1.0f / layout_.stick_radius);
        const Vec shaped = shape_stick(raw, StickSettings{0.12f, 0.9f, 1.0f});
        move.x += shaped.x;
        move.y += shaped.y;
    }
    const float ml = len(move);
    f.move = ml > 1.0f ? scale(move, 1.0f / ml) : move;

    // Aim.
    if (pad_ != nullptr && settings.manual_aim_gamepad) {
        const Vec s = pad_stick(SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, settings.aim_stick);
        if (len(s) > 0.0f) {
            last_pad_aim_ = normalized(s);
            aim_rest_ = 0.0f;
            switch_to(Device::Gamepad);
            f.device = device_;
        } else {
            aim_rest_ += dt;
        }
    }
    f.aim_mode = aim_mode();
    if (f.aim_mode == AimMode::Manual) {
        if (device_ == Device::Gamepad) {
            f.aim = last_pad_aim_;
        } else {
            f.aim = normalized(sub(mouse_, aim_origin_));
            if (len(f.aim) == 0.0f) {
                f.aim_mode = AimMode::Auto;
            }
        }
    }

    // Buttons.
    std::uint16_t held = held_mask();
    swallow_ &= held;
    held = static_cast<std::uint16_t>(held & ~swallow_);
    f.held = held;
    f.pressed = static_cast<std::uint16_t>((held & ~prev_held_) | event_pressed_);
    f.released = static_cast<std::uint16_t>(prev_held_ & ~held);

    // Menu directions repeat while held.
    for (Action a : {Action::Up, Action::Down, Action::Left, Action::Right}) {
        const int i = static_cast<int>(a);
        if (f.hit(a)) {
            repeat_timer_[i] = settings.repeat_delay;
        } else if (f.down(a)) {
            repeat_timer_[i] -= dt;
            if (repeat_timer_[i] <= 0.0f) {
                f.pressed |= bit(a);
                repeat_timer_[i] += settings.repeat_interval;
            }
        }
    }
    prev_held_ = held;
    event_pressed_ = 0;

    // Pointer.
    if (device_ == Device::KeyboardMouse && mouse_known_) {
        f.pointer_valid = true;
        f.pointer = mouse_;
    }
    f.pointer_moved = pointer_moved_;
    if (pointer_clicked_) {
        f.pointer_valid = true;
        f.pointer_clicked = true;
        f.pointer = click_pos_;
    }
    pointer_moved_ = false;
    pointer_clicked_ = false;

    f.gamepad_lost = gamepad_lost_;
    f.focus_lost = focus_lost_;
    gamepad_lost_ = false;
    focus_lost_ = false;
    return f;
}

const char *System::prompt(Action action) const
{
    return prompt(action, device_);
}

const char *System::prompt(Action action, Device device) const
{
    const int a = static_cast<int>(action);
    switch (device) {
    case Device::KeyboardMouse: {
        const SDL_Scancode sc = bindings.keys[a][0];
        if (sc != SDL_SCANCODE_UNKNOWN) {
            // The key this layout prints for the scancode: Z on a French keyboard for
            // the key that is W on an American one.
            const SDL_Keycode k = SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false);
            const char *name = SDL_GetKeyName(k);
            if (name != nullptr && name[0] != '\0') {
                char *buf = prompt_buf_[prompt_next_];
                prompt_next_ = (prompt_next_ + 1) % 4;
                SDL_strlcpy(buf, name, sizeof prompt_buf_[0]);
                return buf;
            }
        }
        if (bindings.mouse[a] != 0) {
            return mouse_label(bindings.mouse[a]);
        }
        return "?";
    }
    case Device::Gamepad: {
        const PadInput &p = bindings.pad[a][0];
        if (p.kind == PadInput::Kind::Button) {
            return pad_label(pad_, static_cast<SDL_GamepadButton>(p.code));
        }
        if (p.kind == PadInput::Kind::Trigger) {
            return p.code == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER ? "RT" : "LT";
        }
        return "?";
    }
    case Device::Touch:
        return "Tap";
    }
    return "?";
}

const char *System::move_prompt() const
{
    switch (device_) {
    case Device::KeyboardMouse: {
        // The four letters this layout prints where WASD sits on a US keyboard.
        char *buf = prompt_buf_[prompt_next_];
        prompt_next_ = (prompt_next_ + 1) % 4;
        int n = 0;
        for (SDL_Scancode sc : {SDL_SCANCODE_W, SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D}) {
            const char *name = SDL_GetKeyName(SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false));
            if (name != nullptr && name[0] != '\0' && name[1] == '\0' && n < 60) {
                buf[n++] = name[0];
            }
        }
        buf[n] = '\0';
        return n == 4 ? buf : "WASD";
    }
    case Device::Gamepad: return "Left stick";
    case Device::Touch: return "Drag";
    }
    return "?";
}

void System::rumble(float low, float high, int ms)
{
    if (pad_ == nullptr || device_ != Device::Gamepad) {
        return;
    }
    auto to16 = [](float v) {
        v = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
        return static_cast<Uint16>(v * 65535.0f);
    };
    SDL_RumbleGamepad(pad_, to16(low), to16(high), static_cast<Uint32>(ms));
}

} // namespace input
