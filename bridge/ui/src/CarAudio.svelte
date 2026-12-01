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

    <div class="stack">
      <label class="row switch">
        <strong>{text('rattle.shake')}</strong>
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
