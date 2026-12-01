// The top transport buttons and the skip settings, desktop and phone.
import { join } from 'node:path';
import { check, run, sleep, out, startProbe, openBrowser } from './harness.mjs';

await run(async () => {
  const probe = await startProbe({ port: 8190, modDir: join(out, 'mod-transport') });
  const base = probe.base;
  const page = await openBrowser(9340);
  const { js, shot } = page;
  const tap = (selector, touch) => page.tap(selector, touch);
  const get = async (path) => (await fetch(base + path)).json();
  const post = (path, body, type = 'application/json') =>
    fetch(base + path, { method: 'POST', headers: { 'Content-Type': type }, body });
  const track = async () => (await get('/api/state')).track.title;
  const button = (action) => `document.querySelector('[data-action="${action}"]')`;
  const layout = () => js(`['previous','toggle','next'].map((a) => {
    const r = document.querySelector('[data-action="' + a + '"]').getBoundingClientRect();
    return { w: r.width, h: r.height, top: r.top, vh: innerHeight }; })`);
  const allClear = async () => {
    for (const a of ['previous', 'toggle', 'next']) {
      if (!(await page.clear(button(a)))) return false;
    }
    return true;
  };
  const gear = `document.querySelector('.transport .gear')`;

  await page.desktop();
  await page.go(base + '/', 3000);

  let boxes = await layout();
  check(boxes?.length === 3 && boxes.every((b) => b.w >= 64 && b.h >= 64) && await allClear(),
    'large Prev / Play-Pause / Next, nothing covering them');
  check(boxes.every((b) => b.top < b.vh / 3), 'buttons sit at the top of the page');
  check(await js(`document.querySelectorAll('[aria-label="Next"]').length`) === 1,
    'the old small previous / next row is gone');
  await shot('transport-desktop.png');

  const state = await get('/api/transport');
  check(state.available && state.playing === false, 'starts paused');
  await tap(button('toggle'));
  check((await get('/api/transport')).playing === true, 'Play starts playback');
  check(await js(`${button('toggle')}.getAttribute('aria-label')`) === 'Pause', 'button turns into Pause');

  await tap(button('next'));
  check(await track() === 'Track 11', 'Next advances one track');
  await tap(button('previous'));
  check(await track() === 'Track 10', 'Previous right after Next goes back');
  await sleep(3500);
  await tap(button('previous'));
  check(await track() === 'Track 10', 'Previous after 3 s restarts the same track');
  await tap(button('previous'));
  check(await track() === 'Track 9', 'pressing Previous again goes back');
  await js(`(async () => { const b = ${button('next')}; b.click(); b.click(); b.click(); })()`);
  await sleep(700);
  check(await track() === 'Track 10', 'three taps within 400 ms skip once');

  // The older per-source routes follow the same rules.
  await sleep(3500);
  await post('/api/source/tidal/previous', '{}');
  check(await track() === 'Track 10', 'old previous route restarts after 3 s too');
  await sleep(600);
  await post('/api/source/tidal/next', '{}');
  await post('/api/source/tidal/next', '{}');
  check(await track() === 'Track 11', 'old next route is debounced too');
  await sleep(600);

  await tap(button('toggle'));
  check((await get('/api/transport')).playing === false, 'Pause pauses');
  await tap(button('next'));
  check(await track() === 'Track 12' && (await get('/api/transport')).playing === false,
    'skipping while paused stays paused');

  // ---- settings -------------------------------------------------------------
  await tap(gear);
  const field = (key) => `document.querySelector('.transport [data-key="${key}"]')`;
  const exists = (key) => js(`!!${field(key)}`);
  const value = (key) => js(`${field(key)}.value`);
  const text = () => js(`document.querySelector('.transport .panel').innerText`);
  const change = (key, v) => page.set(field(key), v);
  const controls = () => get('/api/controls');

  check(await value('padMode') === 'single' && await value('padButton') === 'DPadLeft' &&
    !(await exists('padModifier')), 'default: one button, D-pad Left');
  check((await text()).includes('Hold for half a second'), 'single mode explained');
  check((await text()).includes('Unbind Forza Link') &&
    (await text()).includes('not verified'), 'says to unbind Forza Link, menu path unverified');
  check((await text()).includes('opens Forza Link'), 'warns about the FH5 default action');
  check((await text()).includes('Steam Input') && (await text()).includes('Ctrl+N') &&
    (await text()).includes('Ctrl+B'), 'back paddle tip names the hotkeys');
  check(await value('keyNext') === 'Ctrl+N' && await value('keyPrevious') === 'Ctrl+B' &&
    await value('panicKey') === 'Ctrl+Shift+F12', 'default hotkeys shown');
  check(await js(`${field('mediaKeys')}.checked && ${field('sound')}.checked`) === true,
    'media keys and sound on by default');
  await shot('transport-settings.png');

  await change('padButton', 'RB');
  check((await controls()).padButton === 'DPadLeft' && await value('padButton') === 'DPadLeft' &&
    (await text()).includes('changes the camera'), 'camera button refused and the form restored');
  await change('padButton', 'None');
  check((await controls()).padButton === 'None', 'single button saves');
  check(!(await text()).includes('FH5 also'), 'no warning for no button');
  await change('padButton', 'A');
  check((await text()).includes('is the handbrake'), 'warns for any button with an FH5 action');
  await change('padButton', 'LS');
  check(!(await text()).includes('FH5 also'), 'no warning for a button with no known action');

  await change('padMode', 'chord');
  check((await controls()).padMode === 'chord' && await value('padModifier') === 'RS' &&
    await value('padNext') === 'DPadDown' && await value('padPrevious') === 'DPadLeft',
    'two-button mode defaults to right stick click');
  check((await text()).includes('sounds the horn') && (await text()).includes('activates ANNA'),
    'chord warnings');
  await change('padNext', 'DPadRight');
  check((await controls()).padNext === 'DPadRight' &&
    (await text()).includes('changes the radio station'), 'chord binding saves and warns');
  await change('padNext', 'RS');
  check((await controls()).padNext === 'DPadRight' &&
    (await text()).includes('modifier cannot also be') && await value('padNext') === 'DPadRight',
    'clashing binding refused and the form restored');
  await change('keyNext', 'Ctrl+Period');
  check((await controls()).keyNext === 'Ctrl+N' && await value('keyNext') === 'Ctrl+N',
    'unknown hotkey refused');
  await change('keyNext', 'F7');
  check((await controls()).keyNext === 'F7', 'hotkey saves');
  await change('panicKey', 'None');
  check((await controls()).panicKey === 'Ctrl+Shift+F12' &&
    await value('panicKey') === 'Ctrl+Shift+F12', 'safe mode hotkey cannot be removed');
  await change('panicKey', 'Ctrl+Alt+P');
  check((await controls()).panicKey === 'Ctrl+Alt+P', 'safe mode hotkey saves');
  await change('padMode', 'off');
  check((await controls()).padMode === 'off' && !(await exists('padButton')) &&
    !(await exists('padNext')), 'controller can be switched off');
  await tap(field('mediaKeys'));
  check((await controls()).mediaKeys === false, 'media key toggle saves');
  await change('soundVolume', '70');
  check((await controls()).soundVolume === 70, 'sound volume saves');
  let before = (await controls()).soundsRequested;
  await js(`${button('next')}.click()`);
  await sleep(600);
  check((await controls()).soundsRequested === before + 1, 'skip requests the sound');
  await tap(field('sound'));
  before = (await controls()).soundsRequested;
  await js(`${button('next')}.click()`);
  await sleep(600);
  const saved = await controls();
  check(saved.sound === false && saved.soundsRequested === before, 'sound toggle silences it');

  // An unrelated settings save must not reset the bindings.
  const options = await get('/api/options');
  await post('/api/options', JSON.stringify({ ...options, skipKeyNext: 'Ctrl+N', skipPadMode: 'single' }));
  check((await controls()).keyNext === 'F7' && (await controls()).padMode === 'off',
    'other settings saves keep the bindings');
  await page.cdp('Page.reload');
  await sleep(2500);
  await tap(gear);
  check(await value('padMode') === 'off' && await value('keyNext') === 'F7' &&
    await value('panicKey') === 'Ctrl+Alt+P', 'settings survive a reload');
  await change('padMode', 'single');
  await change('padButton', 'DPadLeft');
  await tap(gear);

  // ---- phone ----------------------------------------------------------------
  await page.phone();
  boxes = await layout();
  check(boxes.every((b) => b.w >= 64) && await allClear(),
    'buttons fit and are tappable on a 360 px phone');
  await shot('transport-phone.png');
  const title = await track();
  await tap(button('next'), true);
  check(await track() !== title, 'touch tap skips');
  await tap(gear, true);
  check(await page.fits(`document.querySelector('.transport .panel')`),
    'settings panel fits the phone screen, uncovered');
  await shot('transport-phone-settings.png');
  await tap(gear, true);
  await js(`document.querySelector('.source-label').click()`);
  await sleep(600);
  check(await page.clear(`[...document.querySelectorAll('.source-menu button')][1]`),
    'source menu still opens above the buttons');

  // ---- API guards -----------------------------------------------------------
  check((await post('/api/transport', '{"action":"next"}', 'text/plain')).status === 415 &&
    (await post('/api/controls', '{"sound":true}', 'text/plain')).status === 415,
    'non-JSON content type rejected');
  check((await post('/api/transport', '{"action":"eject"}')).status === 400, 'unknown action rejected');
  check((await post('/api/controls', '{"sound":"yes"}')).status === 400 &&
    (await post('/api/controls', '{"soundVolume":500}')).status === 400 &&
    (await post('/api/controls', '{"padMode":"double"}')).status === 400, 'bad values rejected');
  check(page.errors.length === 0, 'no page errors ' + page.errors.join(' | '));
});
