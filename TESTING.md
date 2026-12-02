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

Play **offline / single-player** only (never online with the mod loaded). The
haptics, cabin sound and rumble hooks were built and tested offline with stand-in
programs; nothing here has been checked inside FH5 yet. Use Avalon and the 1997
Volvo 850 R.

What FH5 does: it rumbles through **Windows.Gaming.Input** (`IGamepad::put_Vibration`);
it does not import `XInputSetState` at all. RadioX hooks both. If the Haptics
diagnostic in step 6c says "none seen yet" while you drive, that is the first
thing to report.

### 6a. Data Out card clears

- [ ] Open **Car Audio** before turning Data Out on. **Expect:** a "Set up Data
      Out" card with five steps and the port; the same card in the app's Car tab.
- [ ] FH5 **Settings > HUD and Gameplay > Data Out** On, `127.0.0.1`, port `5300`,
      packet format **Car Dash** if there is a choice.
- [ ] Drive. **Expect:** within a second the card is replaced by the detected car,
      type, year and "Cabin profile: Sedan" (Volvo). No manual setup.
- [ ] Pause for 5 s: the card returns; drive again: it goes.

**If it fails:** "cannot be read: N bytes" → send me N. Nothing arrives → recheck the
steps and close telemetry tools.

### 6b. Music plays in menus

- [ ] With the radio playing, open the pause menu and the map. **Expect:** the music
      keeps playing (the default).
- [ ] Gear > Menu playback > **Pause in menus**: it pauses in menus; set it back to
      **Keep playing**. An old settings file that said "pause" is switched once to
      Keep playing when the new build first starts; choosing Pause afterwards sticks.
- [ ] Click the **gear** (bottom right) while the game is running and the dashboard
      says "Game Ready". **Expect:** the full options open. (The gear is hidden for
      a few seconds after the game starts, until the mod is ready.)

### 6c. Haptics diagnostic

Car Audio > **Haptics diagnostic**.

- [ ] **Controller** names what is connected and how. Your wired controller was
      detected on the build PC as an Xbox/XInput-class device, not a DualSense;
      check what it says with the pad you will use.
- [ ] **Active path** says "Rumble merge" or "DualSense audio haptics".
- [ ] Drive. **Game rumble API** should say **Windows.Gaming.Input** and the calls
      per second should be well above 0 (it rises on rumble). If it says XInput the
      game uses that instead; if it stays "none seen yet", stop and send the bundle.
- [ ] The Game / Music / Merged levels move: bump a kerb (game), play bass (music).
- [ ] Safe mode (Ctrl+Shift+F12): haptics say "Off in safe mode"; the game's rumble
      is unchanged.

### 6d. Feel test and timing calibration

- [ ] Play the radio, then **Feel test**: a steady kick at 100 BPM is played through
      the radio and the controller for up to two minutes.
- [ ] Move **Shift haptics** (−50 to +250 ms) until the thump lands with the kick, or
      press **Tap along** eight times in time with the kicks (or press the camera button, RB or Tab: it counts as a tap while the test runs). **Expect:** the offset
      is saved and survives a restart. **Stop test** ends it.
- [ ] Repeat if you switch between a wired and a Bluetooth controller (each path has
      its own offset).

### 6e. DualSense (only if it is a DualSense)

- [ ] Wired by USB with the radio playing: **Active path** = DualSense audio
      haptics, and the endpoint ("Wireless Controller") is named. The speaker stays
      silent (the music is never sent to it).
- [ ] If it says the endpoint is missing or blocked, follow the note shown: in Steam,
      Forza Horizon 5 > Properties > Controller > Disable Steam Input (or turn off
      PlayStation Configuration Support), restart the game.
- [ ] Feel the texture: sub bass as low pulses, kicks as sharp taps, rattles as a
      fine buzz. Adjust **Actuator range** if it feels thin or buzzy.
- [ ] Battery and heat: note how the controller feels after 20 minutes.
- [ ] Bluetooth: expect rumble only.

### 6f. Drive with Avalon in the Volvo 850 R

- [ ] Interior view: fuller, more bass, a little room; exterior view: heard through
      the body, bass bleeding out, rattles more prominent. The switch is smooth.
- [ ] Controller haptics follow the bass and kicks and land with the beat.
- [ ] **Crash into a wall** and drive **off-road**: the game's rumble dominates and
      the music rumble steps back, then returns. The Haptics diagnostic shows the game
      level rising and the Merged level following it.
- [ ] Pause menu: haptics stop (Off in menus).

### 6g. Rattle level

- [ ] Interior, Avalon: rattles clearly audible, not silly. Move **Rattle level
      against the music** (default +6 dB) and tell me the value that sounds right.
- [ ] Rough road: more rattle; at high speed they are harder to hear.
- [ ] Rattles stop when the music pauses and never sound on other stations.
- [ ] **Test rattle sweep** is audible and clean. No dropouts with everything on.

### 6h. Camera order and presets

- [ ] Camera mix **Auto**; default chase view then **F9**; press the camera button six
      times: "Tracking" matches (see the calibration steps in the README).
- [ ] **Playing through**: TV speakers, Headphones, Soundbar with sub, Bass shaker;
      none clips. **Aftermarket system** adds a big sub boost.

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
