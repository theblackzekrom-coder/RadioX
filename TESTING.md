# RadioX in-game test checklist – 1.0.0-rc1

Work top to bottom and stop at the first failure: each step relies on the ones
above it. Play **offline / single-player** throughout.

**When something fails, "send me the bundle"** means: dashboard > **Safety and
access** > **Export debug bundle**, plus the step number and what you saw. If the
dashboard is not available, send `radiox\logs\`.

`GAME` below is the folder that holds `ForzaHorizon5.exe`.

## 0. Back up and install

Work in `C:\Users\<you>\source\RadioX`.

- [ ] Close the game.
- [ ] Make a folder outside `GAME` and **copy** into it: `GAME\version.dll` and
      the whole `GAME\spotify-radio` folder (if present). Leave `dxgi.dll` and
      your ReShade files alone.
- [ ] Extract `dist\radiox-v1.0.0-rc1.zip` into `GAME`, replacing files. RadioX
      uses its own `GAME\radiox` folder, so it starts with fresh settings; the old
      `spotify-radio` folder is unused (Spotify asks you to pick the device again).

**Expect:** `GAME\version.dll` and `GAME\radiox\ui\dist` are new.
**If it fails:** Windows says a file is in use → the game is still running. No
zip in `dist` → run `scripts\stage-release.ps1`.

## 1. Radio only

- [ ] Start the game, load into free roam, open `http://127.0.0.1:8103`.
- [ ] **Expect:** "Game Ready", `v1.0.0-rc1` at the top right, no orange or red
      banner.
- [ ] Choose **Tidal** (top left). Play a song in the Tidal app, with its output
      moved in Volume mixer.
- [ ] Tune the car radio to **Streamer Mode** (switch away and back if silent).
- [ ] **Expect:** the song plays in the car, only once, with title and artist on
      the dashboard and in the game.
- [ ] Open the pause menu, wait 5 s, close it. **Expect:** the music pauses and
      resumes.
- [ ] Switch to another station and back. **Expect:** only that station, then
      your music again.

**If it fails:** game does not start → restore the backup, send me the logs and
anything in Windows Event Viewer > Application. Page does not open → send the
log. Silence → note whether the dashboard shows the song, send the bundle.

## 1b. Any app

- [ ] Choose **Any app**, play something in a player other than Tidal (a browser,
      VLC, foobar2000…), and click it in the list.
- [ ] **Expect:** it plays on Streamer Mode with a title; Next on the dashboard
      skips; opening the pause menu pauses the player.
- [ ] If you have a player without Windows media controls, try it too. **Expect:**
      its window title as the track; skip works if the player supports it.
- [ ] Try **All PC audio except the game**. **Expect:** you hear other apps, never
      the game's own sound echoed.
- [ ] Switch back to **Tidal**.

**If it fails:** send me the bundle and the player's name. Skip or pause ignored
by one player may be that player's limitation.

## 2. Exit and restart (crash detector)

- [ ] Quit the game **normally** from its menu. Start it again and open the
      dashboard.
- [ ] **Expect:** no safe mode banner.

**If it fails** (it says the last session did not end cleanly): send me the bundle
and say how you quit. Press **Turn safe mode off** and continue.

## 3. Skip – keyboard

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

## 4. Skip – media keys

- [ ] Media **Next** and **Previous** with the game focused.
- [ ] **Expect:** exactly one skip per press.

**If it fails:** two skips → turn **Media keys** off and tell me. None → send the
bundle.

## 5. Skip – controller, one button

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

## 6. Data Out and car name

- [ ] FH5: **Settings > HUD and Gameplay > Data Out** On, `127.0.0.1`, port
      `5300`.
- [ ] Drive, then open **Car Audio**.
- [ ] **Expect:** packets per second well above 0, "Last car ID" set, and the
      right year, make and model.
- [ ] Change car. **Expect:** the name follows.

**If it fails:** "No Data Out packets" → recheck the settings, close telemetry
tools, restart the game; send the bundle. Wrong or missing name → send me the car
you drove and the ID shown.

## 7. Camera order calibration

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

## 8. Bass Rattle by ear – three cars

Use a bass-heavy song. On each car, listen from the driver view and the chase
view.

| Car | Looseness shown | Expect |
| --- | --- | --- |
| 1969 Dodge Charger R/T (classic muscle) | about 170% | clearly loose, rattles often |
| 2018 McLaren 720S Coupé (modern supercar) | about 50% | subtle, rare |
| 2017 Ford F-150 Raptor (truck) | about 125% (one listing of this truck uses the class fallback) | in between, closer to the Charger |

- [ ] Interior: doors, dash and mirrors audible. Exterior: duller, trunk and
      plate.
- [ ] Rattles stop when the music pauses and never sound on other stations.
- [ ] **Test rattle sweep** is audible and clean (no clicks or crackle).
- [ ] Switch **Bass rattle** off and on.
- [ ] No frame drops or audio dropouts with it on.

**If it fails:** too strong or weak → note the deadening value that sounds right
and which emitters annoy you. Crackle or dropouts → send the bundle and say
whether it stops with rattle off.

## 9. Safe mode hotkey

- [ ] In the game press **Ctrl+Shift+F12**.
- [ ] **Expect:** rattle stops at once; Ctrl+N and D-pad Left no longer skip;
      music continues; orange banner on the dashboard.
- [ ] **Turn safe mode off** → rattle and skip work again.
- [ ] Optional crash test: end the game from Task Manager, start it again.
      **Expect:** safe mode, "did not end cleanly". Turn it off.

**If it fails:** hotkey ignored → check no overlay uses F12, try another hotkey
under the sliders icon, send the bundle.

## 10. Phone and LAN with PIN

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

## 11. Screen shake (optional, last)

- [ ] Follow the README in `GAME\optional\bass-shake\`.
- [ ] Switch **Screen shake** on under Car Audio, enable BassShake in ReShade,
      raise Preview, place the mirrors, set Preview to 0.
- [ ] **Expect:** shake follows bass; stops with safe mode and with the switch.

**If it fails:** no shake → is it the add-on build of ReShade? Send `ReShade.log`
and the bundle. Skipping this step does not block the release.

## 12. Release

If everything above passed (step 11 may be skipped):

- [ ] If you changed anything (for example the default camera order), commit it.
- [ ] If the GitHub CLI is not set up yet: `winget install --id GitHub.cli` (accept
      the Windows prompt), then `gh auth login`.
- [ ] In the repository, with the game closed:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\release.ps1
```

(Add `-CreateFork` if the RadioX repository does not exist yet.) The script
rebuilds, runs all tests, then creates a **draft** release. Review it on GitHub,
check the checksum, and publish it yourself.

**If it fails:** it prints the reason; nothing is published. Send me the output.

To go back to your previous setup at any time: close the game and copy your backup
over `GAME`.
