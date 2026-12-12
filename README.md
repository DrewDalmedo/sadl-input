# sadl-input

The input library of [sadl-survivors](https://github.com/DrewDalmedo/sadl-survivors):
it turns SDL 3 events from a keyboard and mouse, gamepads and touch screens
into one action frame per simulation tick, so a game never sees a device.
It is a [sadl](https://github.com/DrewDalmedo/build-tool) library.

```toml
[dependencies]
input = { git = "https://github.com/DrewDalmedo/sadl-input", version = "0.1" }
```

```cpp
#include "input/input.h"

input::System::set_hints();          // before SDL_Init
input::System in;
in.handle_event(event);              // every event, after SDL_ConvertEventToRenderCoordinates
in.set_view(view);                   // once a frame: render size, dp, safe area
input::Frame f = in.poll(dt);        // once per tick
if (f.hit(input::Action::Dash)) { /* ... */ }
```

What it covers:

- Move and aim vectors, with a radial dead zone and a response curve per stick.
- Auto or manual aim per device; a manual-aim stick at rest hands aiming back to auto.
- Buttons (dash, pause, confirm, back, four menu directions with repeat),
  rebindable per device type. Keys are bound by scancode.
- Rebinding by capture: `begin_capture(action, slot)` binds the next key,
  mouse button, gamepad button or trigger, on whichever device it comes
  from. That press does nothing else, and Escape cancels.
- The last device used is the active one: prompts (`System::prompt`), the
  mouse cursor and the touch controls follow it. Gamepad prompts come from
  `SDL_GetGamepadButtonLabel`, so a PlayStation pad shows Cross and Circle.
- A floating touch stick on the left half of the screen, a dash button at the
  bottom right and a pause button at the top right, inside the safe area.
- A pointer (mouse or tap) for menus, and flags for a lost gamepad and a lost
  window focus.

Versions are tags shaped `vX.Y.Z`.
