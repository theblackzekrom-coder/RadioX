# RadioX in-game test checklist – 1.0.0-rc2

**New since that run, check them (section 6):** menu music, the dashboard gear
button, Data Out setup help, controller haptics, cabin acoustics, rattle level and
road response. Also redone: the smaller HUD and bass sensitivity. Screen shake is
now experimental and off by default.

**Already seen working once** (1 December 2026, FH5 Steam, ReShade on, HDR
display, Tidal): install over spotify-radio from the app, startup without safe
mode, radio audio, the HUD in Always mode with album art and progress beside the
speedometer, HUD hidden in the pause menu and on another station, Ctrl+N. Data
Out was off. Nothing else has been checked in game.

Work top to bottom and stop at the first failure: each step relies on the ones
above it. Play **offline / single-player** throughout.

**When something fails, "send me the bundle"** means: the app's Safety page or the
dashboard's **Safety and access** > **Export debug bundle**, plus the step number
and what you saw. If neither is available, send `GAME\radiox\logs\`. For the app,
also send `%LOCALAPPDATA%\RadioX\companion.log`.

`GAME` is the folder that holds `ForzaHorizon5.exe`. Work in
`%USERPROFILE%\source\RadioX`.

## 0. Back up and install

- [ ] Close the game.
- [ ] Copy `GAME\version.dll` and the folders `GAME\radiox` and
      `GAME\spotify-radio` (those that exist) to a backup folder outside `GAME`.
      Leave `dxgi.dll` and your ReShade files alone.
- [ ] Extract `dist\radiox-v1.0.0-rc2.zip` into a new folder outside `GAME`, run
      **Install RadioX.cmd** there and press **Install or update**.

**Expect:** `GAME\radiox\app\RadioX.exe` exists.
**If it fails:** the install page's message and
`%LOCALAPPDATA%\RadioX\companion.log`; you can also extract the zip straight into
`GAME`. A file in use → the game or app is still running. No zip in
`dist` → run `scripts\stage-release.ps1`.

### Baseline – only if the new build fails

`dist\radiox-rc1-baseline.zip` is the build from before this round. If step 1 fails,
close the game, extract it into `GAME`, and repeat step 1. **Tell me whether the
baseline works**: that shows whether the new work broke it. Then return to the rc2
zip only if asked.

## 1. Radio only

- [ ] Start the game, load into free roam, open `http://127.0.0.1:8103`.
- [ ] **Expect:** "Game Ready", `RadioX v1.0.0-rc2`, no orange or red banner.
- [ ] Source **Any app**. Play a song in Tidal (output moved in Volume mixer).
- [ ] Tune the car radio to **Streamer Mode** (switch away and back if silent).
- [ ] **Expect:** the song in the car, only once, title and artist on the dashboard
      and in game.
- [ ] Pause menu for 5 s. **Expect:** music pauses and resumes.
- [ ] Switch station and back. **Expect:** only that station, then your music.
- [ ] Quit the game normally, start it again. **Expect:** no safe mode banner.

**If it fails:** game does not start → baseline step above, send the logs and any
Event Viewer > Application entry. Safe mode after a normal quit → send the bundle
and how you quit; turn safe mode off and continue.

## 2. Source cleanup

- [ ] **Expect** the source list: Any app, Spotify Connect, AirPlay, Local files,
      Internet radio, and the original game audio. No Tidal or YouTube Music.
- [ ] Auto with **Tidal**: it says "Auto: TIDAL".
- [ ] Pause Tidal, play a video or music in a **browser**. **Expect:** Auto moves to
      the browser; its audio is in the car. Play Tidal again with the browser still
      playing → back to Tidal (favourite).
- [ ] Open the game menu with music playing, close it. **Expect:** same app resumes.
- [ ] A **title-only player** (one without Windows media controls): pick it under
      Change app. **Expect:** window title as the track; Next skips if the player
      supports it. Then choose **Auto** again.
- [ ] Spotify Connect: pick RadioX in Spotify. **Expect:** audio once only.

**If it fails:** Auto picks the wrong thing or nothing → send the bundle and which
apps were playing. Skip ignored by one player may be that player.

## 3. Skip controls

### 3a. Keyboard

In free roam, game window focused.

- [ ] **Ctrl+N** → next song, short rising sound.
- [ ] More than 3 s into a song, **Ctrl+B** → restarts it. Press again within
      3 s → previous song.
- [ ] Hold **Ctrl+N** → one skip only.
- [ ] Pause menu, **Ctrl+N** → track changes and **stays paused**.
- [ ] Check the car does nothing unexpected on Ctrl, N or B.

**If it fails:** nothing happens → check safe mode and that the dashboard's own
Next button works; send the bundle. The game reacts to a key → tell me what it
did, and rebind under the sliders icon. Pause does not hold → say which source.

### 3b. Media keys

- [ ] Media **Next** and **Previous** with the game focused.
- [ ] **Expect:** exactly one skip per press.

**If it fails:** two skips → turn **Media keys** off and tell me. None → send the
bundle.

### 3c. Controller, one button

- [ ] In FH5's controller settings, **unbind Forza Link** (D-pad Left). I could
      not verify the menu path: **write down the path you used**.
- [ ] Tap **D-pad Left** → next song when you let go.
- [ ] Hold it about a second, release → restart or previous.
- [ ] Tap while steering at speed: comfortable, no in-game side effect.
- [ ] Alt+Tab away, press it, come back → no skip.
- [ ] Optional: set **Skip with: Two buttons** and try right stick click + D-pad
      Down / Left (the horn sounds). Set it back.
- [ ] Optional: map a back paddle to Ctrl+N in Steam Input.

**If it fails:** nothing → is Steam Input on for the game, and does the dashboard
warn? Send the bundle and your controller model. Forza Link still opens → say
whether the game let you unbind it.

## 4. Companion app

- [ ] Run `GAME\radiox\app\RadioX.exe` (SmartScreen: More info > Run anyway).
- [ ] **Expect:** it connects, shows the song with art and a moving progress bar;
      Prev / Play-Pause / Next work; each page shows the same settings as the
      dashboard; changing one shows on the dashboard.
- [ ] Task Manager > Details: **Expect** RadioX.exe memory under 40 MB, CPU 0 most
      of the time. Minimise it and look again.
- [ ] Close the window. **Expect:** it stays in the tray; the tray menu skips and
      Show brings it back. Start the exe again → the same window, not a second one.
- [ ] Quit the game with the app open. **Expect:** "Game not running"; start the
      game → it reconnects by itself.
- [ ] Turn on **Start with the game**, quit the game. **Expect:** the app exits.
      With **Start with Windows** also on, it goes to the tray instead. Sign out and
      in: it is in the tray. Turn both off again if you do not want them.
- [ ] Safety page > Export debug bundle saves a zip where you choose.

**If it fails:** send `%LOCALAPPDATA%\RadioX\companion.log`, a screenshot and the
Task Manager numbers.

## 5. Now Playing HUD

Do this with ReShade as you normally run it, then (optional) once without it
(rename `dxgi.dll` while the game is closed, and rename it back after).

- [ ] Data Out on (see 6a). HUD **On track change**; skip. **Expect:** the strip
      left of the speedometer for about 6 s, with art and progress, not covering the
      speedometer.
- [ ] **Preview** from the app while parked → 10 s.
- [ ] **Always**: it stays, progress moves; **Off**: gone.
- [ ] **Expect hidden** in the pause menu, map, photo mode, another radio station
      and after Alt+Tab. Note any screen where it stays.
- [ ] Try position, size, opacity and colour. A Japanese or emoji title shows no
      boxes.
- [ ] Play for 10 minutes with it on: no stutter, flicker or lost input; the Steam
      or Discord overlay still works.

**If it fails:** not visible → your display mode (full screen, borderless,
windowed) and the bundle. Covers the speedometer → a screenshot and your
resolution. Stutter or flicker → set it Off and say whether that fixes it.

## 6. Car Audio

Play **offline / single-player** only. Haptics and the cabin sound were built and
tested offline without the game running (stand-in game, synthetic and captured
audio); nothing in this section has been checked inside FH5 yet. Use a bass-heavy
song (Avalon) and the 1997 Volvo 850 R for the ear tests.

### 6a. Data Out setup card

- [ ] Open **Car Audio** before turning Data Out on. **Expect:** a "Set up Data
      Out" card with five steps and the port; the same card in the app's Car tab.
- [ ] Follow it: FH5 **Settings > HUD and Gameplay > Data Out** On, IP
      `127.0.0.1`, port `5300`, packet format **Car Dash** if there is a choice.
- [ ] Drive. **Expect:** within a second the card disappears and a line shows the
      detected car, its type and year, and "Cabin profile: ..." (the Volvo says
      Sedan). You should not have to configure anything by hand.
- [ ] Pause the game for 5 s. **Expect:** the card returns (packets only flow while
      driving) and goes away when you drive again.
- [ ] Optional: close the card's cause on purpose (run another tool on port 5300
      and restart the game). **Expect:** it names the program holding the port.

**If it fails:** "cannot be read: N bytes" → send me N and the format you chose.
Nothing arrives → recheck the steps, close telemetry tools, restart the game.

### 6b. Camera order calibration

- [ ] Car Audio: camera mix **Auto**.
- [ ] Switch the game to its default chase camera (far), press **F9**.
- [ ] Press the camera button (RB or Tab) one step at a time, six or more times.
      After each press compare "Tracking: …" with what you see.
- [ ] **Expect:** they match through a full cycle, interior views say interior.
- [ ] In a menu, press RB or Tab, close it. **Expect:** tracking unchanged.

**If it fails:** write down the game's real order starting from the default view.
Close the game, set `cameraOrder` (and `cameraDefault` if the default view
differs) in `GAME\radiox\options.json` using `chase_near`, `chase_far`,
`driver`, `cockpit`, `hood`, `bumper`, and retest. **Send me that order** so I can
make it the default.

### 6c. Music in menus

- [ ] With the radio playing, open the pause menu and the map. **Expect:** the
      music keeps playing (this is the default again).
- [ ] Dashboard gear > Menu playback > **Pause in menus**, open a menu.
      **Expect:** it pauses; resume when closed. Switch back to **Keep playing**.

### 6d. The settings (gear) button

- [ ] Click the gear at the bottom right of the dashboard. **Expect:** the full
      options panel opens (language, menu playback, race start, equalizer...).
      Check it with the Car Audio, HUD and Safety panels open too.

**If it fails:** tell me what happens (nothing, a blank panel, an error) and whether
the game was running and attached. The gear only shows while the game is attached
to the mod.

### 6e. Controller haptics

Use an Xbox controller (or a DualSense in Steam Input / XInput mode).

- [ ] Car Audio > Controller haptics: **on**, status "Hooked into the game's
      rumble" once you are driving. If it says "does not use XInput rumble", stop
      here and send the bundle: nothing was changed.
- [ ] **Feel test (10 s)**: a rising pulse sweep, then kicks. **Expect:** heavy
      pulses in the left motor, buzz in the right, then four to six kicks.
- [ ] Drive with Avalon. **Expect:** bass thumps in your hands on the beat (not
      after it). Raise **Intensity**; try **Kicks only** and **Sub vs rattle**.
- [ ] **Crash into a wall.** **Expect:** the game's own heavy rumble dominates and
      the music rumble steps back; it returns a moment later.
- [ ] Drive off-road. **Expect:** the game's rumble stays obvious.
- [ ] Open the pause menu. **Expect:** haptics stop (Off in menus is on).
- [ ] Safe mode (Ctrl+Shift+F12): haptics stop; the game's rumble is unchanged.
- [ ] Wireless: note the battery drain.

**If it fails:** nothing felt → status text and bundle. Rumble feels late or early
→ send me which, I will move the latency setting (`haptics.latencyMs`). Rumble
flickers or fights the game → switch haptics off and send the bundle.

### 6f. Interior and exterior sound

- [ ] Camera Auto. Chase view: the music sounds muffled, as if heard through the
      body; bass bleeds out.
- [ ] Tab to the driver view: fuller, more bass, a little room. Switch back and
      forth: the change is smooth, with no click.
- [ ] Convertible (e.g. a Spyder): little cabin gain, more outside sound.
- [ ] Cabin profile line shows the chosen profile; try an override.
- [ ] No clipping or pumping on loud songs.

### 6g. Rattles by ear

Use a bass-heavy song. On each car, listen from the driver view and the chase
view.

| Car | Looseness shown | Expect |
| --- | --- | --- |
| 1969 Dodge Charger R/T (classic muscle) | about 170% | clearly loose, rattles often |
| 2018 McLaren 720S Coupé (modern supercar) | about 50% | subtle, rare |
| 2017 Ford F-150 Raptor (truck) | about 125% (one listing of this truck uses the class fallback) | in between, closer to the Charger |

- [ ] Volvo 850 R, interior, Avalon: rattles **clearly audible** but not silly.
      If not, move **Rattle level against the music** (default +6 dB) and tell me
      the value that sounds right.
- [ ] Interior: doors, dash and mirrors audible. Exterior: duller, trunk and
      plate more prominent.
- [ ] Rough road (gravel, bumps): more rattle, even at lower volume. At high speed
      the rattles get harder to hear.
- [ ] Rattles stop when the music pauses and never sound on other stations.
- [ ] **Test rattle sweep** is audible and clean (no clicks or crackle).
- [ ] No frame drops or audio dropouts with it on.

### 6h. Output presets

- [ ] **Playing through**: TV speakers (default), Headphones, Soundbar or speakers
      with sub, Bass shaker. Each should sound sensible, none should clip.
- [ ] **Aftermarket system** adds a big sub boost; switch it off again.
- [ ] On TV speakers the bass should be perceivable (harmonics), not only felt.

## 7. Safe mode hotkey

- [ ] In the game press **Ctrl+Shift+F12**.
- [ ] **Expect:** rattle stops at once; Ctrl+N and D-pad Left no longer skip;
      music continues; orange banner on the dashboard.
- [ ] **Turn safe mode off** → rattle and skip work again.
- [ ] Optional crash test: end the game from Task Manager, start it again.
      **Expect:** safe mode, "did not end cleanly". Turn it off.

**If it fails:** hotkey ignored → check no overlay uses F12, try another hotkey
under the sliders icon, send the bundle.

## 8. Phone and LAN with PIN

- [ ] Confirm that **before** switching it on, your phone cannot open
      `http://<PC IP>:8103`.
- [ ] **Safety and access** > **Allow LAN access**. Allow private networks if
      Windows asks.
- [ ] Phone: open the shown address → PIN page. Wrong PIN is refused; right PIN
      opens the dashboard.
- [ ] Skip from the phone. Close the browser, reopen: no PIN needed.
- [ ] Switch LAN access off → the phone loses access.

**If it fails:** no connection → same Wi-Fi? firewall entry for Forza on private
networks? send the bundle and the address shown. **Dashboard opens on the phone
without a PIN → stop, switch LAN off and tell me.**

## 9. Screen shake (experimental, optional, last)

- [ ] Follow the README in `GAME\optional\bass-shake\`.
- [ ] Switch **Screen shake** on under Car Audio, enable BassShake in ReShade,
      raise Preview, place the mirrors, set Preview to 0.
- [ ] **Expect:** shake follows bass; stops with safe mode and with the switch.

**If it fails:** no shake → is it the add-on build of ReShade? Send `ReShade.log`
and the bundle. Skipping this step does not block the release.

## 10. Release

If everything above passed (steps 8 and 9 may be skipped):

- [ ] If you changed anything (for example the default camera order), commit it.
- [ ] Merge `feature/app-cleanup-hud` into `main`:
      `git checkout main; git merge --ff-only feature/app-cleanup-hud`.
- [ ] With the game closed:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\release.ps1
```

The script rebuilds, runs all tests, then creates a **draft** release. Review it on
GitHub, check the checksum, and publish it yourself.

**If it fails:** it prints the reason; nothing is published. Send me the output.

To go back at any time: close the game and copy your backup over `GAME`.
