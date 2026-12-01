# Bass shake (optional)

Shakes the screen edges, and the mirrors once you place them, in time with the
radio mod's Bass Rattle. Off by default. The radio and the rattle work without
it.

**Single-player / offline only.** This needs ReShade **with full add-on
support**, which ReShade itself intends for offline use.

## Install

The RadioX app's install page does all of this, including enabling the effect.
By hand:

1. Install ReShade (the add-on support version) for your game, following
   ReShade's own instructions.
2. Close the game.
3. Copy `RadioXRattle.addon64` next to `ForzaHorizon5.exe`.
4. Copy `BassShake.fx` into `reshade-shaders\Shaders\`. It uses `ReShade.fxh`,
   which comes with ReShade's standard shaders.
5. Start the game. In the radio dashboard open **Car Audio** and switch on
   **Screen shake**.
6. Open the ReShade overlay and enable the **BassShake** effect.

## Windows

The glass areas work without setup: the chase camera keeps every car in the same
place, and inside views use the top and sides of the picture. In the BassShake
settings, tick **Outline the window and mirror areas** to see them, and adjust
**Window shake** for strength.

## Set up the mirrors

In the BassShake settings, raise **Preview** to see the shake without music, tick
**Outline the mirror rectangles** and set x, y, width and height for each mirror.
A width of 0 leaves a mirror off. Set **Screen edge shake** to 0 if the moving
HUD bothers you. Return Preview to 0 when done.

## Switch it off

Turn off **Screen shake** in the dashboard, press the safe mode hotkey
(Ctrl+Shift+F12), or untick the effect in ReShade.

## Uninstall

Delete `RadioXRattle.addon64` and `BassShake.fx`. Leave ReShade as it is.

## License

GPL-3.0-only (`LICENSE`). Built against the ReShade headers, copyright Patrick
Mours (`reshade-BSD-3-Clause.txt`).
