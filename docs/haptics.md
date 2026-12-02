# Controller haptics: design notes

## What runs where

| Piece | Thread | File |
| --- | --- | --- |
| Band analysis (20-80 Hz envelope, kick detector) | the game's audio thread, no allocation | `bridge/src/haptics.h` |
| Rattle buzz | same thread, from the rattle engine | `rattle_engine.cpp` |
| Alignment queue (latency minus motor lead) | audio thread writes, the game's rumble call reads | `haptics.h` |
| XInput hook and merge | whichever thread the game calls `XInputSetState` from | `bridge/src/haptics_hook.cpp` |
| Finding the game's imports again (late-loaded modules), Feel test fallback | a small worker thread, never the audio thread | `rattle_controller.cpp` |

## The hook and the merge

RadioX patches the import-table slots that point at `XInputSetState` (any of
`xinput1_4`, `1_3`, `1_2`, `1_1` or `9_1_0`) in every loaded module except its own
and calls the original with merged values:

`out = max(game, music * (1 - game * duck))` per motor, `duck` being the "game
rumble priority" setting (default 0.8).

- Only controller 0 is touched; other slots pass through.
- Nothing writes to the controller outside this path, with one exception: the
  Feel test writes the pad itself if the game has not called `XInputSetState` for
  250 ms (for example in a menu), and only while a test the user started is
  running.
- Any exception in the merge, safe mode and unloading restore the original
  import slots (`Hook::restore`). A fault latches until the game restarts.
- Not covered: games that resolve `XInputSetState` with `GetProcAddress` and call
  it through a copied pointer, `Windows.Gaming.Input` and GameInput. If the game
  does not call the patched function the status says "not hooked" and haptics stay
  off rather than guessing.

**Which API FH5 uses was not verified.** The game was running (the owner was
playing) while this was built, so its import table was not inspected. The first
in-game check is the "Hooked into the game's rumble" status in Car Audio. If it
says "does not use XInput rumble here", the next step is to look at the game's
imports (`dumpbin /imports ForzaHorizon5.exe`) for `XInput*`, `Windows.Gaming.Input`
or `GameInput`.

## Motor mapping

- Heavy (left): sub envelope, fast attack (3 ms), musical release (120 ms), or the
  kicks only in "kicks only" mode. Weighted by the sub versus rattle balance.
- Light (right): rattle buzz plus 35% of each kick.
- Pre-emphasis: 60% of any rise is added on top, because an ERM motor spins up
  slowly. The release of the lead is by the motor itself.
- Latency: the analysed block is released `latency - lead` after it is analysed
  (defaults 70 ms and 35 ms). If it feels early or late change `latencyMs`.
- Impulse triggers ("kick on triggers"): the public XInput API cannot drive them,
  so the setting is stored but has no effect in this build.

## DualSense

Status: **rumble only, through XInput or Steam Input.** Native audio haptics are
not implemented.

Research notes (public community documentation; not verified on hardware here):

- Wired over USB the controller shows up as a 4-channel USB audio device
  ("Wireless Controller"), 48 kHz. Channels 1-2 are the headphone or speaker
  output; channels 3-4 are the two voice-coil haptic actuators (left, right).
  Anything sent there is the haptic waveform, so a band-limited mix (sub, kicks,
  rattle texture, roughly 20-300 Hz) is the right signal.
- Over Bluetooth there is no audio device; the same data goes in a proprietary
  output report, which would need a HID write that could conflict with the game.
  That is the "fall back to rumble emulation" case.
- Steam Input: with Steam's PlayStation configuration support on, the game sees a
  virtual Xbox controller. Its rumble arrives through XInput, so the existing
  hook applies, and the controller's audio device is never used by the game, so a
  second writer would not collide. Without Steam Input FH5 may see the controller
  through a different API.

To add it later: open the controller's render endpoint by name with WASAPI
(shared mode, 48 kHz, 4 channels), write channels 3-4 with the same analysis, and
mix with the game's haptics only if the game uses that device itself (which FH5
is not expected to).
