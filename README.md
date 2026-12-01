# spotify-radio

An unofficial source-only Forza Horizon 5/6 mod that replaces the Streamer
Mode radio audio path with Spotify Connect, Tidal, YouTube Music, AirPlay,
local files, or internet radio. Playback is controlled from a LAN web
interface.

The LAN control API has no authentication. Run it only on a trusted local
network and do not expose its port to the internet.

This repository is published as an archival, unmaintained release. It is not
affiliated with Microsoft, Playground Games, Spotify, or Apple. Game updates
can invalidate build-specific integration points. Use it at your own risk.

## Tidal and YouTube Music (captured apps)

These two modes capture an app running on the game PC instead of receiving a
stream:

- audio through WASAPI process loopback (the app and its child processes);
- title, artist, album and artwork through Windows media controls (SMTC);
- pause, play, next and previous through the same media session.

| Mode | Default target | Typical alternatives |
| --- | --- | --- |
| Tidal | `TIDAL.exe` | any app that plays audio |
| YouTube Music | `brave.exe` | `YouTube Music.exe`, `chrome.exe`, `msedge.exe`, `firefox.exe` |

Change the target under **App settings** in the dashboard. For safety, the
target can only be changed from the game PC (`http://127.0.0.1:8103`); the
settings are stored in `spotify-radio/options.json`. If metadata is missing,
enter the app's exact media session ID there (the field lists detected IDs;
Firefox needs this).

Setup and limits:

- **You will hear the app twice** unless you move it to an output you cannot
  hear: Windows Settings > System > Sound > Volume mixer, then set the app's
  output device. Do **not** mute it there, which also silences the capture.
- Turn off exclusive-mode output in the app; exclusive streams cannot be
  captured.
- The app's own volume affects the in-game level; the dashboard has an extra
  0-300% volume per mode.
- A browser target captures every tab and window of that browser, and reports
  whichever media the browser considers current. Use a browser reserved for
  music, or a desktop app, to keep other sounds off the radio.
- No seeking: the race-start song offset is unavailable, and "restart" is sent
  as "previous" once the song is at least three seconds in.
- Volume normalization and the equalizer do not apply to these modes.
- Requires Windows 10 version 2004 or newer.

### Testing without the game

`bridge/tools/build_probe.cmd` (from an x64 Native Tools Command Prompt) builds
`bridge/bin/probe/desktop_probe.exe`. It runs the same sources and dashboard
against a simulated audio sink; build the UI first.

```powershell
desktop_probe.exe --source tidal --seconds 20          # metadata and audio level
desktop_probe.exe --source tidal --controls            # also drives playback
desktop_probe.exe --source ytmusic --serve --seconds 120   # dashboard on :8103
```

## Skip controls

Skip without leaving the radio station. These work while driving, in menus and
while paused (a paused player stays paused).

| Input | Next | Previous |
| --- | --- | --- |
| Controller (XInput, including Steam Input) | hold left stick click, tap D-pad Down | hold left stick click, tap D-pad Left |
| Keyboard | Ctrl+N, or the media key | Ctrl+B, or the media key |
| Dashboard | button at the top | button at the top |

**Previous** restarts the current track if it is more than 3 seconds in, and
otherwise goes back. Spotify can only go back through tracks played since the
game started; with none, it restarts. Repeats within 400 ms are ignored. A short
sound confirms each skip.

The mod only reads input, so **FH5 still receives every button you use**. Its
defaults put an action on all four D-pad directions: Up opens Photo Mode, Right
changes the radio station, Down activates ANNA and Left opens Forza Link. Down
and Left are the least disruptive, which is why next is not on Right. Expect
the ANNA or Forza Link prompt to appear. If you unbind them in the game, or
unbind Radio Next and want D-pad Right, change the buttons under the sliders
icon on the dashboard. Left stick click has no default action that we found. The
arrow keys move FH5's camera, so Ctrl+arrows are not the default hotkeys. These
bindings come from unofficial control guides and were not checked in the game;
FH6 may differ.

Keyboard and controller input counts only while the game window has focus.
Windows also delivers media keys to whichever app it considers current. When
that is the captured Tidal or YouTube Music app, the mod leaves the key to
Windows. If one press still skips twice, turn **Media keys** off.

Bindings are validated and saved in `spotify-radio/options.json`
(`skipPadModifier`, `skipPadNext`, `skipPadPrevious`, `skipKeyNext`,
`skipKeyPrevious`, `skipMediaKeys`, `skipSound`, `skipSoundVolume`).

The dashboard listens on every network interface and has no password, so anyone
on your network can use these buttons and change these settings. Allow it
through Windows Firewall only on networks you trust.

## Car Audio: bass rattle

Open **Car Audio** (bottom right of the dashboard) and switch on **Bass rattle**.
It is off by default. Eight emitters (trunk lid, license plate, rear glass, both
doors, dashboard, both mirrors) each listen near their own resonance in the
radio output, after the equalizer and speed filters. Bass above an emitter's
threshold plays a synthesized rattle for as long as the note lasts. It affects
only this mod's audio, not the game's engine sounds or its own stations.

- **Sound deadening** raises every threshold and lowers the rattle level.
- **Camera mix** defaults to **Auto**. The game does not report its camera, so
  the mod watches the camera-cycle controls while the game window has focus
  (default **Tab** and controller **RB**) and steps through its own list. It
  reads input only; it never sends or blocks any. With Data Out on, presses in
  menus and while paused are ignored. If it gets out of step, switch the game to
  the default chase camera and press **F9**. Interior and Exterior on the
  dashboard override it. Driver and Cockpit count as interior; Chase, Hood and
  Bumper as exterior. The exterior mix mutes the doors and dashboard, favours
  trunk, plate and glass, and low-passes the result.
- **Car looseness** comes from the car's type and model year (FH5), looked up by
  Data Out's CarOrdinal in `spotify-radio/cars.json`. A car missing from the
  table, and every car on FH6, falls back to performance class with a bonus for
  8+ cylinders up to class A. Moving the slider saves a value for that car, which
  overrides both.
- **Data Out** (Settings > HUD and Gameplay > Data Out, IP `127.0.0.1`, port
  5300) supplies the car. The panel shows packets per second and the last car ID,
  and warns when nothing has arrived for 3 seconds.

Camera settings live in `spotify-radio/options.json`; edit them while the game
is closed:

```json
"cameraKey": "Tab",
"cameraButton": "RB",
"cameraResyncKey": "F9",
"cameraOrder": "chase_near,chase_far,driver,cockpit,hood,bumper",
"cameraDefault": "chase_far"
```

Change them if you rebound the camera in game. **The default order has not been
checked against the game**: cycle through the cameras once, compare with the
name on the panel, and reorder the list if they differ. Controller buttons are
read through XInput.

The car table is converted from
[gradbradice/forza-car-db](https://github.com/gradbradice/forza-car-db)
(MIT, Copyright (c) 2026 bradice; `LICENSES/forza-car-db-MIT.txt`) with
`scripts/update-car-table.py`.

- **Test rattle sweep** plays a 28-100 Hz tone through every emitter. The car
  must be tuned to Streamer Mode.

Optional recorded layers: put mono or stereo WAV files (16/24-bit or float, up
to 10 seconds) in `spotify-radio/rattles/`, named `trunk.wav`, `plate.wav`,
`rear_glass.wav`, `door_left.wav`, `door_right.wav`, `dash.wav`,
`mirror_left.wav` or `mirror_right.wav`, then restart the game. None are
included; use recordings you may use, such as CC0 ones. Resonance, Q, threshold
and decay can be edited per emitter in `spotify-radio/rattle.json` while the
game is closed.

### Screen shake (optional, ReShade)

`reshade/Shaders/BassShake.fx` jitters the screen edges and, once you place
their rectangles, the mirrors. `SpotifyRadioRattle.addon64` feeds it the live
emitter activity. It needs the ReShade build **with full add-on support**.
Copy the add-on next to the game executable and the shader into
`reshade-shaders/Shaders/`, enable **BassShake**, and use its **Preview** and
**Outline** settings to position the mirrors. ReShade add-ons are intended for
offline play; do not use this online.

Build the add-on with `reshade/addon/build_addon.cmd` (needs the ReShade v6.8.0
headers). Check the audio engine without the game with
`bridge/tools/build_rattle_test.cmd`, then run
`bridge\bin\probe\rattle_test.exe bridge\data\cars.json`.

## Build

Requirements: Windows 10/11, Visual Studio 2022 with the v143 C++ toolset,
Windows SDK, Node.js, and clean Release/x64 builds of:

- [librespotclib](https://github.com/matkhl/librespotclib)
- [airplayclib](https://github.com/matkhl/airplayclib)

The mod links both libraries statically. Build all three projects with the v143
toolset and the static multithreaded runtime (`/MT`); mixing CRT variants is not
supported.

The easiest manual Visual Studio setup is:

1. Open and build `librespotclib.sln` in `Release|x64`.
2. Open and build `airplayclib.sln` in `Release|x64`.
3. Copy the resulting public headers and static libraries into this repository:

```text
librespotclib/include/librespotc/librespotc.h -> bridge/vendor/librespotc/librespotc.h
librespotclib/bin/librespotc.lib               -> bridge/vendor/lib/librespotc.lib
airplayclib/include/airplayc/airplayc.h        -> bridge/vendor/airplayc/airplayc.h
airplayclib/bin/airplayc.lib                   -> bridge/vendor/lib/airplayc.lib
```

Those destination directories are present in a clean checkout and already
configured as include and library search paths. The copied headers and binaries
remain ignored by Git.

If all three repositories are cloned side by side under the same parent
directory, copying is unnecessary: the project also searches the two library
repositories' `include` and `bin` directories by default. Arbitrary layouts can
use `LibrespotcRoot` and `AirplaycRoot` overrides.

```powershell
cd bridge/ui
npm ci
npm run build

cd ../..
msbuild bridge/bridge.sln /m /p:Configuration=Release /p:Platform=x64 `
  /p:LibrespotcRoot=C:\path\to\librespotclib `
  /p:AirplaycRoot=C:\path\to\airplayclib
```

Each overridden root must contain the library's public `include` directory and
a Release/x64 static library in `bin` (`librespotc.lib` or `airplayc.lib`). For
nonstandard output directories, also set `LibrespotcLibDir` or
`AirplaycLibDir`.

The DLL is written to `bridge/bin/version.dll`. No compiled dependencies or
game files are included in this source repository.

`scripts/stage-release.ps1` packages a built tree into
`dist/spotify-radio.zip`. Extract it into the game folder, next to
`ForzaHorizon5.exe` or `forzahorizon6.exe`.

## Status

The final public snapshot was build-checked from a clean repository. Runtime
compatibility still depends on the game build and must be verified manually.
Issues and pull requests may not receive a response.

## Credits

- [matkhl/FH6-Spotify-Radio](https://github.com/matkhl/FH6-Spotify-Radio): the
  mod this builds on.
- [g0ldyy/fh6-universal-radio](https://github.com/g0ldyy/fh6-universal-radio):
  the external-audio capture and media-session code adapted for the Tidal and
  YouTube Music modes.

## License

GPL-3.0-only. See `LICENSE` and `THIRD_PARTY_NOTICES.md` for contributor and
third-party terms.

Copyright (c) 2026 matkhl.
