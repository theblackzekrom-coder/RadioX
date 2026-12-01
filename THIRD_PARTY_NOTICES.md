# Third-party notices

spotify-radio is copyright (c) 2026 matkhl.

Except for the pending contributor permission noted below, this project is
intended for distribution under GPL-3.0-only. See `LICENSE`.

The source under bridge/src/local_file_source.cpp and
bridge/src/local_file_source.h contains a ReplayGain contribution by de-odex.
Written permission to distribute that contribution under GPL-3.0-only must be
confirmed before this repository is published.

This project builds against librespotclib (MIT) and airplayclib
(GPL-3.0-only). Those libraries are maintained and licensed separately.

bridge/src/tidal_source.cpp and bridge/src/tidal_source.h are adapted from
g0ldyy/fh6-universal-radio (https://github.com/g0ldyy/fh6-universal-radio),
src/sources/external_audio_source.cpp and
src/sources/external_media_session.cpp, GPL-3.0, copyright its contributors.
Modified in November 2026: per-process loopback capture instead of endpoint
loopback, Windows-side format conversion, app-matched media-session selection,
and integration with this project's AudioSource interface.

reshade/addon builds against the headers of ReShade
(https://github.com/crosire/reshade), copyright Patrick Mours, BSD-3-Clause OR
MIT. reshade/Shaders/BassShake.fx includes ReShade.fxh from the user's own
ReShade shader installation. Neither is distributed with this source.

bridge/data/cars.json (shipped as spotify-radio/cars.json) is converted from
fh5/cars.json in https://github.com/gradbradice/forza-car-db at commit
ad1097ed37cf04a838f47252210530c8774d4f82, copyright (c) 2026 bradice, MIT
(LICENSES/forza-car-db-MIT.txt). The project states it is based on game data.

Bundled third-party source:

- cpp-httplib 0.45.0, copyright Yuji Hirose, MIT. See
  LICENSES/cpp-httplib.txt.
- miniaudio 0.11.25, copyright David Reid. This project selects the MIT No
  Attribution license. See LICENSES/miniaudio.txt.

Forza Horizon, Spotify, AirPlay, TIDAL, and YouTube Music are trademarks of
their respective owners. This project is unofficial and is not affiliated with
or endorsed by Microsoft, Playground Games, Spotify AB, Apple Inc., TIDAL, or
Google.
