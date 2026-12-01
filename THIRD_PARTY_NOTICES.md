# Third-party notices

**RadioX** is a modified version (a fork) of
[matkhl/FH6-Spotify-Radio](https://github.com/matkhl/FH6-Spotify-Radio)
("spotify-radio"), copyright (c) 2026 matkhl, based on commit
`6dfae72`. The whole is distributed under **GPL-3.0-only**; see `LICENSE`.

It is not the official upstream mod, and matkhl is not responsible for it.

## Changes from the upstream version

Modified between November and December 2026 (see `CHANGELOG.md` and the Git
history):

- Renamed to RadioX; the install folder is `radiox`.
- Playback of any app on the game PC by capturing it, with Tidal and YouTube
  Music presets.
- Car Audio: bass rattle, camera tracking, car lookup, Data Out diagnostic and
  an optional ReShade screen shake.
- Skip controls (controller, keyboard, media keys, dashboard).
- Safe mode, fail-closed features, rotating logs, debug bundle.
- Dashboard bound to this PC by default, with optional PIN-protected LAN access.
- **Removed:** ReplayGain volume normalization for local files (see below).

## Removed contribution

Upstream's notice says that the ReplayGain contribution by de-odex in
`bridge/src/local_file_source.cpp` and `.h` still needs written permission to be
distributed under GPL-3.0-only. We found no record of that permission, so this
edition **does not include that code**: it was removed from the source and the
release is built without it. Spotify's own loudness normalization is a feature of
librespotclib and is unaffected. The upstream Git history, which this
repository's history includes, still contains the removed code as upstream
published it.

## Linked libraries (compiled into version.dll)

| Component | License | Text |
| --- | --- | --- |
| [librespotclib](https://github.com/matkhl/librespotclib) at `85a8d175897356186fe0fcb5dc99a6eb8874db7c`, (c) 2026 matkhl | MIT | `LICENSES/librespotclib-MIT.txt`, `LICENSES/librespotclib-notices.txt` |
| – adapts [librespot](https://github.com/librespot-org/librespot), Paul Lietar and contributors | MIT | `LICENSES/librespot.txt` |
| – C++ port of [shannon](https://crates.io/crates/shannon) 0.2.0, Paul Lietar | MIT | `LICENSES/shannon.txt` |
| – [JSON for Modern C++](https://github.com/nlohmann/json) 3.11.3, Niels Lohmann | MIT | `LICENSES/nlohmann-json.txt` |
| – [stb_vorbis](https://github.com/nothings/stb) 1.22, Sean Barrett and contributors | MIT | `LICENSES/stb.txt` |
| [airplayclib](https://github.com/matkhl/airplayclib) at `fe832c7885753f0d84eefc01b39b91c33b0b6358`, (c) 2026 matkhl | GPL-3.0-only | `LICENSE`, `LICENSES/airplayclib-notices.txt` |
| – FairPlay code based in part on [PlayFair](https://github.com/EstebanKubata/playfair), Esteban Kubata and contributors | GPL-3.0 | `LICENSE` |
| – Apple Lossless Audio Codec, (c) 2011 Apple Inc. | Apache-2.0 | `LICENSES/alac-Apache-2.0.txt` |
| [cpp-httplib](https://github.com/yhirose/cpp-httplib) 0.45.0, Yuji Hirose | MIT | `LICENSES/cpp-httplib.txt` |
| [miniaudio](https://github.com/mackron/miniaudio) 0.11.25, David Reid | MIT No Attribution (chosen) | `LICENSES/miniaudio.txt` |

The Microsoft C++ runtime is linked statically under the Visual Studio license
terms.

## Adapted source

`bridge/src/tidal_source.cpp` and `.h` are adapted from
[g0ldyy/fh6-universal-radio](https://github.com/g0ldyy/fh6-universal-radio),
`src/sources/external_audio_source.cpp` and
`src/sources/external_media_session.cpp`, GPL-3.0, copyright its contributors.
Modified in November 2026: per-process loopback capture instead of endpoint
loopback, Windows-side format conversion, app-matched media-session selection,
and integration with this project's AudioSource interface.

## Dashboard (compiled into radiox/ui)

| Component | License | Text |
| --- | --- | --- |
| [Svelte](https://github.com/sveltejs/svelte) 5.55.7 runtime | MIT | `LICENSES/svelte-MIT.txt` |
| [clsx](https://github.com/lukeed/clsx) 2.1.1 | MIT | `LICENSES/clsx-MIT.txt` |
| [esm-env](https://github.com/benmccann/esm-env) 1.2.2 | MIT | `LICENSES/esm-env-MIT.txt` |

The Spotify mark drawn in the dashboard appears to come from the
[Font Awesome Free](https://fontawesome.com/license/free) brand icons by
Fonticons, Inc., CC BY 4.0, recoloured by upstream. The dashboard loads the
Inter and Material Symbols fonts from Google Fonts at run time; they are not
distributed with this project. The images in `bridge/logos` and
`bridge/ui/public` are upstream's and are distributed with its source.

## Companion app (RadioX.exe)

The app in `companion/` is written in Rust. Its user interface uses
[Slint](https://slint.dev) 1.19, copyright SixtyFPS GmbH, **under the
GPL-3.0-only** option of Slint's licenses (`LICENSE`). Every other crate
compiled into the exe, with its license and license texts, is listed in
`LICENSES/rust-crates.txt`.

## Data

`bridge/data/cars.json` (shipped as `radiox/cars.json`) is converted from
`fh5/cars.json` in
[gradbradice/forza-car-db](https://github.com/gradbradice/forza-car-db) at commit
`ad1097ed37cf04a838f47252210530c8774d4f82`, copyright (c) 2026 bradice, MIT
(`LICENSES/forza-car-db-MIT.txt`). That project states it is based on game data.

## ReShade add-on

`RadioXRattle.addon64` is built against the headers of
[ReShade](https://github.com/crosire/reshade) v6.8.0, copyright Patrick Mours,
BSD-3-Clause OR MIT; the BSD-3-Clause text is in
`LICENSES/reshade-BSD-3-Clause.txt`. ReShade itself is not distributed.
`BassShake.fx` includes `ReShade.fxh` from the user's own installation.

## Source code

The complete corresponding source of a release is this repository at the
release's tag, plus librespotclib and airplayclib at the commits above. The
release page attaches archives of both libraries.

## Trademarks

Forza Horizon, Spotify, AirPlay, TIDAL, YouTube Music, Discord and ReShade are
names or trademarks of their respective owners. This project is unofficial and is
not affiliated with or endorsed by Microsoft, Playground Games, Spotify AB, Apple
Inc., TIDAL, Google or Discord.
