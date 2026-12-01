# Changelog

Versions follow [semantic versioning](https://semver.org).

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
