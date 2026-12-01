<script>
  import { onMount, onDestroy } from 'svelte';

  // Version, safe mode, failed features, LAN access and the debug bundle.
  // Talks to /api/system, /api/safemode and /api/lan.
  let { onversion = () => {} } = $props();

  const reasons = {
    crash: 'The last game session did not end cleanly (a crash, a forced close or a power cut).',
    hotkey: 'You pressed the safe mode hotkey.',
    dashboard: 'You switched it on here.',
  };
  const featureNames = {
    audio: 'Radio audio', rattle: 'Bass Rattle', chime: 'Skip sound',
    radio: 'Radio control', metadata: 'Track names and radio logo',
    input: 'Keyboard and controller reading', skip: 'Skip controls',
    dataOut: 'Data Out', capture: 'Tidal / YouTube Music capture', spotify: 'Spotify',
    airplay: 'AirPlay', localFiles: 'Local files', onlineRadio: 'Online radio',
    startup: 'Mod start-up', server: 'Dashboard', status: 'Status updates',
  };

  let system = $state(null);  // null until the mod answers
  let open = $state(false);
  let message = $state('');
  let busy = $state(false);
  let timer;
  let stopped = false;

  let failed = $derived(system?.features.filter((f) => !f.ok) ?? []);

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
      system = await request('/api/system');
      onversion(system.version);
    } catch {
      // Keep the last state; the listener restarts when LAN access changes.
    }
    if (!stopped) timer = setTimeout(poll, 2000);
  }

  async function change(url, payload) {
    message = '';
    busy = true;
    try {
      system = await request(url, payload);
    } catch (error) {
      message = error.message || 'Could not reach the radio mod';
    }
    busy = false;
  }

  onMount(poll);
  onDestroy(() => { stopped = true; clearTimeout(timer); });
</script>

{#if system?.safeMode?.active || failed.length}
  <div class="safety-banner" role="alert">
    {#if system.safeMode?.active}
      <div class="safe">
        <strong>Safe mode</strong>
        <span>Bass Rattle, screen shake and keyboard and controller reading are off.
          {reasons[system.safeMode.reason] ?? ''} Media keys and these buttons still work.</span>
        <button type="button" data-action="leave-safe-mode" disabled={busy}
                onclick={() => change('/api/safemode', { active: false })}>Turn safe mode off</button>
      </div>
    {/if}
    {#each failed as feature (feature.id)}
      <div class="failed">
        <strong>{featureNames[feature.id] ?? feature.id} stopped</strong>
        <span>It hit an error and is off until the game restarts. Export a debug bundle
          under Safety and access.</span>
      </div>
    {/each}
  </div>
{/if}

{#if system}
  <button type="button" class="safety-toggle" class:active={open} aria-expanded={open}
          onclick={() => { open = !open; message = ''; }}>
    <span class="material-icon" aria-hidden="true">shield</span>
    <span class="label">Safety and access</span>
  </button>
{/if}

{#if open && system}
  <aside class="safety-panel" aria-label="Safety and access">
    <section>
      <h3>Version</h3>
      <span class="version">{system.name} {system.version}</span>
    </section>

    {#if system.safeMode}
      <section>
        <h3>Safe mode</h3>
        <label class="row"><span>Rattle, shake and input off</span>
          <input type="checkbox" data-key="safeMode" checked={system.safeMode.active} disabled={busy}
                 onchange={(e) => change('/api/safemode', { active: e.currentTarget.checked })} />
        </label>
        <small>In game, press {system.safeMode.panicKey} to switch it on instantly. Change the
          hotkey under the sliders icon at the top.</small>
      </section>
    {/if}

    <section>
      <h3>Phone and other devices</h3>
      <label class="row"><span>Allow LAN access (phone)</span>
        <input type="checkbox" data-key="lan" checked={system.lan.enabled}
               disabled={busy || !system.local}
               onchange={(e) => change('/api/lan', { enabled: e.currentTarget.checked })} />
      </label>
      {#if !system.local}
        <small>This can only be changed on the game PC.</small>
      {:else if system.lan.enabled}
        <span class="row"><span>PIN</span><output class="pin">{system.lan.pin}</output></span>
        {#if system.lan.urls?.length}
          <small>On your phone, on the same network, open:</small>
          {#each system.lan.urls as url}<code class="url">{url}</code>{/each}
        {:else}
          <small class="warning">No network address found on this PC.</small>
        {/if}
        <small class="warning">Anyone on your network who has the PIN can control playback and
          change settings. The connection is not encrypted, so use this only on a network you
          trust. If Windows asks about the firewall, allow private networks only.</small>
        <small>To get a new PIN, close the game and delete lanPin from
          spotify-radio\options.json.</small>
      {:else}
        <small>Off: only this PC can open the dashboard. Turning it on shows a PIN and the
          address to open on your phone.</small>
      {/if}
    </section>

    {#if system.local}
      <section>
        <h3>Problems</h3>
        <a class="button" data-action="export" href="/api/debug-bundle" download>Export debug bundle</a>
        <small>A zip with the logs, your settings (PIN removed) and version details. Your user
          folder, PC name and e-mail addresses are blanked; logs can still name songs, files and
          devices, so look through it before sharing.</small>
      </section>
    {/if}
    {#if message}<p class="message" role="status">{message}</p>{/if}
  </aside>
{/if}

<style>
  .safety-banner {
    position: relative;
    z-index: 30;
    flex-shrink: 0;
    margin: 4.4rem auto 0;
    width: min(520px, calc(100vw - 32px));
    display: flex;
    flex-direction: column;
    gap: 6px;
    font-size: 12px;
  }
  .safety-banner > div {
    display: flex;
    flex-direction: column;
    gap: 6px;
    padding: 10px 12px;
    border-radius: 10px;
    border: 1px solid #f5a623;
    background: rgba(60, 40, 5, 0.94);
  }
  .safety-banner > .failed { border-color: var(--danger); background: rgba(60, 14, 10, 0.94); }
  :global(.safety-banner + .transport) { margin-top: 10px; }
  button, .button {
    font: inherit;
    color: var(--text-primary);
    background: var(--surface-2);
    border: 1px solid var(--border);
    border-radius: 8px;
    cursor: pointer;
  }
  .safety-banner button { padding: 9px; font-weight: 600; }
  .safety-toggle {
    position: fixed;
    left: 1rem;
    bottom: calc(3.9rem + var(--error-offset, 0px));
    z-index: 41;
    display: flex;
    align-items: center;
    gap: 6px;
    padding: 8px 14px;
    font-size: 13px;
    font-weight: 600;
  }
  .safety-toggle .material-icon { font-size: 20px; }
  .safety-toggle.active { border-color: var(--accent); color: var(--accent); }
  .safety-panel {
    position: fixed;
    left: 1rem;
    bottom: calc(6.8rem + var(--error-offset, 0px));
    z-index: 46;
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
  .safety-panel > * { flex-shrink: 0; }
  section { display: flex; flex-direction: column; gap: 6px; }
  .row { display: flex; justify-content: space-between; align-items: center; gap: 10px; }
  input[type='checkbox'] { width: 18px; height: 18px; accent-color: var(--accent); }
  .pin { font-size: 22px; font-weight: 700; letter-spacing: 0.2em; user-select: all; }
  .url { font-size: 13px; user-select: all; overflow-wrap: anywhere; }
  .button { display: block; padding: 10px; text-align: center; font-weight: 600; text-decoration: none; }
  h3 { font-size: 13px; }
  small { color: var(--text-secondary); font-size: 11px; }
  .warning { color: #f5a623; }
  .message { color: var(--danger); font-size: 12px; }
  @media (max-width: 480px) {
    .safety-toggle { padding: 8px; }
    .safety-toggle .label { display: none; }
  }
</style>
