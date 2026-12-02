# Changelog

Versions follow [semantic versioning](https://semver.org).

## [Unreleased] - rc3

### Added

- **Test recorder** (logging only, no behaviour change): while the game runs, one
  `testrec:` line in `radiox.log` every 10 s while driving and on each menu/pause
  transition: build, controller type, connection and VID:PID, haptics path, game rumble
  API and calls per second, game/music/merged motor levels (average and peak), Data Out
  packets per second, car, cabin profile, camera, source, playing, menu-playback setting
  and haptics offset. Feel test start/stop, calibration results, safe mode changes and
  feature faults are logged with the same prefix. Uses the normal log and its rotation.

- **FH5's rumble API found and hooked.** FH5 imports only `XInputGetState` and
  `XInputGetCapabilities` from XInput 1.3 (no `XInputSetState`) and carries
  Windows.Gaming.Input class names, so it rumbles through `IGamepad::put_Vibration`.
  RadioX now hooks that (all four motors, including triggers) as well as
  `XInputSetState`, with the same merge. The diagnostic shows which API the game
  calls and how often. GameInput is not used by FH5 and is not hooked.
- **Controller detection and DualSense audio haptics.** A DualSense or Edge wired by
  USB is detected (hot-plug included) and its 4-channel audio output drives the two
  actuators (channels 3-4) with the music's bass mapped up into the 50-300 Hz range,
  kicks and rattle texture, behind a hard limiter; the speaker channels stay silent.
  Bluetooth, Xbox and other controllers use the rumble merge. If Steam Input blocks
  the endpoint the diagnostic says so and how to change it.
- **Haptics diagnostic** (dashboard and app): controller, path, game rumble API and
  calls per second, game, music and merged levels.
- **Latency calibration**: the Feel test plays a steady 100 BPM kick through the
  radio and the controller; a slider shifts the haptics live (-50 to +250 ms), or
  tap along eight times. Saved per path.
- **Dashboard error capture**: script errors and unhandled rejections are written to
  `radiox.log` as `dashboard: ...` (rate limited, paths and URLs removed, with the
  control last clicked), and a panel button that opens nothing says so.

- **Controller haptics**: the radio's bass is felt in the controller. A sub-band
  envelope and kick detector drive the heavy motor, the rattle buzz drives the
  light motor, aligned to what you hear (output latency compensated, motor
  spin-up lead). Merged with the game's own rumble through a hook on
  `XInputSetState`; the game keeps priority on strong events and the hook puts the
  original function back on any fault, in safe mode and on unload. Settings:
  on/off (on), intensity, sub versus rattle, kicks only, game priority, off in
  menus (on), Feel test.
- **Car-stereo acoustics**: cabin bass gain, early reflections, factory mid scoop,
  amp-style compressor, psychoacoustic bass and a no-clip ceiling; "through the
  body" sound in exterior views with smooth cross-fades; cabin profiles chosen
  from the car table (sedan, coupe, hatch, truck, convertible, classic, supercar)
  with a per-car override; output presets (TV, headphones, soundbar with sub,
  bass shaker) and an aftermarket sub option.
- **Data Out setup card** in the dashboard and the app: steps, port busy (names
  the other program), unreadable packets (shows the length), and once packets
  arrive the detected car, type, year and cabin profile. Both Sled (232) and Dash
  (311, 324) packet lengths are read.
- **Rattle level in dB** against the music, with a meter; rough roads (suspension
  travel and surface rumble) raise rattling and wind masks it at speed.
- Tests: haptics (stand-in games calling `XInputSetState` and a fake
  `IGamepad`, a fake 4-channel device), cabin filters, packet
  lengths, rattle levels, menu-playback migration, and a headless test that clicks
  every top-level dashboard button.

### Changed

- **Music keeps playing in menus and pause** again. "Pause in menus" is an opt-in
  setting. **One-time migration:** an `options.json` written before this change
  that has pause-in-menus on is switched to keep playing once on the first start,
  and `menuPlaybackMigrated` is recorded in the file so a later choice of pausing
  is kept.
- **Screen shake is experimental and off by default.**
- The test script skips the tests that use the game's port or follow its process
  while the game is running.

## [1.0.0-rc2] - 2026-12-01

Second release candidate. Please report problems with a debug bundle.

### Added

- **RadioX Companion**, a native Windows app (`radiox\app\RadioX.exe`) with a
  tray icon, optional start with the game or with Windows, and every setting used
  while playing.
- **Now Playing HUD** drawn over the game, left of the speedometer, with album
  art or a placeholder tile.
- **Installer** in the app (`Install RadioX.cmd`): finds the game, backs up what
  it replaces, copies spotify-radio settings, can remove itself again, and can set
  up screen shake including ReShade (downloaded from reshade.me and verified).
- **Auto** mode for Any app: follows Windows media sessions, with favourites.
- Live state for clients (`/api/live`, `/api/artwork`) and HUD settings
  (`/api/hud`).

### Changed

- **Screen shake** now shakes the car's windows in chase and inside views, is on
  by default where ReShade is set up, and the installer enables the effect.
- The rattle adapts to quiet sources; before, captured music often stayed under
  its thresholds and nothing moved.
- The Now Playing HUD is smaller and slanted like the game's headings, with no
  panel.
- **Any app** (in Auto) is the default source on a new install.
- Spotify is shown as **Spotify Connect**.
- Building needs a Rust toolchain.

### Removed

- The separate **Tidal** and **YouTube Music** sources. A selected one becomes
  Any app pinned to its program, keeping its volume and media session.

### Known limitations

- The HUD cannot show over exclusive full screen. Whether Data Out reports photo
  mode and the map as "not driving" is unverified.
- Auto matches media sessions to programs by name; an unusual player may need to
  be pinned.

## [1.0.0-rc1] - 2026-12-01

First release candidate of **RadioX**, a fork of matkhl/FH6-Spotify-Radio.
Please report problems with a debug bundle.

### Added

- **Any app** source: any program playing audio, or all PC audio except the game,
  including players without Windows media controls.
- Tidal and YouTube Music sources (captured desktop apps).
- Car Audio: bass-driven rattles, per-car looseness from an FH5 car table, camera
  following, Data Out diagnostic, optional ReShade screen shake.
- Skip controls: one controller button (tap for next, hold half a second for
  previous; default D-pad Left), an optional two-button mode (right stick click
  plus D-pad), Ctrl+N / Ctrl+B, media keys, a confirmation sound, and large
  Previous / Play / Next buttons on the dashboard.
- Safe mode: Ctrl+Shift+F12, and automatically after a session that did not end
  cleanly.
- Optional LAN access with a PIN for phones.
- Rotating logs, a debug bundle export, and the version on the dashboard.

### Changed

- Renamed to RadioX, with its own colours. The install folder is `radiox`, the
  Spotify Connect and AirPlay device is called RadioX, and the ReShade add-on is
  `RadioXRattle.addon64`. Settings from a spotify-radio folder are not carried
  over.
- **The dashboard listens on this PC only** (`127.0.0.1`) until LAN access is
  switched on. Upstream listened on the whole network without a password.
- Requests from other websites and unexpected host names are refused.
- A failing feature logs the error and switches itself off instead of taking the
  game with it.
- First start: Bass Rattle on at a moderate level, camera Auto, screen shake off,
  LAN access off.
- Logs moved to `radiox\logs`.

### Removed

- ReplayGain normalization for local files, because permission to distribute that
  contribution under GPL-3.0 is unconfirmed. Spotify normalization is unaffected.
- The small previous / play / next buttons in the Tidal and YouTube Music view;
  the buttons at the top replace them.

### Known limitations

- The default camera order and the FH5 bindings named in the documentation come
  from published guides and may not match your setup. The menu path for
  unbinding Forza Link is unverified.
- A forced close of the game starts the next session in safe mode.
- Forza Horizon 6 is untested in this edition.
