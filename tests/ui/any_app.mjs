// The "Any app" source against a real program: a test player with a window, a
// very quiet tone and no media session. Checks the app list, capture, the title
// standing in for the track, playback commands, and capturing all PC audio.
// Needs an audio output device.

import { spawn } from 'node:child_process';
import { existsSync, readFileSync, rmSync } from 'node:fs';
import { join } from 'node:path';
import { check, run, sleep, out, root, startProbe, openBrowser, raw } from './harness.mjs';

await run(async () => {
  const exe = join(root, 'bridge', 'bin', 'probe', 'radiox_test_player.exe');
  if (!existsSync(exe)) throw new Error(`build the test tools first: ${exe}`);
  const log = join(out, 'player.log');
  rmSync(log, { force: true });
  const player = spawn(exe, [log, '120'], { stdio: 'ignore' });
  const commands = () => (existsSync(log) ? readFileSync(log, 'utf8') : '');

  const probe = await startProbe({ port: 8193, modDir: join(out, 'mod-app'), source: 'app' });
  try {
    const base = probe.base;
    const get = async (path) => (await fetch(base + path)).json();
    const post = (path, body = {}) => fetch(base + path, { method: 'POST',
      headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });
    const state = async () => get('/api/state');
    const waitFor = async (test, seconds = 8) => {
      for (let i = 0; i < seconds * 5; i++) {
        if (await test()) return true;
        await sleep(200);
      }
      return false;
    };

    await sleep(1500);
    let s = await state();
    check(s.activeSource === 'app' && s.app.targetExe === '' && !s.app.capturing,
      'nothing is captured until an app is chosen');
    const { apps } = await get('/api/apps');
    const mine = apps.find((a) => a.exe.toLowerCase() === 'radiox_test_player.exe');
    check(mine?.playing === true && mine.title === 'Test Artist - Song 10',
      'the app list shows the playing program and its window title');

    const page = await openBrowser(9343);
    await page.desktop();
    await page.go(base + '/', 3000);
    const pick = `document.querySelector('[data-exe="radiox_test_player.exe"]')`;
    check(await page.js(`!!${pick}`) &&
      (await page.js(`document.body.innerText`)).includes('All PC audio except the game'),
      'dashboard offers the apps and all PC audio');
    await page.shot('any-app-picker.png');
    await page.tap(pick);
    check(await waitFor(async () => (await state()).app.capturing), 'choosing it starts capture');
    check(await waitFor(async () => (await state()).app.playing), 'audio counts as playing');
    check(await waitFor(async () => (await state()).track.title === 'Test Artist - Song 10'),
      'the window title stands in for the track');
    check((await state()).app.sessionFound === false, 'with no media session at all');
    await sleep(1200);
    await page.shot('any-app-playing.png');

    await page.tap(`document.querySelector('[data-action="next"]')`);
    check(await waitFor(() => commands().includes('next track=11')), 'Next reaches the program');
    check(await waitFor(async () => (await state()).track.title.endsWith('Song 11')),
      'and the new title shows');
    await sleep(600);
    await page.tap(`document.querySelector('[data-action="previous"]')`);
    check(await waitFor(() => commands().includes('previous track=10')),
      'Previous reaches the program');
    await sleep(600);
    await post('/api/transport', { action: 'toggle' });
    check(await waitFor(() => commands().includes('pause track=10')), 'Pause reaches the program');
    await sleep(2500);
    check((await state()).app.playing === false, 'silence reads as paused');
    await post('/api/transport', { action: 'toggle' });
    check(await waitFor(() => commands().includes('play track=10')), 'Play reaches the program');
    check(await waitFor(async () => (await state()).app.playing), 'playing again');
    check((commands().match(/^next /gm) ?? []).length === 1, 'one tap sends one command');

    const change = `document.querySelector('[data-action="change-app"]')`;
    check(await page.clear(change) &&
      await page.clear(`document.querySelectorAll('.external-settings')[1]`) &&
      await page.js(`(() => { const [a, b] = [...document.querySelectorAll('.external-settings')]
        .map((e) => e.getBoundingClientRect()); return a.right <= b.left || a.bottom <= b.top; })()`),
      'Change app and App settings do not overlap');
    await page.tap(change);
    check(await page.clear(`document.querySelector('[data-exe="*"]')`),
      'All PC audio is on screen without scrolling the list');
    await page.tap(`document.querySelector('[data-exe="*"]')`);
    check(await waitFor(async () => {
      const now = await state();
      return now.app.targetExe === '*' && now.app.capturing;
    }), 'all PC audio: capture starts');
    check(await waitFor(async () => (await state()).app.playing), 'all PC audio: hears the player');

    check((await post('/api/source/app/config', { targetExe: 'forzahorizon5.exe' })).status === 400,
      'the game itself cannot be chosen');
    check((await post('/api/source/tidal/config', { targetExe: '*' })).status === 400,
      'only Any app accepts all PC audio');
    check((await raw(base + '/api/apps', { headers: { Host: 'evil.example' } })).status === 403,
      'the app list is refused under a foreign host name');

    await page.phone();
    await page.go(base + '/', 2500);
    await page.tap(`document.querySelector('[data-action="change-app"]')`, true);
    check(await page.js(`(() => { const p = document.querySelector('.picker').getBoundingClientRect();
      return p.left >= 0 && p.right <= innerWidth; })()`) === true, 'picker fits a phone');
    await page.shot('any-app-phone.png');
    check(page.errors.length === 0, 'no page errors ' + page.errors.join(' | '));
  } finally {
    player.kill();
  }
});
