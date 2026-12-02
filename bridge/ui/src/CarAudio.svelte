<script>
  import { onMount, onDestroy } from 'svelte';

  // Car Audio: bass rattle controls. Talks to /api/rattle only.
  let { t = (key) => key } = $props();

  const english = {
    'rattle.title': "Car Audio",
    'rattle.enable': "Bass rattle",
    'rattle.deadening': "Sound deadening",
    'rattle.camera': "Camera mix",
    'rattle.auto': "Auto",
    'rattle.interior': "Interior",
    'rattle.exterior': "Exterior",
    'rattle.tracking': "Tracking: {view} ({mix} mix)",
    'rattle.override': "Manual override. Choose Auto to follow the camera controls.",
    'rattle.resync': "Out of step? Switch the game to its default chase camera, then press {key}.",
    'rattle.controls': "Follows {key} and controller {button} in the game window.",
    'rattle.gate.unchecked': "Without Data Out, menu presses are counted too.",
    'rattle.gate.notDriving': "Not driving: camera presses are ignored.",
    'rattle.fromTable': "Default from car type: {type}",
    'rattle.fromFallback': "Car not in the table: default from class and cylinders.",
    'rattle.unknownCar': "Car #{id}",
    'rattle.dataOut': "Data Out",
    'rattle.pps': "Packets per second",
    'rattle.lastCar': "Last car ID",
    'rattle.noPackets': "No Data Out packets — check in-game settings (127.0.0.1:{port})",
    'rattle.portBusy': "Could not open UDP port {port}. Close other telemetry tools and restart the game.",
    'rattle.notListening': "Data Out listening starts when Bass rattle is on.",
    'rattle.car': "This car's looseness",
    'rattle.carAuto': "Automatic",
    'rattle.carSaved': "Saved for this car (#{id})",
    'rattle.noCar': "No car detected yet.",
    'rattle.emitters': "Emitters",
    'rattle.mute': "Mute {name}",
    'rattle.unmute': "Unmute {name}",
    'rattle.level': "{name} level",
    'rattle.sample': "sample",
    'rattle.test': "Test rattle sweep",
    'rattle.testing': "Sweeping…",
    'rattle.noAudio': "The test needs the radio playing: tune the car to Streamer Mode.",
    'rattle.failed': "Could not reach the radio mod",
    'rattle.shake': "Screen shake",
    'rattle.shakeNote': "Optional. Needs ReShade with add-on support and the files in optional\\bass-shake.",
    'rattle.suppressed': "Off while safe mode is on.",
    'rattle.shakeExperimental': "Screen shake (experimental)",
    'setup.title': "Set up Data Out",
    'setup.why': "Car Audio reads the game's Data Out to know your car and whether you are driving. No packets have arrived for 5 seconds.",
    'setup.step1': "In Forza Horizon 5 open Settings > HUD and Gameplay.",
    'setup.step2': "Turn Data Out On.",
    'setup.step3': "Set Data Out IP Address to 127.0.0.1.",
    'setup.step4': "Set Data Out IP Port to {port}.",
    'setup.step5': "If there is a packet format option, choose Car Dash. Sled also works.",
    'setup.drivingOnly': "Packets only flow while you are driving. In menus and while paused none arrive, which is normal.",
    'setup.busy': "UDP port {port} is already in use by {owner}. Close it or use another port.",
    'setup.busyUnknown': "UDP port {port} is already in use by another program. Close other telemetry tools.",
    'setup.unreadable': "Data is arriving but cannot be read: {length} bytes per packet. Forza sends 232 (Sled) or 311 and 324 bytes (Dash).",
    'setup.connected': "Data Out connected",
    'setup.carLine': "{name} · {type} · {year}",
    'setup.cabinLine': "Cabin profile: {profile}",
    'haptics.title': "Controller haptics",
    'haptics.enable': "Feel the bass in the controller",
    'haptics.intensity': "Intensity",
    'haptics.balance': "Sub vs rattle buzz",
    'haptics.mode': "Bass to feel",
    'haptics.all': "All bass",
    'haptics.kicks': "Kicks only",
    'haptics.priority': "Game rumble priority",
    'haptics.priorityNote': "How strongly the game's own rumble (crashes, off-road) quiets the music rumble.",
    'haptics.offInMenus': "Off in menus and while paused",
    'haptics.test': "Feel test (10 s)",
    'haptics.testing': "Feeling…",
    'haptics.battery': "Wireless controllers use more battery with haptics on.",
    'haptics.state.active': "Hooked into the game's rumble.",
    'haptics.state.waiting': "Hooked, waiting for the game to rumble.",
    'haptics.state.off': "Off.",
    'haptics.state.safe': "Off in safe mode.",
    'haptics.state.fault': "Disabled after a fault, the game's own rumble is untouched: {fault}",
    'haptics.state.notHooked': "The game does not use XInput rumble here, so haptics are off and nothing was changed.",
    'haptics.diag': "Haptics diagnostic",
    'haptics.controller': "Controller",
    'haptics.path': "Active path",
    'haptics.pathAudio': "DualSense audio haptics",
    'haptics.pathRumble': "Rumble merge",
    'haptics.api': "Game rumble API",
    'haptics.calls': "Game rumble calls per second",
    'haptics.levels': "Levels (left, right)",
    'haptics.game': "Game",
    'haptics.music': "Music",
    'haptics.merged': "Merged output",
    'haptics.noApi': "none seen yet: drive, or press something that rumbles",
    'haptics.dsOnly': "DualSense actuators",
    'haptics.dsAllow': "Use the DualSense's audio haptics when wired by USB",
    'haptics.dsLow': "Actuator range, low",
    'haptics.dsHigh': "Actuator range, high",
    'haptics.kickMix': "Kick strength",
    'haptics.dsNote': "Wired DualSense: the music's bass drives the two actuators through the controller's audio output; the speaker is never used. Expect a little extra battery use and warmth.",
    'haptics.calibrate': "Timing",
    'haptics.calHelp': "The Feel test plays a steady kick at 100 BPM through the radio and the controller (the radio must be playing). Move the slider until the thump lands with the kick, or tap along with 8 kicks.",
    'haptics.offset': "Shift haptics",
    'haptics.tap': "Tap along",
    'haptics.stopTest': "Stop test",
    'haptics.taps': "Taps {n} of 8",
    'haptics.calSaved': "Saved: {result}",
    'cabin.title': "Car stereo",
    'cabin.enable': "Cabin acoustics",
    'cabin.output': "Playing through",
    'cabin.tv': "TV speakers",
    'cabin.headphones': "Headphones",
    'cabin.sub': "Soundbar or speakers with sub",
    'cabin.shaker': "Bass shaker",
    'cabin.aftermarket': "Aftermarket system (big sub boost)",
    'cabin.profile': "Cabin profile",
    'cabin.profileAuto': "Auto",
    'cabin.profileFor': "Chosen for {name}",
    'cabin.rattleLevel': "Rattle level against the music",
    'cabin.rattleNow': "Now {db} dB",
    'cabin.road': "Rough road",
  };

  function text(key, values = {}) {
    let out = t(key);
    if (!out || out === key) out = english[key] ?? key;
    for (const [name, value] of Object.entries(values)) out = out.replace(`{${name}}`, value);
    return out;
  }

  let open = $state(false);
  let state = $state(null);     // null until the mod answers (older mods never do)
  let message = $state('');
  let dragging = $state({});    // slider values that must not be overwritten mid-drag
  let timer;
  let sequence = 0;
  let stopped = false;

  async function request(url, payload) {
    const mine = ++sequence;
    const response = await fetch(url, payload === undefined
      ? { cache: 'no-store' }
      : { method: 'POST', headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify(payload) });
    const data = await response.json();
    if (!response.ok) throw new Error(data.error || response.statusText);
    // A slow poll must not undo a newer change.
    if (data.emitters && mine === sequence) state = data;
    return data;
  }

  async function poll() {
    try {
      await request('/api/rattle');
    } catch {
      // Offline, or the page is served by a mod without this feature.
    }
    if (!stopped) timer = setTimeout(poll, open ? 150 : 3000);
  }

  async function send(payload, url = '/api/rattle') {
    message = '';
    try {
      await request(url, payload);
    } catch (error) {
      message = error.message || text('rattle.failed');
    }
  }

  async function commit(key, payload) {
    await send(payload);
    delete dragging[key];
  }

  function toggle() {
    open = !open;
    message = '';
    clearTimeout(timer);
    poll();
  }

  const profileIds = ['coupe', 'sedan', 'hatch', 'truck', 'convertible', 'classic', 'supercar'];
  const profileNames = { coupe: 'Coupe / sports', sedan: 'Sedan', hatch: 'Hatchback',
    truck: 'Truck / SUV', convertible: 'Convertible', classic: 'Classic / muscle', supercar: 'Supercar' };
  // No Data Out packets for 5 seconds (or never): show the setup card.
  let needsSetup = $derived(state && (state.dataOut.lastAgeMs < 0 || state.dataOut.lastAgeMs >= 5000));
  let feelTesting = $derived(state?.haptics?.feelTest === true);
  let hapticsState = $derived(state?.haptics?.state ?? 'off');

  let tapMessage = $state('');
  let offsetSent = 0;

  // The timing slider moves the haptics live, a few updates a second.
  function liveOffset(value) {
    dragging.offset = value;
    const now = Date.now();
    if (now - offsetSent > 120) {
      offsetSent = now;
      send({ haptics: { offsetMs: value } });
    }
  }

  async function feelTest() {
    tapMessage = '';
    await send({}, '/api/haptics/test');
  }

  async function stopTest() {
    await send({}, '/api/haptics/test/stop');
  }

  async function tap() {
    try {
      const response = await fetch('/api/haptics/tap', { method: 'POST',
        headers: { 'Content-Type': 'application/json' }, body: '{}' });
      const data = await response.json();
      tapMessage = data.taps >= 8 ? data.result : text('haptics.taps', { n: data.taps });
    } catch {
      tapMessage = text('rattle.failed');
    }
  }

  async function test() {
    await send({}, '/api/rattle/test');
    if (state && !state.audioRunning) message = text('rattle.noAudio');
  }

  onMount(poll);
  onDestroy(() => { stopped = true; clearTimeout(timer); });
</script>

{#if state}
  <button type="button" class="rattle-toggle" class:active={open} aria-expanded={open}
          onclick={toggle}>
    <span class="material-icon" aria-hidden="true">speaker</span>
    {text('rattle.title')}
  </button>
{/if}

{#if open && state}
  <aside class="rattle-panel" aria-label={text('rattle.title')}>
    <label class="row switch">
      <strong>{text('rattle.enable')}</strong>
      <input type="checkbox" checked={state.enabled}
             onchange={(e) => send({ enabled: e.currentTarget.checked })} />
    </label>

    {#if state.suppressed}
      <p class="message warning" role="status">{text('rattle.suppressed')}</p>
    {/if}

    <label class="stack">
      <span class="row"><span>{text('rattle.deadening')}</span>
        <output>{dragging.deadening ?? state.deadening}%</output></span>
      <input type="range" min="0" max="100" step="1"
             value={dragging.deadening ?? state.deadening}
             oninput={(e) => dragging.deadening = Number(e.currentTarget.value)}
             onchange={(e) => commit('deadening', { deadening: Number(e.currentTarget.value) })} />
    </label>

    <div class="stack">
      <span>{text('rattle.camera')}</span>
      <div class="segments">
        {#each ['auto', 'interior', 'exterior'] as camera}
          <button type="button" class:active={state.cameraMode === camera}
                  aria-pressed={state.cameraMode === camera}
                  onclick={() => send({ camera })}>{text(`rattle.${camera}`)}</button>
        {/each}
      </div>
      {#if state.cameraMode === 'auto'}
        <span class="tracking">{text('rattle.tracking', { view: state.tracking.name,
          mix: text(`rattle.${state.tracking.mix}`).toLowerCase() })}</span>
        <small>{text('rattle.controls', { key: state.tracking.key, button: state.tracking.button })}</small>
        {#if state.tracking.resyncKey !== 'None'}
          <small>{text('rattle.resync', { key: state.tracking.resyncKey })}</small>
        {/if}
        {#if state.tracking.gate !== 'open'}
          <small>{text(`rattle.gate.${state.tracking.gate}`)}</small>
        {/if}
      {:else}
        <small>{text('rattle.override')}</small>
      {/if}
    </div>

    <div class="stack">
      {#if state.car.ordinal > 0}
        <strong class="car-name">{state.car.name || text('rattle.unknownCar', { id: state.car.ordinal })}</strong>
        <span class="row"><span>{text('rattle.car')}</span>
          <output>{dragging.car ?? state.car.looseness}%</output></span>
        <input type="range" min="10" max="200" step="5" aria-label={text('rattle.car')}
               value={dragging.car ?? state.car.looseness}
               oninput={(e) => dragging.car = Number(e.currentTarget.value)}
               onchange={(e) => commit('car', { carLooseness: Number(e.currentTarget.value) })} />
        {#if state.car.custom}
          <span class="row"><small>{text('rattle.carSaved', { id: state.car.ordinal })}</small>
            <button type="button" class="link"
                    onclick={() => send({ carLooseness: null })}>{text('rattle.carAuto')}</button></span>
        {:else if state.car.basis === 'table'}
          <small>{text('rattle.fromTable', { type: state.car.type || '—' })}</small>
        {:else}
          <small>{text('rattle.fromFallback')}</small>
        {/if}
      {:else}
        <small>{text('rattle.noCar')}</small>
      {/if}
    </div>

    {#if needsSetup}
      <section class="stack setup-card" data-key="dataout-setup" aria-label={text('setup.title')}>
        <h3>{text('setup.title')}</h3>
        <p>{text('setup.why')}</p>
        <div class="steps" data-key="setup-steps">
          <p>1. {text('setup.step1')}</p>
          <p>2. {text('setup.step2')}</p>
          <p>3. {text('setup.step3')}</p>
          <p>4. {text('setup.step4', { port: state.dataOut.port })}</p>
          <p>5. {text('setup.step5')}</p>
        </div>
        {#if state.dataOut.failed}
          <p class="message" role="status" data-key="setup-busy">
            {state.dataOut.portOwner
              ? text('setup.busy', { port: state.dataOut.port, owner: state.dataOut.portOwner })
              : text('setup.busyUnknown', { port: state.dataOut.port })}</p>
        {:else if state.dataOut.unparsed > 0 && state.dataOut.total === 0}
          <p class="message" role="status" data-key="setup-unreadable">
            {text('setup.unreadable', { length: state.dataOut.unparsedLength })}</p>
        {/if}
        <small>{text('setup.drivingOnly')}</small>
      </section>
    {:else}
      <section class="stack setup-ok" data-key="dataout-connected">
        <strong>{text('setup.connected')}</strong>
        {#if state.car.ordinal > 0}
          <span class="car-line">{text('setup.carLine', { name: state.car.name || text('rattle.unknownCar', { id: state.car.ordinal }),
            type: state.car.type || '—', year: state.car.year || '—' })}</span>
          <span class="cabin-line">{text('setup.cabinLine', { profile: state.cabin.profileName })}</span>
        {/if}
      </section>
    {/if}

    <section class="stack dataout">
      <h3>{text('rattle.dataOut')}</h3>
      <span class="row"><span>{text('rattle.pps')}</span>
        <output class="pps">{state.dataOut.packetsPerSecond}</output></span>
      <span class="row"><span>{text('rattle.lastCar')}</span>
        <output class="last-car">{state.dataOut.lastCarId || '—'}</output></span>
      {#if state.dataOut.failed}
        <p class="message" role="status">{text('rattle.portBusy', { port: state.dataOut.port })}</p>
      {:else if !state.dataOut.listening}
        <small>{text('rattle.notListening')}</small>
      {:else if state.dataOut.stale}
        <p class="message warning" role="status">{text('rattle.noPackets', { port: state.dataOut.port })}</p>
      {/if}
    </section>

    <section class="stack haptics" data-key="haptics" aria-label={text('haptics.title')}>
      <h3>{text('haptics.title')}</h3>
      <label class="row switch">
        <strong>{text('haptics.enable')}</strong>
        <input type="checkbox" data-key="haptics-enabled" checked={state.hapticsSettings.enabled}
               onchange={(e) => send({ haptics: { enabled: e.currentTarget.checked } })} />
      </label>
      <label class="stack">
        <span class="row"><span>{text('haptics.intensity')}</span>
          <output>{dragging.hIntensity ?? state.hapticsSettings.intensity}%</output></span>
        <input type="range" min="0" max="200" step="5" data-key="haptics-intensity"
               value={dragging.hIntensity ?? state.hapticsSettings.intensity}
               oninput={(e) => dragging.hIntensity = Number(e.currentTarget.value)}
               onchange={(e) => commit('hIntensity', { haptics: { intensity: Number(e.currentTarget.value) } })} />
      </label>
      <label class="stack">
        <span class="row"><span>{text('haptics.balance')}</span>
          <output>{dragging.hBalance ?? state.hapticsSettings.balance}%</output></span>
        <input type="range" min="0" max="100" step="5" data-key="haptics-balance"
               value={dragging.hBalance ?? state.hapticsSettings.balance}
               oninput={(e) => dragging.hBalance = Number(e.currentTarget.value)}
               onchange={(e) => commit('hBalance', { haptics: { balance: Number(e.currentTarget.value) } })} />
      </label>
      <div class="stack">
        <span>{text('haptics.mode')}</span>
        <div class="segments">
          {#each ['all', 'kicks'] as mode}
            <button type="button" data-key={`haptics-mode-${mode}`} class:active={state.hapticsSettings.mode === mode}
                    aria-pressed={state.hapticsSettings.mode === mode}
                    onclick={() => send({ haptics: { mode } })}>{text(`haptics.${mode}`)}</button>
          {/each}
        </div>
      </div>
      <label class="stack">
        <span class="row"><span>{text('haptics.priority')}</span>
          <output>{dragging.hPriority ?? state.hapticsSettings.gamePriority}%</output></span>
        <input type="range" min="0" max="100" step="5" data-key="haptics-priority"
               value={dragging.hPriority ?? state.hapticsSettings.gamePriority}
               oninput={(e) => dragging.hPriority = Number(e.currentTarget.value)}
               onchange={(e) => commit('hPriority', { haptics: { gamePriority: Number(e.currentTarget.value) } })} />
        <small>{text('haptics.priorityNote')}</small>
      </label>
      <label class="row switch">
        <span>{text('haptics.offInMenus')}</span>
        <input type="checkbox" data-key="haptics-menus" checked={state.hapticsSettings.offInMenus}
               onchange={(e) => send({ haptics: { offInMenus: e.currentTarget.checked } })} />
      </label>
      <button type="button" class="feel" data-key="haptics-test" disabled={feelTesting} onclick={feelTest}>
        {text(feelTesting ? 'haptics.testing' : 'haptics.test')}
      </button>
      <small data-key="haptics-state">{hapticsState === 'active' ? text('haptics.state.active')
        : hapticsState === 'waiting for the game' ? text('haptics.state.waiting')
        : hapticsState === 'safe' ? text('haptics.state.safe')
        : hapticsState === 'fault' ? text('haptics.state.fault', { fault: state.haptics.fault })
        : hapticsState === 'not hooked' ? text('haptics.state.notHooked')
        : text('haptics.state.off')}</small>
      <small>{text('haptics.battery')}</small>
    </section>

    <section class="stack haptics-diag" data-key="haptics-diag" aria-label={text('haptics.diag')}>
      <h3>{text('haptics.diag')}</h3>
      <span class="row"><span>{text('haptics.controller')}</span>
        <output data-key="diag-controller">{state.controller.type} ({state.controller.connection})</output></span>
      <span class="row"><span>{text('haptics.path')}</span>
        <output data-key="diag-path">{state.haptics.path === 'dualsense-audio' ? text('haptics.pathAudio') : text('haptics.pathRumble')}</output></span>
      <span class="row"><span>{text('haptics.api')}</span>
        <output data-key="diag-api">{state.haptics.gameApi === 'none seen yet' ? text('haptics.noApi') : state.haptics.gameApi}</output></span>
      <span class="row"><span>{text('haptics.calls')}</span>
        <output data-key="diag-calls">{state.haptics.callsPerSecond}</output></span>
      <span class="row"><span>{text('haptics.game')} {text('haptics.levels')}</span>
        <output data-key="diag-game">{Number(state.haptics.game[0]).toFixed(2)}, {Number(state.haptics.game[1]).toFixed(2)}</output></span>
      <span class="row"><span>{text('haptics.music')} {text('haptics.levels')}</span>
        <output data-key="diag-music">{Number(state.haptics.music[0]).toFixed(2)}, {Number(state.haptics.music[1]).toFixed(2)}</output></span>
      <span class="row"><span>{text('haptics.merged')}</span>
        <output data-key="diag-out">{Number(state.haptics.out[0]).toFixed(2)}, {Number(state.haptics.out[1]).toFixed(2)}</output></span>
      <div class="meter" aria-hidden="true"><span style={`width: ${Math.round(Math.max(state.haptics.out[0], state.haptics.out[1]) * 100)}%`}></span></div>
      {#if state.controller.note}<small data-key="diag-note">{state.controller.note}</small>{/if}
      {#if state.controller.audio.error}<small class="message warning" data-key="diag-audio-error">{state.controller.audio.error}</small>{/if}
      {#if state.controller.audio.active}
        <small data-key="diag-audio">{state.controller.audio.endpoint}</small>
      {/if}

      {#if state.controller.dualsense}
        <h3>{text('haptics.dsOnly')}</h3>
        <label class="row switch">
          <span>{text('haptics.dsAllow')}</span>
          <input type="checkbox" data-key="haptics-ds-allow" checked={state.hapticsSettings.dualsenseAudio}
                 onchange={(e) => send({ haptics: { dualsenseAudio: e.currentTarget.checked } })} />
        </label>
        <label class="stack">
          <span class="row"><span>{text('haptics.dsLow')}</span>
            <output>{dragging.dsLow ?? state.hapticsSettings.dsLowHz} Hz</output></span>
          <input type="range" min="30" max="200" step="5" data-key="haptics-ds-low"
                 value={dragging.dsLow ?? state.hapticsSettings.dsLowHz}
                 oninput={(e) => dragging.dsLow = Number(e.currentTarget.value)}
                 onchange={(e) => commit('dsLow', { haptics: { dsLowHz: Number(e.currentTarget.value) } })} />
        </label>
        <label class="stack">
          <span class="row"><span>{text('haptics.dsHigh')}</span>
            <output>{dragging.dsHigh ?? state.hapticsSettings.dsHighHz} Hz</output></span>
          <input type="range" min="100" max="500" step="10" data-key="haptics-ds-high"
                 value={dragging.dsHigh ?? state.hapticsSettings.dsHighHz}
                 oninput={(e) => dragging.dsHigh = Number(e.currentTarget.value)}
                 onchange={(e) => commit('dsHigh', { haptics: { dsHighHz: Number(e.currentTarget.value) } })} />
        </label>
        <small>{text('haptics.dsNote')}</small>
      {/if}
      <label class="stack">
        <span class="row"><span>{text('haptics.kickMix')}</span>
          <output>{dragging.kickMix ?? state.hapticsSettings.kickMix}%</output></span>
        <input type="range" min="0" max="200" step="5" data-key="haptics-kickmix"
               value={dragging.kickMix ?? state.hapticsSettings.kickMix}
               oninput={(e) => dragging.kickMix = Number(e.currentTarget.value)}
               onchange={(e) => commit('kickMix', { haptics: { kickMix: Number(e.currentTarget.value) } })} />
      </label>

      <h3>{text('haptics.calibrate')}</h3>
      <small>{text('haptics.calHelp')}</small>
      {#if feelTesting}
        <label class="stack">
          <span class="row"><span>{text('haptics.offset')}</span>
            <output data-key="haptics-offset-value">{dragging.offset ?? state.haptics.offsetMs} ms</output></span>
          <input type="range" min="-50" max="250" step="5" data-key="haptics-offset"
                 value={dragging.offset ?? state.haptics.offsetMs}
                 oninput={(e) => liveOffset(Number(e.currentTarget.value))}
                 onchange={(e) => commit('offset', { haptics: { offsetMs: Number(e.currentTarget.value) } })} />
        </label>
        <div class="segments">
          <button type="button" data-key="haptics-tap" onclick={tap}>{text('haptics.tap')}</button>
          <button type="button" data-key="haptics-stop" onclick={stopTest}>{text('haptics.stopTest')}</button>
        </div>
        {#if tapMessage}<small data-key="haptics-tap-status">{tapMessage}</small>{/if}
      {/if}
      {#if state.haptics.lastCalibrationMs > -900}
        <small data-key="haptics-calibrated">{text('haptics.calSaved', { result: Math.round(state.haptics.lastCalibrationMs) + ' ms' })}</small>
      {/if}
    </section>

    <section class="stack cabin" data-key="cabin" aria-label={text('cabin.title')}>
      <h3>{text('cabin.title')}</h3>
      <label class="row switch">
        <strong>{text('cabin.enable')}</strong>
        <input type="checkbox" data-key="cabin-enabled" checked={state.cabin.enabled}
               onchange={(e) => send({ cabin: { enabled: e.currentTarget.checked } })} />
      </label>
      <label class="stack">
        <span>{text('cabin.output')}</span>
        <select data-key="cabin-output" value={state.cabin.output}
                onchange={(e) => send({ cabin: { output: e.currentTarget.value } })}>
          {#each ['tv', 'headphones', 'sub', 'shaker'] as output}
            <option value={output}>{text(`cabin.${output}`)}</option>
          {/each}
        </select>
      </label>
      <label class="row switch">
        <span>{text('cabin.aftermarket')}</span>
        <input type="checkbox" data-key="cabin-aftermarket" checked={state.cabin.aftermarket}
               onchange={(e) => send({ cabin: { aftermarket: e.currentTarget.checked } })} />
      </label>
      {#if state.car.ordinal > 0}
        <label class="stack">
          <span>{text('cabin.profile')}: {state.cabin.profileName}
            {state.cabin.auto ? `(${text('cabin.profileAuto')})` : ''}</span>
          <select data-key="cabin-profile" value={state.cabin.auto ? 'auto' : state.cabin.profile}
                  onchange={(e) => send({ cabin: { carProfile: e.currentTarget.value } })}>
            <option value="auto">{text('cabin.profileAuto')}</option>
            {#each profileIds as id}<option value={id}>{profileNames[id]}</option>{/each}
          </select>
        </label>
      {/if}
      <label class="stack">
        <span class="row"><span>{text('cabin.rattleLevel')}</span>
          <output data-key="rattle-level">{dragging.rLevel ?? state.rattleLevelDb} dB</output></span>
        <input type="range" min="-24" max="12" step="1" data-key="rattle-level-slider"
               value={dragging.rLevel ?? state.rattleLevelDb}
               oninput={(e) => dragging.rLevel = Number(e.currentTarget.value)}
               onchange={(e) => commit('rLevel', { rattleLevelDb: Number(e.currentTarget.value) })} />
        <small data-key="rattle-meter">{text('cabin.rattleNow', { db: Math.round(state.rattleDb) })}</small>
      </label>
      <div class="meter" aria-label={text('cabin.road')}>
        <span style={`width: ${Math.round((state.road ?? 0) * 100)}%`}></span>
      </div>
    </section>

    <div class="stack">
      <label class="row switch">
        <strong>{text('rattle.shakeExperimental')}</strong>
        <input type="checkbox" data-key="shake" checked={state.shake}
               onchange={(e) => send({ shake: e.currentTarget.checked })} />
      </label>
      <small>{text('rattle.shakeNote')}</small>
    </div>

    <h3>{text('rattle.emitters')}</h3>
    <ul>
      {#each state.emitters as emitter (emitter.id)}
        <li class:muted={emitter.muted}>
          <button type="button" class="mute" aria-pressed={emitter.muted}
                  aria-label={text(emitter.muted ? 'rattle.unmute' : 'rattle.mute', { name: emitter.name })}
                  onclick={() => send({ emitter: { id: emitter.id, muted: !emitter.muted } })}>
            <span class="material-icon" aria-hidden="true">{emitter.muted ? 'volume_off' : 'volume_up'}</span>
          </button>
          <div class="emitter">
            <span class="row">
              <span>{emitter.name}
                <small>{Math.round(emitter.freq)} Hz{emitter.sample ? ` · ${text('rattle.sample')}` : ''}</small></span>
              <output>{dragging[emitter.id] ?? emitter.level}%</output>
            </span>
            <input type="range" min="0" max="200" step="5"
                   aria-label={text('rattle.level', { name: emitter.name })}
                   value={dragging[emitter.id] ?? emitter.level}
                   oninput={(e) => dragging[emitter.id] = Number(e.currentTarget.value)}
                   onchange={(e) => commit(emitter.id,
                     { emitter: { id: emitter.id, level: Number(e.currentTarget.value) } })} />
            <div class="meter" aria-hidden="true">
              <span style={`width: ${Math.round(emitter.activity * 100)}%`}></span>
            </div>
          </div>
        </li>
      {/each}
    </ul>

    <button type="button" class="test" disabled={state.testing} onclick={test}>
      {text(state.testing ? 'rattle.testing' : 'rattle.test')}
    </button>
    {#if message}<p class="message" role="status">{message}</p>{/if}
  </aside>
{/if}

<style>
  button {
    font: inherit;
    color: var(--text-primary);
    background: var(--surface-2);
    border: 1px solid var(--border);
    border-radius: 8px;
    cursor: pointer;
  }
  button:disabled { cursor: default; opacity: 0.6; }
  .rattle-toggle {
    position: fixed;
    right: 1rem;
    bottom: calc(3.9rem + var(--error-offset, 0px));
    z-index: 41;
    display: flex;
    align-items: center;
    gap: 6px;
    padding: 8px 14px;
    font-size: 13px;
    font-weight: 600;
  }
  .rattle-toggle .material-icon { font-size: 20px; }
  button.active { background: var(--accent); border-color: var(--accent); color: #000; }
  .rattle-panel {
    position: fixed;
    right: 1rem;
    bottom: calc(6.8rem + var(--error-offset, 0px));
    z-index: 40;
    width: min(360px, calc(100vw - 2rem));
    max-height: calc(100dvh - 8rem - var(--error-offset, 0px));
    overflow-y: auto;
    display: flex;
    flex-direction: column;
    gap: 14px;
    padding: 16px;
    background: var(--surface-1);
    border: 1px solid var(--border);
    border-radius: 14px;
    box-shadow: 0 18px 48px rgba(0, 0, 0, 0.55);
    font-size: 13px;
  }
  .row { display: flex; justify-content: space-between; align-items: center; gap: 8px; }
  .stack { display: flex; flex-direction: column; gap: 6px; }
  .rattle-panel > * { flex-shrink: 0; }
  .switch input { width: 18px; height: 18px; accent-color: var(--accent); }
  input[type='range'] { width: 100%; accent-color: var(--accent); }
  small { color: var(--text-secondary); font-size: 11px; }
  output { font-variant-numeric: tabular-nums; color: var(--text-secondary); }
  .segments { display: grid; grid-template-columns: 1fr 1fr 1fr; gap: 6px; }
  .car-name { font-size: 14px; }
  .segments button { padding: 7px; }
  .link { background: none; border: 0; color: var(--accent); font-size: 12px; }
  h3 { font-size: 13px; }
  ul { list-style: none; display: flex; flex-direction: column; gap: 10px; }
  li { display: flex; gap: 10px; align-items: flex-start; }
  li.muted .emitter { opacity: 0.45; }
  .mute { padding: 6px; display: flex; }
  .mute .material-icon { font-size: 18px; }
  .emitter { flex: 1; display: flex; flex-direction: column; gap: 3px; }
  .meter { height: 4px; background: var(--surface-2); border-radius: 2px; overflow: hidden; }
  .meter span { display: block; height: 100%; background: var(--accent); transition: width 0.1s linear; }
  .test { padding: 10px; font-weight: 600; flex-shrink: 0; }
  .message { color: var(--danger); font-size: 12px; }
  .message.warning { color: #f5a623; }
</style>
