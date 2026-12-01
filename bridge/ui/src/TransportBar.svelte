<script>
  import { onMount, onDestroy } from 'svelte';

  // Skip buttons at the top of the dashboard, and the skip control settings.
  // Talks to /api/transport and /api/controls only.
  const buttonNames = ['None', 'LS', 'RS', 'LB', 'RB', 'View', 'Menu', 'A', 'B', 'X', 'Y',
    'DPadUp', 'DPadDown', 'DPadLeft', 'DPadRight'];
  const labels = {
    LS: 'Left stick click', RS: 'Right stick click', LB: 'LB', RB: 'RB',
    DPadUp: 'D-pad Up', DPadDown: 'D-pad Down', DPadLeft: 'D-pad Left',
    DPadRight: 'D-pad Right',
  };
  // What FH5 does with these by default, from published control guides. The
  // game still receives every press.
  const gameUses = {
    DPadUp: 'opens Photo Mode', DPadDown: 'activates ANNA',
    DPadLeft: 'opens Forza Link (quick chat)', DPadRight: 'changes the radio station',
    RS: 'sounds the horn', LB: 'is the clutch', RB: 'changes the camera',
    A: 'is the handbrake', B: 'shifts up', X: 'shifts down or activates',
    Y: 'rewinds', View: 'opens the map', Menu: 'pauses',
  };
  const chordFields = [
    ['padModifier', 'Hold'], ['padNext', 'Next: tap'], ['padPrevious', 'Previous: tap'],
  ];
  const modes = [
    ['single', 'One button'], ['chord', 'Two buttons'], ['off', 'Off'],
  ];

  let transport = $state(null);  // null until the mod answers
  let controls = $state(null);
  let open = $state(false);
  let message = $state('');
  let volume = $state(null);     // while the slider is being dragged
  let panel = $state();
  let timer;
  let stopped = false;

  // The buttons the selected mode uses.
  let used = $derived(!controls || controls.padMode === 'off' ? []
    : controls.padMode === 'single' ? [controls.padButton]
    : controls.padModifier === 'None' ? []
    : chordFields.map(([key]) => controls[key]));
  let warnings = $derived(used
    .filter((name) => gameUses[name])
    .map((name) => `FH5 also ${gameUses[name]} on ${labels[name] ?? name} by default.`));

  async function request(url, payload) {
    const response = await fetch(url, payload === undefined
      ? { cache: 'no-store' }
      : { method: 'POST', headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify(payload) });
    const data = await response.json();
    if (!response.ok) throw new Error(data.error || response.statusText);
    return data;
  }

  async function poll() {
    try {
      transport = await request('/api/transport');
      controls ??= await request('/api/controls');
    } catch {
      transport = null;
    }
    if (!stopped) timer = setTimeout(poll, 1000);
  }

  async function act(action) {
    message = '';
    try {
      const result = await request('/api/transport', { action });
      transport = result;
      if (!result.ok) message = 'The player did not accept that command.';
    } catch (error) {
      message = error.message || 'Could not reach the radio mod';
    }
  }

  async function save(payload) {
    message = '';
    try {
      controls = await request('/api/controls', payload);
    } catch (error) {
      message = error.message;
      // Put the refused field back to what is saved.
      for (const key of Object.keys(payload)) {
        const field = panel?.querySelector(`[data-key="${key}"]`);
        if (field?.type === 'checkbox') field.checked = controls[key];
        else if (field) field.value = controls[key];
      }
    }
    volume = null;
  }

  onMount(poll);
  onDestroy(() => { stopped = true; clearTimeout(timer); });
</script>

{#if transport}
  <div class="transport" class:open>
    <div class="buttons" role="group" aria-label="Playback">
      <button type="button" class="skip" data-action="previous" aria-label="Previous"
              disabled={!transport.available} onclick={() => act('previous')}>
        <span class="material-icon" aria-hidden="true">skip_previous</span>
      </button>
      <button type="button" class="play" data-action="toggle"
              aria-label={transport.playing ? 'Pause' : 'Play'}
              disabled={!transport.available} onclick={() => act('toggle')}>
        <span class="material-icon" aria-hidden="true">{transport.playing ? 'pause' : 'play_arrow'}</span>
      </button>
      <button type="button" class="skip" data-action="next" aria-label="Next"
              disabled={!transport.available} onclick={() => act('next')}>
        <span class="material-icon" aria-hidden="true">skip_next</span>
      </button>
      <button type="button" class="gear" class:active={open} aria-label="Skip controls"
              aria-expanded={open} onclick={() => { open = !open; message = ''; }}>
        <span class="material-icon" aria-hidden="true">tune</span>
      </button>
    </div>
    {#if message && !open}<p class="message" role="status">{message}</p>{/if}

    {#if open && controls}
      <section class="panel" aria-label="Skip controls" bind:this={panel}>
        {#if message}<p class="message" role="status">{message}</p>{/if}
        <h3>Controller</h3>
        <label class="row"><span>Skip with</span>
          <select data-key="padMode" value={controls.padMode}
                  onchange={(e) => save({ padMode: e.currentTarget.value })}>
            {#each modes as [value, label]}<option {value}>{label}</option>{/each}
          </select>
        </label>
        {#if controls.padMode === 'single'}
          <label class="row"><span>Button</span>
            <select data-key="padButton" value={controls.padButton}
                    onchange={(e) => save({ padButton: e.currentTarget.value })}>
              {#each buttonNames as name}
                <option value={name}>{labels[name] ?? name}</option>
              {/each}
            </select>
          </label>
          <small>Tap for next. Hold for half a second, then let go, for previous.</small>
          {#if controls.padButton === 'DPadLeft'}
            <small class="advice">Unbind Forza Link in FH5's controller settings, so the button
              only skips. We have not verified the exact menu path in the game.</small>
          {/if}
        {:else if controls.padMode === 'chord'}
          {#each chordFields as [key, label]}
            <label class="row"><span>{label}</span>
              <select data-key={key} value={controls[key]}
                      onchange={(e) => save({ [key]: e.currentTarget.value })}>
                {#each buttonNames as name}
                  <option value={name}>{labels[name] ?? name}</option>
                {/each}
              </select>
            </label>
          {/each}
          <small>Hold the first button, then tap. The first is on the right-hand side so it can
            be held while steering.</small>
        {/if}
        {#each warnings as warning}<small class="warning">{warning}</small>{/each}
        <small class="tip">Conflict-free option: in Steam Input, map one back paddle to
          {controls.keyNext} and another to {controls.keyPrevious}, then set "Skip with" to
          Off.</small>

        <h3>Keyboard</h3>
        <label class="row"><span>Next</span>
          <input type="text" data-key="keyNext" value={controls.keyNext} spellcheck="false"
                 onchange={(e) => save({ keyNext: e.currentTarget.value.trim() })} />
        </label>
        <label class="row"><span>Previous</span>
          <input type="text" data-key="keyPrevious" value={controls.keyPrevious} spellcheck="false"
                 onchange={(e) => save({ keyPrevious: e.currentTarget.value.trim() })} />
        </label>
        <small>For example Ctrl+N, F7 or None. These work while the game window has focus.</small>
        <label class="row"><span>Safe mode</span>
          <input type="text" data-key="panicKey" value={controls.panicKey} spellcheck="false"
                 onchange={(e) => save({ panicKey: e.currentTarget.value.trim() })} />
        </label>
        <small>Safe mode switches off rattle, screen shake and input reading at once. Needs
          Ctrl, Alt or an F key.</small>
        <label class="row"><span>Media keys</span>
          <input type="checkbox" data-key="mediaKeys" checked={controls.mediaKeys}
                 onchange={(e) => save({ mediaKeys: e.currentTarget.checked })} />
        </label>
        <small>Turn off if one press of a media key skips two songs.</small>

        <h3>Confirmation sound</h3>
        <label class="row"><span>Play a sound after skipping</span>
          <input type="checkbox" data-key="sound" checked={controls.sound}
                 onchange={(e) => save({ sound: e.currentTarget.checked })} />
        </label>
        <label class="row"><span>Volume</span><output>{volume ?? controls.soundVolume}%</output></label>
        <input type="range" data-key="soundVolume" min="0" max="100" step="5"
               aria-label="Confirmation sound volume" disabled={!controls.sound}
               value={volume ?? controls.soundVolume}
               oninput={(e) => volume = Number(e.currentTarget.value)}
               onchange={(e) => save({ soundVolume: Number(e.currentTarget.value) })} />
      </section>
    {/if}
  </div>
{/if}

<style>
  .transport {
    position: relative;
    z-index: 30;
    flex-shrink: 0;
    margin-top: 4.4rem;  /* clear of the status line and source button */
    display: flex;
    flex-direction: column;
    align-items: center;
    gap: 6px;
  }
  .transport.open { z-index: 45; }  /* the panel covers the Car Audio button */
  .buttons { display: flex; align-items: center; gap: 14px; }
  button, select, input[type='text'] {
    font: inherit;
    color: var(--text-primary);
    background: var(--surface-2);
    border: 1px solid var(--border);
    border-radius: 8px;
  }
  button {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    border-radius: 50%;
    cursor: pointer;
    touch-action: manipulation;  /* no double-tap zoom on phones */
    -webkit-tap-highlight-color: transparent;
  }
  button:disabled { cursor: default; opacity: 0.4; }
  button:active:not(:disabled) { transform: scale(0.94); }
  .skip { width: 64px; height: 64px; }
  .play { width: 76px; height: 76px; background: var(--accent); border-color: var(--accent); color: #000; }
  .gear { width: 44px; height: 44px; }
  .skip .material-icon { font-size: 34px; }
  .play .material-icon { font-size: 44px; }
  .gear.active { border-color: var(--accent); color: var(--accent); }
  .panel {
    position: absolute;
    top: calc(100% + 8px);
    width: min(360px, calc(100vw - 32px));
    max-height: calc(100dvh - 190px);
    min-height: 240px;
    overflow-y: auto;
    display: flex;
    flex-direction: column;
    gap: 8px;
    padding: 16px;
    background: var(--surface-1);
    border: 1px solid var(--border);
    border-radius: 14px;
    box-shadow: 0 18px 48px rgba(0, 0, 0, 0.55);
    font-size: 13px;
  }
  .panel > * { flex-shrink: 0; }
  .row { display: flex; justify-content: space-between; align-items: center; gap: 10px; }
  select, input[type='text'] { width: 170px; padding: 6px 8px; }
  input[type='checkbox'] { width: 18px; height: 18px; accent-color: var(--accent); }
  input[type='range'] { width: 100%; accent-color: var(--accent); }
  h3 { font-size: 13px; margin-top: 4px; }
  small, output { color: var(--text-secondary); font-size: 11px; }
  .warning { color: #f5a623; }
  .advice, .tip { color: var(--text-primary); }
  .tip { border-left: 2px solid var(--accent); padding-left: 8px; }
  .message { color: var(--danger); font-size: 12px; }
</style>
