<script>
  import { onMount, onDestroy } from 'svelte';

  // The Now Playing strip over the game. Talks to /api/hud only.
  const positions = [
    ['speedometer', 'Left of the speedometer'], ['bottom-right', 'Bottom right'],
    ['bottom-center', 'Bottom centre'], ['bottom-left', 'Bottom left'],
    ['top-right', 'Top right'], ['top-center', 'Top centre'], ['top-left', 'Top left'],
  ];
  const sliders = [
    ['seconds', 'Show for', 2, 30, 1, ' s'], ['scale', 'Size', 50, 200, 5, '%'],
    ['opacity', 'Opacity', 20, 100, 5, '%'], ['offsetX', 'Move right', -1000, 1000, 10, ''],
    ['offsetY', 'Move down', -1000, 1000, 10, ''],
  ];

  let hud = $state(null);       // null until the mod answers
  let open = $state(false);
  let message = $state('');
  let dragging = $state({});
  let timer;
  let stopped = false;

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
      if (!Object.keys(dragging).length) hud = await request('/api/hud');
    } catch {
      // Keep what is shown.
    }
    if (!stopped) timer = setTimeout(poll, open ? 2000 : 8000);
  }

  async function save(change) {
    message = '';
    try {
      hud = await request('/api/hud', change);
    } catch (error) {
      message = error.message;
    }
    dragging = {};
  }

  async function preview() {
    message = '';
    try {
      await request('/api/hud/preview', {});
      message = 'Showing on the game for 10 seconds.';
    } catch (error) {
      message = error.message;
    }
  }

  onMount(poll);
  onDestroy(() => { stopped = true; clearTimeout(timer); });
</script>

{#if hud}
  <button type="button" class="hud-toggle" class:active={open} aria-expanded={open}
          onclick={() => { open = !open; message = ''; clearTimeout(timer); poll(); }}>
    <span class="material-icon" aria-hidden="true">picture_in_picture</span>
    <span class="label">HUD</span>
  </button>
{/if}

{#if open && hud}
  <aside class="hud-panel" aria-label="Now Playing HUD">
    <h3>Now Playing on screen</h3>
    <label class="row"><span>Show</span>
      <select data-key="mode" value={hud.mode} onchange={(e) => save({ mode: e.currentTarget.value })}>
        <option value="off">Off</option>
        <option value="change">On track change</option>
        <option value="always">Always</option>
      </select>
    </label>
    <label class="row"><span>Position</span>
      <select data-key="position" value={hud.position}
              onchange={(e) => save({ position: e.currentTarget.value })}>
        {#each positions as [value, label]}<option {value}>{label}</option>{/each}
      </select>
    </label>
    {#each sliders as [key, label, min, max, step, unit]}
      {#if key !== 'seconds' || hud.mode === 'change'}
        <label class="stack">
          <span class="row"><span>{label}</span><output>{dragging[key] ?? hud[key]}{unit}</output></span>
          <input type="range" data-key={key} {min} {max} {step} value={dragging[key] ?? hud[key]}
                 oninput={(e) => dragging[key] = Number(e.currentTarget.value)}
                 onchange={(e) => save({ [key]: Number(e.currentTarget.value) })} />
        </label>
      {/if}
    {/each}
    <label class="row"><span>Accent colour</span>
      <input type="color" data-key="accent" value={hud.accent}
             onchange={(e) => save({ accent: e.currentTarget.value })} />
    </label>
    <label class="row"><span>Album art</span>
      <input type="checkbox" data-key="art" checked={hud.art}
             onchange={(e) => save({ art: e.currentTarget.checked })} />
    </label>
    <button type="button" class="preview" data-action="preview" onclick={preview}>Preview</button>
    {#if message}<p class="message" role="status">{message}</p>{/if}
    <small>It is hidden in menus and when you are not driving (needs Data Out), on other
      stations, and in safe mode. It cannot show over a game in exclusive full screen.</small>
  </aside>
{/if}

<style>
  button, select {
    font: inherit;
    color: var(--text-primary);
    background: var(--surface-2);
    border: 1px solid var(--border);
    border-radius: 8px;
    cursor: pointer;
  }
  .hud-toggle {
    position: fixed;
    left: 1rem;
    bottom: calc(6.6rem + var(--error-offset, 0px));
    z-index: 21;
    display: flex;
    align-items: center;
    gap: 6px;
    padding: 8px 14px;
    font-size: 13px;
    font-weight: 600;
  }
  .hud-toggle .material-icon { font-size: 20px; }
  .hud-toggle.active { border-color: var(--accent); color: var(--accent); }
  .hud-panel {
    position: fixed;
    left: 1rem;
    bottom: calc(9.5rem + var(--error-offset, 0px));
    z-index: 47;
    width: min(340px, calc(100vw - 2rem));
    max-height: calc(100dvh - 10.5rem - var(--error-offset, 0px));
    overflow-y: auto;
    display: flex;
    flex-direction: column;
    gap: 10px;
    padding: 16px;
    background: var(--surface-1);
    border: 1px solid var(--border);
    border-radius: 14px;
    box-shadow: 0 18px 48px rgba(0, 0, 0, 0.55);
    font-size: 13px;
  }
  .hud-panel > * { flex-shrink: 0; }
  .row { display: flex; justify-content: space-between; align-items: center; gap: 8px; }
  .stack { display: flex; flex-direction: column; gap: 4px; }
  select { padding: 6px 8px; max-width: 200px; }
  input[type='range'] { width: 100%; accent-color: var(--accent); }
  input[type='checkbox'] { width: 18px; height: 18px; accent-color: var(--accent); }
  .preview { padding: 10px; font-weight: 600; }
  h3 { font-size: 13px; }
  small, output { color: var(--text-secondary); font-size: 11px; }
  .message { font-size: 12px; color: var(--accent); }
  @media (max-width: 480px) {
    .hud-toggle { padding: 8px; }
    .hud-toggle .label { display: none; }
  }
</style>
