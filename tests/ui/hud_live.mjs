// The dashboard's HUD panel (desktop and phone), the live event stream, the
// artwork route and the checks a native client passes.

import { join } from 'node:path';
import http from 'node:http';
import { check, run, sleep, out, startProbe, openBrowser, raw } from './harness.mjs';

// Reads server-sent events into a list until closed.
function listen(url) {
  const events = [];
  let request;
  const ready = new Promise((resolve, reject) => {
    request = http.get(url, { agent: false }, (res) => {
      let buffer = '';
      resolve(res);
      res.setEncoding('utf8');
      res.on('data', (chunk) => {
        buffer += chunk;
        let end;
        while ((end = buffer.indexOf('\n\n')) >= 0) {
          const block = buffer.slice(0, end);
          buffer = buffer.slice(end + 2);
          if (block.startsWith('data: ')) events.push({ at: Date.now(), ...JSON.parse(block.slice(6)) });
        }
      });
    });
    request.on('error', reject);
  });
  return { events, ready, close: () => request.destroy() };
}

await run(async () => {
  const probe = await startProbe({ port: 8194, modDir: join(out, 'mod-hud') });
  const base = probe.base;
  const get = async (path) => (await fetch(base + path)).json();
  const post = (path, body, headers = {}) => raw(base + path, { method: 'POST',
    headers: { 'Content-Type': 'application/json', ...headers }, body: JSON.stringify(body) });

  // ---- live stream -------------------------------------------------------------
  const live = listen(base + '/api/live');
  const response = await live.ready;
  check(response.headers['content-type'].startsWith('text/event-stream'), 'live: event stream');
  await sleep(900);
  let last = live.events.at(-1);
  check(last?.title === 'Track 10' && last.source === 'app' && last.playing === false &&
    last.positionMs === 0 && last.durationMs === 180000 && !!last.version,
    'live: first message describes the track');
  const idle = live.events.length;
  await sleep(2500);
  check(live.events.length === idle, 'live: silent while nothing changes (no polling needed)');
  let before = Date.now();
  await post('/api/transport', { action: 'toggle' });
  await sleep(700);
  last = live.events.at(-1);
  check(last.playing === true && last.at - before < 700, 'live: play pushed at once');
  const playing = live.events.length;
  await sleep(2600);
  check(live.events.length === playing, 'live: position advance alone is not resent');
  await sleep(3000);
  check(live.events.length > playing, 'live: resynchronised every few seconds while playing');
  before = Date.now();
  await post('/api/transport', { action: 'next' });
  await sleep(700);
  last = live.events.at(-1);
  check(last.title === 'Track 11' && last.at - before < 700, 'live: track change pushed');
  check(!('meters' in last), 'live: no meters unless asked');
  live.close();
  const meters = listen(base + '/api/live?meters=1');
  await meters.ready;
  await post('/api/rattle/test', {});
  await sleep(1800);
  check(meters.events.at(-1).meters.length === 8 && meters.events.length > 3 &&
    meters.events.some((e) => e.meters.some((v) => v > 0)), 'live: rattle meters when asked');
  meters.close();
  await sleep(400);
  check((await raw(base + '/api/system')).status === 200, 'closing streams leaves the server fine');
  check((await raw(base + '/api/artwork')).status === 404, 'artwork: 404 when there is none');

  // ---- what a native client sends ----------------------------------------------
  check((await post('/api/transport', { action: 'toggle' })).status === 200,
    'native client: loopback POST without an Origin is accepted');
  check((await post('/api/hud', { mode: 'off' }, { Origin: 'http://evil.example' })).status === 403,
    'browsers on other sites are still refused');
  check((await raw(base + '/api/live', { headers: { Host: 'evil.example' } })).status === 403,
    'live stream refused under a foreign host name');

  // ---- HUD API -----------------------------------------------------------------
  const defaults = await get('/api/hud');
  check(defaults.mode === 'change' && defaults.seconds === 6 &&
    defaults.position === 'speedometer' && defaults.accent === '#ff2a7f', 'HUD defaults');
  for (const bad of [{ mode: 'sometimes' }, { scale: 900 }, { accent: 'pink' },
    { offsetX: 5000 }, { seconds: 1.5 }, { colour: '#000000' }]) {
    check((await post('/api/hud', bad)).status === 400, `refused: ${JSON.stringify(bad)}`);
  }
  check((await raw(base + '/api/hud', { method: 'POST', body: '{}' })).status === 415,
    'HUD changes need JSON');
  check((await post('/api/hud/preview', {})).status === 409, 'preview explains there is no game');
  const options = await get('/api/options');
  await post('/api/options', { ...options, hudMode: 'off', hudScale: 60 });
  check((await get('/api/hud')).mode === 'change', 'other settings saves keep the HUD settings');

  // ---- dashboard ----------------------------------------------------------------
  const page = await openBrowser(9344);
  const { js, shot } = page;
  await page.desktop();
  await page.go(base + '/', 3000);
  const toggle = `document.querySelector('.hud-toggle')`;
  const field = (key) => `document.querySelector('.hud-panel [data-key="${key}"]')`;
  check(await page.clear(toggle) && await page.clear(`document.querySelector('.safety-toggle')`) &&
    await page.clear(`document.querySelector('.discord-link')`), 'corner buttons do not overlap');
  await page.tap(toggle);
  check(await js(`${field('mode')}.value`) === 'change' &&
    await js(`${field('position')}.value`) === 'speedometer', 'panel shows the defaults');
  await shot('hud-panel.png');
  await page.set(field('mode'), 'always');
  check((await get('/api/hud')).mode === 'always' && !(await js(`!!${field('seconds')}`)),
    'mode saves; duration only applies to track changes');
  await page.set(field('position'), 'top-left');
  await page.set(field('scale'), '150');
  await page.set(field('opacity'), '70');
  await page.set(field('offsetX'), '-120');
  await page.set(field('accent'), '#00ff88');
  await page.tap(field('art'));
  const saved = await get('/api/hud');
  check(saved.position === 'top-left' && saved.scale === 150 && saved.opacity === 70 &&
    saved.offsetX === -120 && saved.accent === '#00ff88' && saved.art === false,
    'every setting saves');
  await page.tap(`document.querySelector('[data-action="preview"]')`);
  check((await js(`document.querySelector('.hud-panel').innerText`)).includes('game window'),
    'preview reports why it cannot show');
  check((await js(`document.querySelector('.connect-note') ? 'shown' : 'hidden'`)) === 'hidden',
    'the Spotify note shows only for Spotify');
  await post('/api/source/switch', { source: 'spotify' });
  await sleep(900);
  check((await js(`document.body.innerText`)).includes('no double audio'),
    'Spotify Connect explains it streams directly');
  await shot('spotify-connect.png');
  await js(`document.querySelector('.source-label').click()`);
  await sleep(600);
  const menu = await js(`document.querySelector('.source-menu').innerText`);
  check(menu.includes('Any app') && menu.includes('Spotify Connect') && !menu.includes('Tidal') &&
    !menu.includes('YouTube'), 'source list: Any app and Spotify Connect, no presets');
  await shot('source-menu.png');

  await page.phone();
  await page.go(base + '/', 2500);
  check(await page.clear(toggle), 'phone: HUD button reachable');
  await page.tap(toggle, true);
  check(await page.fits(`document.querySelector('.hud-panel')`), 'phone: HUD panel fits');
  await shot('hud-phone.png');
  check(page.errors.length === 0, 'no page errors ' + page.errors.join(' | '));
});
