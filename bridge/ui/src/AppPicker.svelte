<script>
  import { onMount, onDestroy } from 'svelte';

  // The programs the "Any app" source can capture. Only the game PC may list
  // them, so a phone sees a note instead.
  let { target = '', onpick = () => {} } = $props();

  let apps = $state([]);
  let loaded = $state(false);
  let local = $state(true);
  let timer;
  let stopped = false;

  async function load() {
    try {
      const response = await fetch('/api/apps', { cache: 'no-store' });
      if (response.status === 403) {
        local = false;
      } else if (response.ok) {
        apps = (await response.json()).apps;
        local = true;
      }
    } catch {
      // Keep the last list.
    }
    loaded = true;
    clearTimeout(timer);
    if (!stopped && local) timer = setTimeout(load, 3000);
  }

  onMount(load);
  onDestroy(() => { stopped = true; clearTimeout(timer); });
</script>

<div class="picker" role="group" aria-label="Apps playing audio">
  {#if !local}
    <small>Choose the app on the game PC.</small>
  {:else}
    <div class="list">
    {#each apps as app (app.exe)}
      <button type="button" data-exe={app.exe} aria-pressed={target === app.exe}
              class:active={target === app.exe} onclick={() => onpick(app.exe)}>
        <span class="name">{app.exe.replace(/\.exe$/i, '')}</span>
        <span class="detail">{app.playing ? 'playing' : 'quiet'}{app.title ? ` · ${app.title}` : ''}</span>
      </button>
    {/each}
    {#if loaded && !apps.length}
      <small>No app is using audio. Start playing something, and it appears here.</small>
    {/if}
    </div>
    <button type="button" data-exe="*" aria-pressed={target === '*'}
            class:active={target === '*'} onclick={() => onpick('*')}>
      <span class="name">All PC audio except the game</span>
      <span class="detail">includes notifications and voice chat</span>
    </button>
  {/if}
</div>

<style>
  .picker {
    display: flex;
    flex-direction: column;
    gap: 6px;
    width: min(360px, calc(100vw - 32px));
    margin: 0 auto;
  }
  .picker > * { flex-shrink: 0; }
  .list { display: flex; flex-direction: column; gap: 6px; max-height: 22vh; overflow-y: auto; }
  .list > * { flex-shrink: 0; }
  button {
    display: flex;
    flex-direction: column;
    align-items: flex-start;
    gap: 2px;
    padding: 8px 12px;
    font: inherit;
    text-align: left;
    color: var(--text-primary);
    background: var(--surface-2);
    border: 1px solid var(--border);
    border-radius: 8px;
    cursor: pointer;
  }
  button.active { border-color: var(--accent); box-shadow: inset 3px 0 0 var(--accent); }
  .name { font-size: 13px; font-weight: 600; }
  .detail {
    max-width: 100%;
    overflow: hidden;
    white-space: nowrap;
    text-overflow: ellipsis;
    font-size: 11px;
    color: var(--text-secondary);
  }
  small { color: var(--text-secondary); font-size: 12px; text-align: center; }
</style>
