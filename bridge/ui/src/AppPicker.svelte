<script>
  import { onMount, onDestroy } from 'svelte';

  // What "Any app" plays: Auto, one program, or all PC audio; and the programs
  // Auto prefers. Only the game PC may list or change these.
  let { target = '', favorites = '', onpick = () => {}, onfavorites = () => {} } = $props();

  let apps = $state([]);
  let loaded = $state(false);
  let local = $state(true);
  let editing = $state(false);
  let added = $state('');
  let timer;
  let stopped = false;

  let favoriteList = $derived(favorites.split(',').filter(Boolean));
  const isFavorite = (exe) => favoriteList.some((f) => f.toLowerCase() === exe.toLowerCase());
  const short = (exe) => exe.replace(/\.exe$/i, '');

  function toggleFavorite(exe) {
    onfavorites((isFavorite(exe)
      ? favoriteList.filter((f) => f.toLowerCase() !== exe.toLowerCase())
      : [...favoriteList, exe]).join(','));
  }
  function move(index) {
    const next = [...favoriteList];
    [next[index - 1], next[index]] = [next[index], next[index - 1]];
    onfavorites(next.join(','));
  }
  function addTyped(event) {
    event.preventDefault();
    const exe = added.trim();
    if (exe && !isFavorite(exe)) onfavorites([...favoriteList, exe].join(','));
    added = '';
  }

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

<div class="picker" role="group" aria-label="What Any app plays">
  {#if !local}
    <small>Choose the app on the game PC.</small>
  {:else}
    <button type="button" class="choice" data-exe="auto" aria-pressed={target === 'auto'}
            class:active={target === 'auto'} onclick={() => onpick('auto')}>
      <span class="name">Auto (follow what's playing)</span>
      <span class="detail">Windows media controls; favourites first</span>
    </button>
    <div class="list">
      {#each apps as app (app.exe)}
        <button type="button" class="choice" data-exe={app.exe} aria-pressed={target === app.exe}
                class:active={target === app.exe} onclick={() => onpick(app.exe)}>
          <span class="name">{short(app.exe)}</span>
          <span class="detail">{app.playing ? 'playing' : 'quiet'}{app.title ? ` · ${app.title}` : ''}</span>
        </button>
      {/each}
      {#if loaded && !apps.length}
        <small>No app is using audio. Start playing something, and it appears here.</small>
      {/if}
    </div>
    <button type="button" class="choice" data-exe="*" aria-pressed={target === '*'}
            class:active={target === '*'} onclick={() => onpick('*')}>
      <span class="name">All PC audio except the game</span>
      <span class="detail">includes notifications and voice chat</span>
    </button>
    <button type="button" class="link" data-action="favorites" aria-expanded={editing}
            onclick={() => editing = !editing}>Favourites for Auto ({favoriteList.length})</button>
    {#if editing}
      <ul class="favorites">
        {#each favoriteList as exe, index (exe)}
          <li data-favorite={exe}>
            <span>{short(exe)}</span>
            {#if index > 0}
              <button type="button" aria-label={`Move ${short(exe)} up`} onclick={() => move(index)}>↑</button>
            {/if}
            <button type="button" aria-label={`Remove ${short(exe)}`}
                    onclick={() => toggleFavorite(exe)}>✕</button>
          </li>
        {/each}
      </ul>
      <form onsubmit={addTyped}>
        <input type="text" bind:value={added} placeholder="player.exe" spellcheck="false"
               aria-label="Add a favourite" />
        <button type="submit">Add</button>
      </form>
    {/if}
  {/if}
</div>

<style>
  .picker {
    display: flex;
    flex-direction: column;
    gap: 6px;
    width: min(360px, calc(100vw - 32px));
    max-height: 46vh;
    overflow-y: auto;
    margin: 0 auto;
  }
  .picker > * { flex-shrink: 0; }
  .list { display: flex; flex-direction: column; gap: 6px; max-height: 18vh; overflow-y: auto; }
  .list > * { flex-shrink: 0; }
  button, input {
    font: inherit;
    color: var(--text-primary);
    background: var(--surface-2);
    border: 1px solid var(--border);
    border-radius: 8px;
  }
  button { cursor: pointer; }
  .choice {
    display: flex;
    flex-direction: column;
    align-items: flex-start;
    gap: 2px;
    padding: 7px 12px;
    text-align: left;
  }
  .choice.active { border-color: var(--accent); box-shadow: inset 3px 0 0 var(--accent); }
  .name { font-size: 13px; font-weight: 600; }
  .detail {
    max-width: 100%;
    overflow: hidden;
    white-space: nowrap;
    text-overflow: ellipsis;
    font-size: 11px;
    color: var(--text-secondary);
  }
  .link { background: none; border: 0; color: var(--accent); font-size: 12px; padding: 4px; }
  .favorites { list-style: none; display: flex; flex-direction: column; gap: 4px; font-size: 13px; }
  .favorites li { display: flex; gap: 6px; align-items: center; }
  .favorites span { flex: 1; }
  .favorites button, form button { padding: 3px 9px; }
  form { display: flex; gap: 6px; }
  input { flex: 1; min-width: 0; padding: 5px 8px; font-size: 13px; }
  small { color: var(--text-secondary); font-size: 12px; text-align: center; }
</style>
