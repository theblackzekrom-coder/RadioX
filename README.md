<p align="center"><img src="docs/branding/logo.svg" alt="RadioX" width="360"></p>

<p align="center"><b>Any music app on the Forza Horizon radio.</b></p>

> [!WARNING]
> **Single-player / offline only.** RadioX is an injected DLL (`version.dll`)
> that runs inside the game, writes into game memory and reads your controller
> and keyboard. Using it online may break the game's terms and could get your
> account penalised. **Use it at your own risk.** Remove it before playing
> online.

## Forked from spotify-radio

RadioX is an **unofficial fork** of
[matkhl/FH6-Spotify-Radio](https://github.com/matkhl/FH6-Spotify-Radio)
("spotify-radio") by matkhl and contributors. The hard part - putting your own
audio and track names on the game's Streamer Mode station - is their work. RadioX
is not the original mod, its author does not support it, and problems belong in
this repository's issues. Status: **release candidate, only briefly tested in game** (FH5: radio audio,
the Now Playing HUD, the skip hotkey and installing; see `TESTING.md` for the
rest).

**Inherited from spotify-radio:** the Streamer Mode audio and track-name hooks,
Spotify Connect, AirPlay, local files, internet radio, speed-sensitive volume,
the equalizer and the web dashboard.

## What RadioX adds

| Area | Added |
| --- | --- |
| **Any music app** | **Auto** follows whatever Windows says is playing, favourites first; or pin one program, or capture all PC audio except the game. Programs without Windows media controls work too: the window title becomes the track and skip commands go to that window. |
| **Companion app** | A native Windows remote (no web view) with a tray icon, about 31 MB of memory. |
| **Now Playing HUD** | Title, artist, album art and progress drawn over the game by the speedometer. |
| **Skip** | One controller button (tap for next, hold for previous), an optional two-button mode, hotkeys, media keys, a confirmation sound and large dashboard buttons. |
| **Car Audio** | Bass rattle from eight spots in the car, looseness by car type and year (FH5), a mix that follows your camera, a Data Out diagnostic and optional ReShade screen shake. |
| **Safety** | Safe mode hotkey, automatic safe mode after a crash, features that switch themselves off if they fail. |
| **Security** | The dashboard answers only this PC unless you switch on PIN-protected phone access; requests from other websites are refused. |
| **Support** | Rotating logs, one-click debug bundle, version on the dashboard. |

**Changed or removed:** local files no longer apply ReplayGain normalization
(see `THIRD_PARTY_NOTICES.md`), and the install folder is `radiox`.

## Requirements

- Forza Horizon 5 on PC. (Forza Horizon 6 support is inherited from upstream and
  untested in this edition; the car table is FH5 only.)
- Windows 10 version 2004 or newer, or Windows 11, 64-bit.
- Something that plays music: any desktop player or browser, the Tidal app, or
  Spotify (Spotify Connect needs Premium).
- Optional: **ReShade with full add-on support**, for screen shake only.

## Install

### With the app (easiest)

1. Close the game.
2. Extract the release zip into any folder (not needed inside the game folder).
3. Double-click **Install RadioX.cmd** (or run `radiox\app\RadioX.exe` and choose
   **Install RadioX**). SmartScreen may ask: see the note under Companion app.
4. Check the game folder it found (Steam installs are detected), turn on **Also
   set up screen shake** if you want it, and press **Install or update**.
5. Start the game, tune the car radio to **Streamer Mode** and play something:
   **Any app** in Auto picks it up. The app, or `http://127.0.0.1:8103` in a
   browser on the same PC, controls it.

The installer backs up whatever it replaces (in `%LOCALAPPDATA%\RadioX\backups`),
copies your settings from spotify-radio if you used it, will not touch another
mod's `version.dll` unless you say so, and refuses while the game is running.
**Remove and restore what was there** undoes it; your RadioX settings stay.

For screen shake it keeps an existing ReShade. If there is none, it downloads the
official ReShade 6.8.0 setup **with add-on support** from
[reshade.me](https://reshade.me), checks its SHA-256 and runs it for the game.
ReShade is not part of this download, and its add-on version is meant for
single-player games only. The installer also enables the **BassShake** effect in your
ReShade preset.

Keep the extracted folder if you want to update or remove with the app, or turn
on **Start with Windows**.

### By hand

1. Close the game.
2. Open the game folder (the one with `ForzaHorizon5.exe`).
3. **If a `version.dll` is already there, back it up.** Another mod may use that
   name; only one of them can be installed.
4. Extract the release zip into the game folder, so that `version.dll` and the
   `radiox` folder sit beside the game's exe. The `optional` folder does
   nothing unless you use it.

## Sources

| Source | What it does |
| --- | --- |
| **Any app** (default) | Captures a program on this PC |
| **Spotify Connect** | Spotify streams straight into the game |
| **AirPlay** | Receives audio from an Apple device |
| **Local files** | MP3, WAV and FLAC from a folder |
| **Internet radio** | Stations from a directory or an address |

The original game audio ("Streamer Mode" without RadioX) is also in the list.

### Any app

- **Auto** (default) follows the Windows media session of whatever is playing. If
  several play, your **favourites** win, in list order (TIDAL, Spotify, Chrome,
  Edge, Firefox, Brave to start with); then the one Windows calls current. When
  everything is paused, for instance by a game menu, Auto stays put. The
  dashboard shows which app it follows.
- **Pin a program** from the list for players without Windows media controls: the
  window title is shown as the track, and play, pause and skip are sent to that
  window. Whether a player obeys is up to the player.
- **All PC audio except the game** captures everything else, including
  notifications and voice chat.
- A browser is captured with all its tabs. A program running as administrator, or
  one using exclusive-mode output, may not be capturable.
- There is no seeking, and volume normalization and the equalizer do not apply.

**You would hear a captured app twice**, so send it to an output you cannot hear:
Windows Settings > System > Sound > Volume mixer, then set that app's output
device. Do **not** mute it there, which also silences the capture. RadioX does
not change this for you: Windows only offers an undocumented interface that
differs between versions and saves the change, so a crash could leave your player
silent.

Earlier Tidal and YouTube Music modes are now Any app: if one was selected, its
program stays pinned.

### Spotify Connect

In Spotify on your phone or PC, open the device list and choose **RadioX**. The
audio streams straight into the game, so there is **no double audio**, unlike
capturing the Spotify app. Needs Premium. The login is stored in
`radiox\librespot-cache`; keep that folder private.

## Companion app

`radiox\app\RadioX.exe` is a small native Windows app (it also installs the mod) for what you use while
playing: now playing with art and progress, source choice, skip settings, Car
Audio, HUD settings, safety and the debug bundle. Rarer settings are behind
**Open full dashboard**. It is optional: the mod and the dashboard work without
it. It only talks to the mod on this PC.

- No installer and no administrator rights: run the exe from where it is, or
  copy it anywhere.
- **Windows SmartScreen** may say it protected your PC, because the exe is not
  code-signed. Choose **More info > Run anyway** if you got it from this
  repository's releases; compare the zip's SHA-256 with the release page first.
- Closing the window keeps it in the tray (changeable). The tray menu has Prev,
  Play/Pause, Next, Show and Quit.
- **Start with the game** watches for the game every five seconds, shows the
  window when it starts and exits when it closes. It has to be running already.
- **Start with Windows** adds it to your sign-in programs. With both on, it waits
  in the tray and goes back there when the game closes.
- Measured on a 300% display: about **31 MB** of memory (23 MB at 100%) and
  under 0.5% of one processor core.
- Its settings and log are in `%LOCALAPPDATA%\RadioX`.

## Now Playing HUD

A small slanted strip left of the speedometer, in the style of the game's own
headings: album art, title, artist and a progress bar, with no box around it.

- **Off**, **On track change** (default, for 6 seconds) or **Always**.
- Position presets with offsets, size, opacity and accent colour, in the app or
  under **HUD** on the dashboard. **Preview** shows it for 10 seconds.
- Hidden in menus, pause, map and photo mode (Data Out must be on; without it,
  only the pause that stops the music hides it), on other stations when the mod
  can tell, when the game is not in front, and in safe mode.
- The progress bar is hidden when the position is unknown (title-only programs,
  internet radio).
- It is a separate click-through window drawn over the game. Nothing in the
  game's graphics is hooked, so it works beside ReShade, RTSS and the Steam and
  Discord overlays and needs none of them. It **cannot show over exclusive full
  screen** (use borderless or the default full screen), and Windows may add a
  frame of latency while it is visible. If anything goes wrong it switches itself
  off and the game carries on.

## Update

Close the game and extract the new zip over the old files. The zip contains no
settings, so yours are kept.

## Uninstall

If the app installed it, use **Remove and restore what was there** on its install
page. By hand:

1. Close the game.
2. Delete `version.dll`, or restore the one you backed up.
3. If you turned on the app's **Start with Windows**, turn it off first (or delete
   the RadioX entry under Task Manager > Startup apps).
4. Delete the `radiox` folder (this removes settings, logs and the saved Spotify
   login) and, for the app's settings, `%LOCALAPPDATA%\RadioX`.
5. If you used screen shake, delete `RadioXRattle.addon64` and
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

Data Out tells the mod which car you drive and whether you are driving. Car
Audio, the cabin sound and the controller haptics use it.

In FH5: **Settings > HUD and Gameplay > Data Out** – On, IP `127.0.0.1`, port
`5300`, and **Car Dash** if there is a packet format choice (the shorter Sled
format works too; both 232 byte and 311 or 324 byte packets are read).

If no packets arrive for 5 seconds, **Car Audio** (and the app's Car tab) shows a
step-by-step setup card. It also tells you when the port is held by another
program (and names it), or when data arrives but cannot be read (and shows the
packet length). Packets only flow while you are driving. Once they arrive the
card is replaced by the detected car, its type and year, and the cabin profile
chosen for it, so nothing has to be configured by hand. To use another port, put
the number in `radiox\dataout-port.txt` and restart the game.

## Car Audio

### Controller haptics

The bass of the music is felt in the controller, like a subwoofer. On by default;
off in menus and in safe mode. The Car Audio panel and the app show a diagnostic:
the controller and how it is connected, the active path, which rumble API the game
calls and how often, and the game, music and merged levels.

**Rumble path (any controller).** FH5 rumbles through Windows.Gaming.Input
(`IGamepad::put_Vibration`); it does not use `XInputSetState`. RadioX hooks that
call, and `XInputSetState` for other games, and sends the larger of the game's
value and the music's: `max(game, music * (1 - game * duck))`, so the game keeps
priority on crashes and off-road. The left (heavy) motor follows the 20-80 Hz band
and kicks, the right (light) motor the rattle buzz and a little of each kick.
Faults, safe mode and unloading put the game's original calls back untouched.

**DualSense, wired by USB.** The controller's USB audio output ("Wireless
Controller", 4 channels) drives the two actuators on channels 3 and 4 with a
band-limited signal from the music: the sub bass mapped up into the actuators'
range (50-300 Hz by default), kick transients and rattle texture, with a hard
limiter. The speaker and headset channels are never used. The game's own rumble
(which Steam Input or Windows translate for the controller) is left alone, and the
haptic signal steps back while it is strong. If Steam Input holds the controller so
the audio endpoint is unavailable, the diagnostic says so; in Steam open Forza
Horizon 5 > Properties > Controller and choose **Disable Steam Input** (or turn off
PlayStation Configuration Support), then restart the game. Over Bluetooth, and for
Xbox and other pads, the rumble path is used. Wired audio haptics use a little more
battery and warm the controller slightly.

**Timing.** The **Feel test** plays a steady 100 BPM kick through the radio and the
controller; move **Shift haptics** until the thump lands with the kick, or tap along
eight times. Each path keeps its own offset.

Settings: on/off, intensity, sub versus rattle, kick strength, all bass or kicks
only, game rumble priority, off in menus, DualSense actuator range, Feel test. In
the dashboard and the app. Wireless controllers use more battery with haptics on.

### Car-stereo sound

The radio sounds like a car system, by camera. Inside: cabin bass gain (up to
+10 dB below 60 Hz, by cabin profile), a short cabin reflection, a factory-style
mid scoop, an amp-style compressor, harmonic bass so the low end is perceived on
TV speakers and headphones, and a ceiling that keeps the output below 0 dBFS.
Outside: heard through the body, strong low-pass with the bass bleeding out. The
cross-fade between the two is smooth. The cabin profile (sedan, coupe, hatch,
truck, convertible, classic or muscle, supercar) is chosen from the car table; you
can override it per car. **Playing through** sets the preset: TV speakers
(default), Headphones, Soundbar or speakers with sub, Bass shaker. **Aftermarket
system** adds a big sub boost.

### Bass rattle

Bass Rattle is **on** at a moderate level from the first start. The rattles are
mid and high buzz (trim, plate, glass, door panels) triggered by bass at each
panel's resonance. **Rattle level against the music** is in dB, with a live
meter. Rough roads (suspension travel and surface rumble from Data Out) make
panels rattle more, and wind at speed hides them. **Sound deadening** raises the
thresholds and lowers the level. Per car, move **This car's looseness** to save
your own value. Each emitter can be muted or adjusted, and **Test rattle sweep**
plays all of them (the car must be on Streamer Mode).

**Camera mix** is **Auto**: the game does not report its camera, so the mod counts
presses of the camera controls. Press **F9** after switching the game to its
default chase camera to resynchronise. The order of cameras has to match your
game; edit it in `radiox\options.json` with the game closed:

```json
"cameraKey": "Tab",
"cameraButton": "RB",
"cameraResyncKey": "F9",
"cameraOrder": "chase_near,chase_far,driver,cockpit,hood,bumper",
"cameraDefault": "chase_far"
```

Optional recorded layers: WAV files (16/24-bit or float, up to 10 s) named
`trunk.wav`, `plate.wav`, `rear_glass.wav`, `door_left.wav`, `door_right.wav`,
`dash.wav`, `mirror_left.wav` or `mirror_right.wav` in `radiox\rattles\`.
Resonance, threshold and decay are in `radiox\rattle.json`, which also holds the
haptics and cabin settings.

### Screen shake (experimental)

Off by default. It shakes the car's glass, the mirrors and the screen edges with
the bass, and needs ReShade with add-on support: the install page sets it up
(or see `optional\bass-shake`). The window areas are placed by camera, not
detected per car; adjust them in ReShade's BassShake settings if they miss.
Controller haptics are the main "feel" effect.

## Dashboard

Music keeps playing in menus and pause by default. **Menu playback** under the gear
(options) button has **Pause in menus** if you prefer the original radio behaviour.

- **Top:** Previous, Play/Pause, Next, and skip settings (sliders icon).
- **Top left:** choose the audio source.
- **Bottom right:** Car Audio, and the original options (gear).
- **Bottom left:** HUD settings, and Safety and access: version, safe mode, phone
  access, debug bundle.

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
`radiox\options.json`.

## Safe mode

Safe mode switches off Bass Rattle, screen shake and all keyboard and controller
reading, and hides the HUD. Music, the app and the dashboard keep working. Media
keys still reach apps that Windows controls itself, such as Tidal, but no longer
skip Spotify Connect. It starts:

- when you press **Ctrl+Shift+F12** in the game, or
- automatically, if the last session did not end cleanly (a crash, a forced
  close from Task Manager, or a power cut – even if the mod was not the cause).
  The optional radio logo replacement is also skipped for that session.

Leave it with the button on the dashboard.

## Troubleshooting

| Problem | What to try |
| --- | --- |
| Dashboard does not open | Is the game running? Are `version.dll` and `radiox` beside the exe? Check `radiox\logs\radiox.log` for "cannot listen" (another program uses port 8103). |
| No audio | Tune to **Streamer Mode** (switch stations away and back). Play something, check which app Any app shows, turn off exclusive mode, and do not mute the app in Volume mixer. Menus pause the music by default. |
| Auto follows the wrong app | Reorder the favourites, or pin the program. |
| No HUD | Check its mode, that you are driving on Streamer Mode with the game in front, and that the game is not in exclusive full screen. Press Preview. |
| App says "Game not running" | The game must be running with RadioX; the app connects to `127.0.0.1:8103`. |
| Hearing it twice | Move the app's output device in Volume mixer (see Any app above). |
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
the dashboard, send the files in `radiox\logs` (not `librespot-cache`).

Logs are capped at four files of 2 MB; the previous session's log is kept.

## Build from source

Requirements: Visual Studio 2022 C++ build tools (v143), Windows SDK, Node.js,
Python, a stable **Rust** toolchain for `x86_64-pc-windows-msvc` (from
[rustup.rs](https://rustup.rs); the companion app), and these repositories, the first two built `Release|x64` with the static runtime
(`/MT`):

- [librespotclib](https://github.com/matkhl/librespotclib)
- [airplayclib](https://github.com/matkhl/airplayclib)
- [ReShade](https://github.com/crosire/reshade) tag `v6.8.0`, in a folder named
  `reshade-sdk`

Clone them beside this repository, or put their parent folder in a file named
`local.paths.json`: `{"deps": "..\\folder"}`.

```powershell
scripts\build.ps1           # dashboard, version.dll, RadioX.exe, tools, add-on
scripts\test.ps1            # build and run all tests without the game
scripts\stage-release.ps1   # package dist\radiox-v<version>.zip
scripts\release.ps1 -DryRun # everything a release does, without publishing
scripts\publish-repo.ps1    # create or update the GitHub repository
```

The version, name and repository are set in `version.json`. In-game checks are
listed in `TESTING.md`.

`bridge\bin\probe\desktop_probe.exe` runs the sources and dashboard without the
game: `desktop_probe.exe --source app --serve --port 8190 --seconds 120`.

## Credits

- [matkhl/FH6-Spotify-Radio](https://github.com/matkhl/FH6-Spotify-Radio) by
  matkhl and contributors: the mod RadioX is forked from, with librespotclib and
  airplayclib. Dashboard credit: Made by Big John.
- [g0ldyy/fh6-universal-radio](https://github.com/g0ldyy/fh6-universal-radio):
  the capture and media-session code adapted for Any app.
- [gradbradice/forza-car-db](https://github.com/gradbradice/forza-car-db) (MIT,
  bradice): the car table.
- [Slint](https://slint.dev) (GPL-3.0), librespot, cpp-httplib, miniaudio,
  nlohmann/json, stb, PlayFair, Apple ALAC, Svelte and ReShade: see `THIRD_PARTY_NOTICES.md`.

## License

GPL-3.0-only. See `LICENSE`, `THIRD_PARTY_NOTICES.md` and `LICENSES\`.
Copyright (c) 2026 matkhl and the contributors of this edition.

Forza Horizon, Spotify, AirPlay, TIDAL and YouTube Music are trademarks of their
owners. This project is not affiliated with or endorsed by any of them.
