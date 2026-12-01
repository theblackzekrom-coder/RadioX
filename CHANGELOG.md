# Changelog

Versions follow [semantic versioning](https://semver.org).

## [1.0.0-rc1] - 2026-12-01

First release candidate of **spotify-radio – Tidal & Car Audio Edition**, a
modified version of matkhl/FH6-Spotify-Radio. Please report problems with a
debug bundle.

### Added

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

- **The dashboard listens on this PC only** (`127.0.0.1`) until LAN access is
  switched on. Upstream listened on the whole network without a password.
- Requests from other websites and unexpected host names are refused.
- A failing feature logs the error and switches itself off instead of taking the
  game with it.
- First start: Bass Rattle on at a moderate level, camera Auto, screen shake off,
  LAN access off.
- Logs moved to `spotify-radio\logs`.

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
