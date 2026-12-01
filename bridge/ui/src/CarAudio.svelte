<script>
  import { onMount, onDestroy } from 'svelte';

  // Car Audio: bass rattle controls. Talks to /api/rattle only.
  let { t = (key) => key } = $props();

  const english = {
    'rattle.title': "Car Audio",
    'rattle.enable': "Bass rattle",
    'rattle.deadening': "Sound deadening",
    'rattle.camera': "Camera mix",
    'rattle.interior': "Interior",
    'rattle.exterior': "Exterior",
    'rattle.cameraHint': "Set by hand: the game does not report the camera.",
    'rattle.car': "This car's looseness",
    'rattle.carAuto': "Automatic",
    'rattle.carSaved': "Saved for car #{id}",
    'rattle.noCar': "No car detected. In game, turn Data Out on (IP 127.0.0.1, port 5300).",
    'rattle.emitters': "Emitters",
    'rattle.mute': "Mute {name}",
    'rattle.unmute': "Unmute {name}",
    'rattle.level': "{name} level",
    'rattle.sample': "sample",
    'rattle.test': "Test rattle sweep",
    'rattle.testing': "Sweeping…",
    'rattle.noAudio': "The test needs the radio playing: tune the car to Streamer Mode.",
    'rattle.failed': "Could not reach the radio mod",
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
        {#each ['interior', 'exterior'] as camera}
          <button type="button" class:active={state.camera === camera}
                  aria-pressed={state.camera === camera}
                  onclick={() => send({ camera })}>{text(`rattle.${camera}`)}</button>
        {/each}
      </div>
      <small>{text('rattle.cameraHint')}</small>
    </div>

    <div class="stack">
      {#if state.car.ordinal > 0}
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
        {:else}
          <small>#{state.car.ordinal} · {text('rattle.carAuto')}</small>
        {/if}
      {:else}
        <small>{text('rattle.noCar')}</small>
      {/if}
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
    right: 16px;
    bottom: 16px;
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
    right: 16px;
    bottom: 68px;
    z-index: 40;
    width: min(360px, calc(100vw - 32px));
    max-height: calc(100vh - 92px);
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
  .switch input { width: 18px; height: 18px; accent-color: var(--accent); }
  input[type='range'] { width: 100%; accent-color: var(--accent); }
  small { color: var(--text-secondary); font-size: 11px; }
  output { font-variant-numeric: tabular-nums; color: var(--text-secondary); }
  .segments { display: grid; grid-template-columns: 1fr 1fr; gap: 6px; }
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
</style>
