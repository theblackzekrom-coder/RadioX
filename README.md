# spotify-radio – Tidal & Car Audio Edition

Play **Tidal** or **Spotify** through Forza Horizon 5's radio, skip tracks without
leaving the road, and hear the car's trim rattle with the bass.

> [!WARNING]
> **Single-player / offline only.** This is an injected DLL (`version.dll`) that
> runs inside the game, writes into game memory and reads your controller and
> keyboard. Using it online may break the game's terms and could get your account
> penalised. **Use it at your own risk.** Remove it before playing online.

This is a **modified, unofficial** version of
[matkhl/FH6-Spotify-Radio](https://github.com/matkhl/FH6-Spotify-Radio)
("spotify-radio"). It is not the upstream mod and its author does not support it;
report problems on this repository. Status: **release candidate**.

## Features

- **Radio sources:** Tidal, Spotify Connect, YouTube Music, AirPlay, local files
  and internet radio, played on the game's Streamer Mode station.
- **Skip** with one controller button, the keyboard, media keys, or large buttons
  on a web dashboard. Previous restarts a track that is more than 3 seconds in.
- **Car Audio:** synthesized rattles from eight spots in the car, driven by the
  music's bass. Looseness follows the car (FH5 table of car type and year), the
  mix follows your camera, and optional ReShade screen shake matches it.
- **Dashboard** at `http://127.0.0.1:8103`, with optional PIN-protected access
  from your phone.
- **Safety:** a safe mode hotkey, automatic safe mode after a crash, features
  that switch themselves off if they fail, and a one-click debug bundle.

## Requirements

- Forza Horizon 5 on PC. (Forza Horizon 6 support is inherited from upstream and
  untested in this edition; the car table is FH5 only.)
- Windows 10 version 2004 or newer, or Windows 11, 64-bit.
- At least one of:
  - the **Tidal** desktop app (or another player to capture), and/or
  - **Spotify** with a Premium account.
- Optional: **ReShade with full add-on support**, for screen shake only.

## Install

1. Close the game.
2. Open the game folder (the one with `ForzaHorizon5.exe`).
3. **If a `version.dll` is already there, back it up.** Another mod may use that
   name; only one of them can be installed.
4. Extract the release zip into the game folder, so that `version.dll` and the
   `spotify-radio` folder sit beside the game's exe. The `optional` folder does
   nothing unless you use it.
5. Start the game, tune the car radio to **Streamer Mode** and open
   `http://127.0.0.1:8103` in a browser on the same PC.
6. Pick a source with the button at the top left.

### Tidal (and YouTube Music)

The mod captures the app's sound and reads its track information from Windows.

- Start playing something in the app.
- **You would hear it twice**, so move the app to an output you cannot hear:
  Windows Settings > System > Sound > Volume mixer, then set the app's output
  device. Do **not** mute it there, which also silences the capture.
- Turn off exclusive-mode output in the app.
- The default targets are `TIDAL.exe` and `brave.exe`; change them under **App
  settings** (on the game PC only). A browser target captures every tab of that
  browser, so use one reserved for music.
- There is no seeking, and volume normalization and the equalizer do not apply.

### Spotify

In Spotify on your phone or PC, open the device list and choose **FH6 Radio**
(the name is the same in FH5). The login is stored in
`spotify-radio\librespot-cache`; keep that folder private.

## Update

Close the game and extract the new zip over the old files. The zip contains no
settings, so yours are kept.

## Uninstall

1. Close the game.
2. Delete `version.dll`, or restore the one you backed up.
3. Delete the `spotify-radio` folder (this removes settings, logs and the saved
   Spotify login).
4. If you used screen shake, delete `SpotifyRadioRattle.addon64` and
   `BassShake.fx`.

## Default bindings

| Action | Controller (XInput, incl. Steam Input) | Keyboard | Dashboard |
| --- | --- | --- | --- |
| Next | tap **D-pad Left** | **Ctrl+N** or media key | button at the top |
| Previous | hold **D-pad Left** ½ s, release | **Ctrl+B** or media key | button at the top |
| Safe mode | – | **Ctrl+Shift+F12** | Safety and access |
| Camera follow (read only) | RB | Tab | – |
| Camera resync | – | F9 | – |

Change them under the sliders icon at the top of the dashboard. Keyboard and
controller input counts only while the game window has focus, and the mod never
blocks or sends input, so **FH5 still receives every button you use**.

**Controller.** FH5 uses D-pad Left for Forza Link (quick chat), so **unbind Forza
Link in FH5's controller settings** for the button to only skip. The exact menu
path has not been verified. The dashboard warns whenever a chosen button has a
known FH5 action.

- *Two-button mode* is optional: hold **right stick click** and tap D-pad Down
  (next) or Left (previous). The modifier is on the right hand so you can hold it
  while steering; it sounds the horn.
- *Conflict-free:* in Steam Input, map a back paddle to **Ctrl+N** and another to
  **Ctrl+B**, then set the controller option to **Off**.

The FH5 defaults named here come from unofficial control guides.

**Previous** restarts the track if it is more than 3 seconds in, otherwise goes
back. Spotify can only go back through tracks played since the game started.
Repeats within 400 ms are ignored. Skipping while paused stays paused. Windows
also sends media keys to whichever app it considers current; when that is the
captured app, the mod leaves the key to Windows.

## Data Out

Data Out tells the mod which car you drive and whether you are driving.

In FH5: **Settings > HUD and Gameplay > Data Out** – On, IP `127.0.0.1`, port
`5300`.

Open **Car Audio** on the dashboard: packets per second should be well above zero
while driving, and the car's name appears. To use another port, put the number in
`spotify-radio\dataout-port.txt` and restart the game.

## Car Audio

Bass Rattle is **on** at a moderate level from the first start. **Sound
deadening** raises the thresholds and lowers the level. Per car, move **This
car's looseness** to save your own value. Each emitter can be muted or adjusted,
and **Test rattle sweep** plays all of them (the car must be on Streamer Mode).

**Camera mix** is **Auto**: the game does not report its camera, so the mod counts
presses of the camera controls. Press **F9** after switching the game to its
default chase camera to resynchronise. The order of cameras has to match your
game; edit it in `spotify-radio\options.json` with the game closed:

```json
"cameraKey": "Tab",
"cameraButton": "RB",
"cameraResyncKey": "F9",
"cameraOrder": "chase_near,chase_far,driver,cockpit,hood,bumper",
"cameraDefault": "chase_far"
```

Optional recorded layers: WAV files (16/24-bit or float, up to 10 s) named
`trunk.wav`, `plate.wav`, `rear_glass.wav`, `door_left.wav`, `door_right.wav`,
`dash.wav`, `mirror_left.wav` or `mirror_right.wav` in `spotify-radio\rattles\`.
Resonance, threshold and decay are in `spotify-radio\rattle.json`.

**Screen shake** is off until you switch it on, and needs the files in
`optional\bass-shake` (see the README there).

## Dashboard

- **Top:** Previous, Play/Pause, Next, and skip settings (sliders icon).
- **Top left:** choose the audio source.
- **Bottom right:** Car Audio, and the original options (gear).
- **Bottom left:** Safety and access: version, safe mode, phone access, debug
  bundle.

### From your phone

The dashboard only answers this PC until you allow more:

1. On the game PC open **Safety and access** and switch on **Allow LAN access
   (phone)**. No game restart is needed.
2. If Windows asks about the firewall, allow **private networks** only.
3. On a phone on the same network, open the address shown and enter the PIN. The
   phone remembers it.

Anyone on your network with the PIN can control playback and change settings, and
the connection is plain HTTP, so someone able to watch your network traffic could
read the PIN. Use it only on a network you trust, never port-forward it, and
switch it off when you do not need it. LAN settings and the debug bundle are only
available on the game PC. For a new PIN, close the game and delete `lanPin` from
`spotify-radio\options.json`.

## Safe mode

Safe mode switches off Bass Rattle, screen shake and all keyboard and controller
reading. Music and the dashboard keep working. Media keys still reach apps that
Windows controls itself, such as Tidal, but no longer skip Spotify. It starts:

- when you press **Ctrl+Shift+F12** in the game, or
- automatically, if the last session did not end cleanly (a crash, a forced
  close from Task Manager, or a power cut – even if the mod was not the cause).
  The optional radio logo replacement is also skipped for that session.

Leave it with the button on the dashboard.

## Troubleshooting

| Problem | What to try |
| --- | --- |
| Dashboard does not open | Is the game running? Are `version.dll` and `spotify-radio` beside the exe? Check `spotify-radio\logs\spotify-radio.log` for "cannot listen" (another program uses port 8103). |
| No audio | Tune to **Streamer Mode** (switch stations away and back). Play something in Tidal, check the app name under App settings, turn off exclusive mode, and do not mute the app in Volume mixer. Menus pause the music by default. |
| Hearing it twice | Move the app's output device in Volume mixer (see Tidal above). |
| No Data Out packets | Data Out on, IP `127.0.0.1`, port `5300`; close other telemetry tools using the port; drive (menus send little). |
| Skip does nothing | The game window must have focus. The controller must appear as XInput (enable Steam Input for others). Check you are not in safe mode. |
| One press skips twice | Turn **Media keys** off. |
| Game crashed | Start it again: the mod starts in safe mode. Export a debug bundle. If it keeps crashing, rename `version.dll` to run without the mod. |
| A red "stopped" banner | That feature hit an error and is off until restart; the rest keeps running. Export a debug bundle. |
| Phone cannot connect | LAN access on, same network (not a guest network), firewall allows the game on private networks, use the shown address. |

### Debug bundle

**Safety and access > Export debug bundle** (on the game PC) downloads a zip with
the logs, your settings with the PIN removed, and version details. Your user
folder, PC name and e-mail addresses are blanked, but logs can still name songs,
files and devices: look before sharing. Saved logins are never included. Without
the dashboard, send the files in `spotify-radio\logs` (not `librespot-cache`).

Logs are capped at four files of 2 MB; the previous session's log is kept.

## Build from source

Requirements: Visual Studio 2022 C++ build tools (v143), Windows SDK, Node.js,
and these cloned beside this repository, the first two built `Release|x64` with
the static runtime (`/MT`):

- [librespotclib](https://github.com/matkhl/librespotclib)
- [airplayclib](https://github.com/matkhl/airplayclib)
- [ReShade](https://github.com/crosire/reshade) tag `v6.8.0`, as `reshade-sdk`
  (or set `RESHADE_SDK`)

```powershell
scripts\build.ps1           # dashboard, version.dll, test tools, add-on
scripts\test.ps1            # build and run all tests without the game
scripts\stage-release.ps1   # package dist\<name>-v<version>.zip
scripts\release.ps1 -DryRun # everything a release does, without publishing
```

The version and release name are set in `version.json`. In-game checks are listed
in `TESTING.md`.

`bridge\bin\probe\desktop_probe.exe` runs the sources and dashboard without the
game: `desktop_probe.exe --source tidal --serve --port 8190 --seconds 120`.

## Credits

- [matkhl/FH6-Spotify-Radio](https://github.com/matkhl/FH6-Spotify-Radio) by
  matkhl and contributors: the mod this builds on, with librespotclib and
  airplayclib. Dashboard credit: Made by Big John.
- [g0ldyy/fh6-universal-radio](https://github.com/g0ldyy/fh6-universal-radio):
  the capture and media-session code adapted for the Tidal and YouTube Music
  modes.
- [gradbradice/forza-car-db](https://github.com/gradbradice/forza-car-db) (MIT,
  bradice): the car table.
- librespot, cpp-httplib, miniaudio, nlohmann/json, stb, PlayFair, Apple ALAC,
  Svelte and ReShade: see `THIRD_PARTY_NOTICES.md`.

## License

GPL-3.0-only. See `LICENSE`, `THIRD_PARTY_NOTICES.md` and `LICENSES\`.
Copyright (c) 2026 matkhl and the contributors of this edition.

Forza Horizon, Spotify, AirPlay, TIDAL and YouTube Music are trademarks of their
owners. This project is not affiliated with or endorsed by any of them.
