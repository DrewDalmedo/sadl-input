// input: turns SDL events from a keyboard and mouse, gamepads and touch
// screens into one action frame per simulation tick, so a game never sees a
// device.
//
//     input::System in;                    // once
//     in.handle_event(event);              // for every SDL event, after
//                                          // SDL_ConvertEventToRenderCoordinates
//     in.set_view(view);                   // once a frame: screen size, dp, safe area
//     input::Frame f = in.poll(dt);        // once per tick
//
// Positions are in render pixels: the coordinates SDL_ConvertEventToRenderCoordinates
// gives, which are what the renderer draws in.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>

namespace input {

struct Vec {
    float x = 0.0f;
    float y = 0.0f;
};

// The buttons a game asks about. Move and aim are vectors in the frame.
enum class Action : std::uint8_t {
    Dash,
    Pause,
    Confirm,
    Back,
    Up,    // menu navigation, with repeat while held
    Down,
    Left,
    Right,
    Count
};
constexpr int action_count = static_cast<int>(Action::Count);

// The kind of device that last produced input. It decides the prompts shown,
// whether the mouse cursor and the touch controls are visible, and the aim mode.
enum class Device : std::uint8_t { KeyboardMouse, Gamepad, Touch };

enum class AimMode : std::uint8_t {
    Auto,   // the game picks targets
    Manual  // Frame::aim holds the direction the player chose
};

// One tick's worth of input.
struct Frame {
    Vec move;                   // length 0 to 1
    Vec aim;                    // unit length when aim_mode is Manual, else zero
    AimMode aim_mode = AimMode::Auto;
    Device device = Device::KeyboardMouse;

    std::uint16_t held = 0;     // one bit per Action
    std::uint16_t pressed = 0;  // went down since the last tick (or repeated, for Up/Down/Left/Right)
    std::uint16_t released = 0;

    // The mouse or a finger, for menus.
    bool pointer_valid = false; // a pointer position is known on the current device
    Vec pointer;
    bool pointer_moved = false;   // moved since the last tick
    bool pointer_clicked = false; // clicked or tapped since the last tick, at `pointer`

    bool gamepad_lost = false;  // the gamepad in use was disconnected since the last tick
    bool focus_lost = false;    // the window lost focus or the app went to the background

    bool down(Action a) const { return (held & bit(a)) != 0; }
    bool hit(Action a) const { return (pressed & bit(a)) != 0; }
    bool up(Action a) const { return (released & bit(a)) != 0; }
    static constexpr std::uint16_t bit(Action a)
    {
        return static_cast<std::uint16_t>(1u << static_cast<unsigned>(a));
    }
};

// What a gamepad binding points at: a button, or a trigger used as one.
struct PadInput {
    enum class Kind : std::uint8_t { None, Button, Trigger };
    Kind kind = Kind::None;
    int code = 0; // SDL_GamepadButton, or SDL_GamepadAxis for a trigger
};

// Which device inputs make up each action. Keys are bound by scancode, so a
// binding stays in place on any keyboard layout.
struct Bindings {
    static constexpr int slots = 3;
    SDL_Scancode keys[action_count][slots]{};
    std::uint8_t mouse[action_count]{}; // SDL_BUTTON_LEFT etc., 0 for none
    PadInput pad[action_count][slots]{};

    static Bindings defaults();
};

struct StickSettings {
    float dead_zone = 0.18f; // radial, as a fraction of full tilt
    float outer = 0.95f;     // tilt that counts as full
    float curve = 1.6f;      // response exponent: 1 is linear, above 1 gives finer control near the centre
};

struct Settings {
    bool manual_aim_gamepad = false;
    bool manual_aim_mouse = false;
    StickSettings move_stick{};
    StickSettings aim_stick{0.25f, 0.95f, 1.0f};
    float aim_rest_seconds = 0.5f; // a manual-aim stick at rest this long hands aiming back to auto
    float repeat_delay = 0.40f;    // menu navigation repeat
    float repeat_interval = 0.10f;
};

// Where the on-screen touch controls are, in render pixels.
struct TouchLayout {
    Vec dash_centre;
    float dash_radius = 0.0f;
    Vec pause_centre;
    float pause_radius = 0.0f;
    float stick_radius = 0.0f;   // how far the knob travels from where the thumb landed
};

// The touch stick, for drawing it.
struct TouchStick {
    bool active = false;
    Vec origin; // where the thumb first landed
    Vec knob;   // where it is now, held within stick_radius of origin
};

// The screen, as the input system needs to know it. Set once a frame.
struct View {
    float width = 1.0f;     // render output size, pixels
    float height = 1.0f;
    float px_per_dp = 1.0f; // SDL_GetWindowDisplayScale for the window
    SDL_FRect safe{};       // the safe area in render pixels (SDL_GetWindowSafeArea, converted)
};

class System {
public:
    System();
    ~System();
    System(const System &) = delete;
    System &operator=(const System &) = delete;

    // Hints that keep a finger from also acting as a mouse, and the reverse.
    // Call before SDL_Init.
    static void set_hints();

    void handle_event(const SDL_Event &event);
    void set_view(const View &view);

    // Where manual mouse aim measures from: the player's position on screen.
    void set_aim_origin(Vec screen) { aim_origin_ = screen; }

    // Builds the frame for one tick of dt seconds.
    Frame poll(float dt);

    Device active_device() const { return device_; }
    bool touch_controls_visible() const { return device_ == Device::Touch; }
    bool cursor_visible() const { return device_ == Device::KeyboardMouse; }
    bool gamepad_connected() const { return pad_ != nullptr; }
    const char *gamepad_name() const;

    const TouchLayout &touch_layout() const { return layout_; }
    TouchStick touch_stick() const;
    bool touch_dash_down() const;

    // A short label for the input an action is bound to on the active device:
    // "Space", "A", "Cross", "Start", "Tap". Valid until four more calls.
    const char *prompt(Action action) const;
    const char *prompt(Action action, Device device) const;

    // How to move on the active device: "WASD", "Left stick", "Drag".
    const char *move_prompt() const;

    // Which aim mode applies on the active device right now.
    AimMode aim_mode() const;

    Settings settings;
    Bindings bindings = Bindings::defaults();

    // Rumble on the active gamepad, if there is one. Strength 0 to 1.
    void rumble(float low, float high, int ms);

    // Rebinding by capture. After begin_capture, the next key, mouse button,
    // gamepad button or trigger pressed is bound to `action` in `slot` on its
    // own device, and that press does nothing else: it is not a press of any
    // action. Escape cancels instead of binding. Touch cannot be rebound.
    // Slots past Bindings::slots are clamped; a mouse button has one slot.
    void begin_capture(Action action, int slot = 0);
    void cancel_capture();
    bool capturing() const { return capture_action_ >= 0; }
    // How the last capture ended, for the game to show.
    struct Capture {
        bool done = false;      // a capture has ended since begin_capture
        bool cancelled = false; // Escape, cancel_capture, or the device went away
        Action action = Action::Dash;
        Device device = Device::KeyboardMouse;
    };
    const Capture &last_capture() const { return capture_; }

private:
    void open_gamepad(SDL_JoystickID id);
    void close_gamepad(SDL_JoystickID id);
    void switch_to(Device d);
    void update_layout();
    Vec pad_stick(SDL_GamepadAxis ax, SDL_GamepadAxis ay, const StickSettings &s) const;
    bool pad_input_down(const PadInput &p) const;
    std::uint16_t held_mask() const;
    int touch_finger_slot(SDL_FingerID id) const;

    static constexpr int max_fingers = 10;
    struct Finger {
        bool used = false;
        SDL_FingerID id = 0;
        enum class Role : std::uint8_t { None, Stick, Dash, Pause } role = Role::None;
        Vec start;
        Vec pos;
        Uint64 down_ns = 0;
    };

    Device device_ = Device::KeyboardMouse;
    SDL_Gamepad *pad_ = nullptr;
    SDL_JoystickID pad_id_ = 0;
    View view_{};
    TouchLayout layout_{};
    Finger fingers_[max_fingers]{};

    bool keys_[SDL_SCANCODE_COUNT]{};
    std::uint32_t mouse_buttons_ = 0;
    Vec mouse_{};
    bool mouse_known_ = false;
    Vec aim_origin_{};

    // Since the last poll.
    std::uint16_t event_pressed_ = 0;
    bool pointer_moved_ = false;
    bool pointer_clicked_ = false;
    Vec click_pos_{};
    bool gamepad_lost_ = false;
    bool focus_lost_ = false;

    std::uint16_t prev_held_ = 0;
    float repeat_timer_[action_count]{};
    float aim_rest_ = 1e9f;   // seconds the manual-aim stick has been at rest
    Vec last_pad_aim_{};
    void finish_capture(Device device);
    void bind_pad(PadInput input);

    int capture_action_ = -1;
    int capture_slot_ = 0;
    Capture capture_{};
    // Actions whose inputs were down when a capture took a press: they stay
    // quiet until those inputs are let go, so the capturing press never acts.
    std::uint16_t swallow_ = 0;
    std::uint8_t swallow_click_ = 0; // a mouse button whose release is not a click
    mutable char prompt_buf_[4][64]{};
    mutable int prompt_next_ = 0;
};

} // namespace input
