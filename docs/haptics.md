# Controller haptics: design notes

## What FH5 uses (found by reading the exe on disk)

`ForzaHorizon5.exe` (Steam, 176,231,056 bytes), read with `dumpbin /imports` and a
string search, never launched:

- Imports `XINPUT1_3.dll` **by ordinal 2 (`XInputGetState`) and ordinal 4
  (`XInputGetCapabilities`) only**. No `XInputSetState`, no `XInputSetStateEx`; no
  such string anywhere in the file. So XInput is used to read the pad, not to rumble.
- Imports `RoGetActivationFactory` (api-ms-win-core-winrt) and the WinRT string
  functions, and contains the class names `Windows.Gaming.Input.Gamepad`,
  `Windows.Gaming.Input.RawGameController`, `Windows.Gaming.Input.RacingWheel` and
  `Windows.Gaming.Input.ForceFeedback.*`. Rumble goes through
  `IGamepad::put_Vibration`.
- No `gameinput.dll`, no `GameInputCreate` (the "GameInput..." strings are the game's
  own internal types). No Steam Input API import (`ISteamInput` absent), so Steam
  Input reaches the game as a normal gamepad.
- The exe is not packed (imports read normally). The runtime detection (the
  diagnostic's "game rumble API" and a log line when each API is first called) stays
  as a check.

## What runs where

| Piece | Thread | File |
| --- | --- | --- |
| Band analysis (20-80 Hz envelope, kick detector) | the game's audio thread, no allocation | `bridge/src/haptics.h` |
| DualSense signal (harmonic mapping, kick burst, texture, hard limiter, timing delay) | audio thread | `bridge/src/haptic_signal.h` |
| Alignment queue (rumble path) | audio thread writes, the game's rumble call reads | `haptics.h` |
| `put_Vibration` hook | whichever thread the game calls from | `bridge/src/haptics_wgi.cpp` |
| `XInputSetState` hook and the merge | same | `bridge/src/haptics_hook.cpp` |
| DualSense USB audio endpoint (WASAPI, shared mode) | its own render thread | `bridge/src/dualsense_audio.cpp` |
| Controller detection, path choice, finding gamepads that appear late | a worker thread, every 2 s | `controller_detect.cpp`, `rattle_controller.cpp` |

## The hooks and the merge

`IGamepad::put_Vibration` is slot 7 of the Gamepad's interface vtable (six
`IInspectable` methods, `get_Vibration`, `put_Vibration`). Every Gamepad object shares
that vtable, which lives in `Windows.Gaming.Input.dll`; RadioX finds it by asking for
the Gamepad statics once the game has loaded that DLL and a controller exists, checks
that the method really lies in `Windows.Gaming.Input.dll` (otherwise it refuses and
says nothing is hooked), and replaces the slot. The game's call is passed on with the
merged values; the `GamepadVibration` struct (four doubles: left, right, left trigger,
right trigger) is passed by value exactly like the real method. `XInputSetState` is
hooked through the import tables of every module that imports it.

`out = max(game, music * (1 - game * duck))` per motor, `duck` being the "game rumble
priority" (default 0.8). The music's trigger values are zero unless "kick on triggers"
is on, so the game's trigger rumble passes through. Only the first XInput controller
is touched.

Fail closed: any exception in the merge, safe mode and unloading restore every
patched slot. A fault latches until the game restarts. If neither hook finds anything
the status says "not hooked" and nothing is changed.

## Paths

- **Rumble merge**: the hooks above, for every controller that is not a wired
  DualSense with a usable audio endpoint.
- **DualSense audio haptics**: only when the worker finds a DualSense or Edge (VID
  054C, PID 0CE6 / 0DF2) wired by USB on the HID bus, a "Wireless Controller" render
  endpoint with at least 4 channels, 48 kHz 32-bit float, and Windows lets WASAPI
  shared mode open it. Channels 1-2 are written as silence; 3-4 carry the haptic
  signal. In this path the music is **not** added to the rumble motors (they would
  double up); the hook only measures the game's rumble so the haptic signal steps
  back (`game_duck`). The game's own rumble still reaches the controller the way it
  always did (Steam Input or Windows translating it).
- If the endpoint is missing or blocked, the path falls back to the rumble merge and
  the diagnostic says why. With a DualSense visible and an XInput pad present the
  likely cause is Steam Input; the note tells the owner to disable Steam Input for
  FH5 (Properties > Controller) or turn off PlayStation Configuration Support.
- On release, safe mode, fault, "off in menus" (while in a menu or paused) and
  unload the actuator signal ramps to silence within 10 ms and the endpoint is
  released.

## Signal for the actuators

Sub band (20-80 Hz) -> a tanh shaper adds the 3rd and 5th harmonics so a 40 Hz note
has energy at 120 and 200 Hz -> band-pass to the actuator range (default 50-300 Hz)
-> mixed with a short kick burst (a sine inside the range, 75 ms decay) and noise
filtered to the upper band scaled by the rattle buzz -> intensity and game duck ->
`0.8 * tanh(x / 0.8)` hard limit (never above 0.8 of full scale) -> the timing offset
delay line -> ring -> render thread. A slight left/right bias is applied by camera
(exterior: right side 85%).

## Timing

Starting estimates: 60 ms (rumble) and 25 ms (DualSense audio) from analysis to felt
thump, plus a saved offset per path (-50..+250 ms). The Feel test mixes a steady 100
BPM kick into the radio so the calibration runs through the whole real chain; "tap
along" takes the median of eight taps against the known beat times (rejects them if
they spread more than 120 ms).

## What could not be verified here

- A DualSense: none was connected to the build PC (it showed an Xbox-class pad and a
  virtual XInput device with Steam running). The endpoint search, format checks and
  render loop are written against the documented layout (4 channels, haptics on 3-4)
  and exercised only through a fake 4-channel device.
- Hooking FH5 itself (the game was not launched). The hook was proven on a stand-in
  object with the same vtable layout.
