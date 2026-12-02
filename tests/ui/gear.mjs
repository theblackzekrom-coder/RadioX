// The settings (gear) button in the state the real mod goes through: the game is
// attached first and only "ready" a few seconds later. Also the dashboard's error
// capture (errors reach radiox.log as "dashboard: ..."), the "panel failed to open"
// message, and the Car Audio diagnostic and calibration controls.
//
//   node tests/ui/gear.mjs <output-folder>

import { readFileSync, existsSync } from 'node:fs';
import { join } from 'node:path';
import { check, run, sleep, out, startProbe, openBrowser } from './harness.mjs';

await run(async () => {
  const modDir = join(out, 'mod-gear');
  const probe = await startProbe({ port: 8198, modDir, extra: ['--game-ready-after', '5'] });
  const page = await openBrowser(9348);
  const log = () => (existsSync(join(modDir, 'logs', 'radiox.log'))
    ? readFileSync(join(modDir, 'logs', 'radiox.log'), 'utf8') : '');
  try {
    await page.desktop();
    await page.go(probe.base + '/', 1500);
    const state = async () => (await fetch(probe.base + '/api/state')).json();
    const early = await state();
    check(early.game.attached === true && early.game.injector_ready === false,
      'the stand-in game is attached but not ready yet, like the real mod just after it attaches');
    const gear = `document.querySelector('.options-label')`;
    check(await page.js(`${gear}?.classList.contains('visible') === false`),
      'the gear is hidden while the game is not ready');
    // Wait for the ready flip, then click the gear with a real mouse click.
    let visible = false;
    for (let i = 0; i < 60 && !visible; i++) {
      await sleep(250);
      visible = await page.js(`${gear}?.classList.contains('visible') === true`);
    }
    check(visible, 'the gear appears once the game is ready');
    check(await page.clear(gear), 'and it is uncovered');
    await page.tap(gear);
    const panel = `document.querySelector('.options-panel')`;
    check(await page.js(`!!${panel}`), 'clicking the gear in the attached state opens the full options');
    check(await page.js(`!!${panel}?.querySelector('[class*="segmented"] button')`), 'with its controls');
    const menu = await page.js(`${panel}?.innerText ?? ''`);
    check(menu.includes('Keep playing') && menu.includes('Pause in menus'),
      'the menu playback choices are Keep playing and Pause in menus');
    check(await page.js(`${panel}?.querySelector('.segmented button.active')?.innerText.includes('Keep playing')`),
      'Keep playing is the selected default');
    await page.shot('gear-open.png');

    // ---- error capture --------------------------------------------------------------
    await page.js(`document.body.insertAdjacentHTML('beforeend',
      '<button data-key="test-control" id="t1" style="position:fixed;left:2px;top:2px;z-index:99">x</button>')`);
    await page.tap(`document.getElementById('t1')`);
    await page.js(`setTimeout(() => { throw new Error('boom from C:\\\\Users\\\\someone\\\\file.js?token=abc'); }, 0); true`);
    await page.js(`Promise.reject(new Error('rejected promise')); true`);
    await sleep(1200);
    const expectedErrors = page.errors.length;   // the two deliberate ones above
    const text = log();
    check(/dashboard: error: .*boom/.test(text), 'a script error reaches radiox.log with the dashboard: prefix');
    check(text.includes('dashboard: unhandledrejection: rejected promise'), 'an unhandled rejection does too');
    check(text.includes('[control: test-control]'), 'with the control that was clicked last');
    check(!text.includes('someone') && !text.includes('token=abc'), 'paths and query strings are removed (no personal data)');
    // ---- a panel that fails to open says so ---------------------------------------------
    await page.go(probe.base + '/', 2200);
    await page.js(`document.body.insertAdjacentHTML('beforeend',
      '<button class="rattle-toggle" id="fake2" style="position:fixed;left:2px;top:80px;z-index:99">fake2</button>')`);
    // The real Car Audio button works; an unwired copy must raise the message.
    await page.tap(`document.getElementById('fake2')`);
    await sleep(1500);
    const banner = await page.js(`document.querySelector('.panel-failed')?.innerText ?? ''`);
    check(banner.includes('failed to open') && banner.includes('debug bundle'),
      'a panel button that opens nothing shows "This panel failed to open..."');
    check(log().includes('dashboard: panel-failed'), 'and the failure is logged');
    // A normal toggle (open, then close) raises nothing.
    await page.go(probe.base + '/', 2500);
    const before = (log().match(/panel-failed/g) || []).length;
    await page.tap(`document.querySelector('.rattle-toggle')`);
    await sleep(500);
    await page.tap(`document.querySelector('.rattle-toggle')`);
    await sleep(1500);
    check((log().match(/panel-failed/g) || []).length === before && !(await page.js(`!!document.querySelector('.panel-failed')`)),
      'opening and closing a real panel raises no false alarm');

    // ---- haptics diagnostic and calibration ------------------------------------------------
    await page.tap(`document.querySelector('.rattle-toggle')`);
    await sleep(800);
    const panelText = () => page.js(`document.querySelector('.rattle-panel')?.innerText ?? ''`);
    const diag = async (key) => page.js(`document.querySelector('[data-key="${key}"]')?.innerText ?? ''`);
    check((await diag('diag-controller')).length > 0, 'the diagnostic shows the controller type and connection');
    check((await diag('diag-path')).includes('Rumble merge') || (await diag('diag-path')).includes('DualSense'),
      'and the active haptics path');
    check((await diag('diag-api')).length > 0 && /^\d+$/.test(await diag('diag-calls')),
      'the game rumble API and calls per second are shown');
    check(/\d\.\d\d, \d\.\d\d/.test(await diag('diag-game')) && /\d\.\d\d, \d\.\d\d/.test(await diag('diag-music')) &&
      /\d\.\d\d, \d\.\d\d/.test(await diag('diag-out')), 'game, music and merged levels are shown');
    const api = async () => (await fetch(probe.base + '/api/rattle')).json();
    let s = await api();
    check(s.controller && typeof s.controller.type === 'string' && s.haptics.path && Array.isArray(s.haptics.out),
      'the API carries the controller and haptics diagnostics');
    check(!(await panelText()).includes('Shift haptics'), 'the timing slider only appears during the Feel test');
    const press = (key) => page.js(`(() => { const e = document.querySelector('[data-key="${key}"]'); e.scrollIntoView(); e.click(); })()`);
    await press('haptics-test');
    await sleep(900);
    check((await api()).haptics.feelTest === true && (await panelText()).includes('Shift haptics'),
      'the Feel test starts and shows the timing slider');
    await page.set(`document.querySelector('[data-key="haptics-offset"]')`, 120);
    await sleep(500);
    s = await api();
    check(s.hapticsSettings.offsetRumbleMs === 120, 'the slider shifts the haptics live and saves it (rumble path, +120 ms)');
    await page.set(`document.querySelector('[data-key="haptics-offset"]')`, -50);
    await sleep(500);
    check((await api()).hapticsSettings.offsetRumbleMs === -50, 'down to -50 ms');
    await page.set(`document.querySelector('[data-key="haptics-offset"]')`, 250);
    await sleep(500);
    check((await api()).hapticsSettings.offsetRumbleMs === 250, 'and up to +250 ms');
    for (let i = 0; i < 3; i++) await press('haptics-tap');
    await sleep(300);
    check((await diag('haptics-tap-status')).includes('3 of 8'), 'Tap along counts the taps (3 of 8)');
    for (let i = 0; i < 5; i++) await press('haptics-tap');
    await sleep(300);
    check((await diag('haptics-tap-status')).length > 0 && !(await diag('haptics-tap-status')).includes('of 8'),
      'after eight taps it reports a result');
    await page.set(`document.querySelector('[data-key="haptics-offset"]')`, 0);
    await sleep(400);
    await press('haptics-stop');
    await sleep(600);
    check((await api()).haptics.feelTest === false, 'the Feel test can be stopped');
    check(page.errors.length === expectedErrors, 'no script errors beyond the two deliberate ones');
    // Rate limit: far more than ten reports in a minute are refused by the mod.
    let refused = 0;
    for (let i = 0; i < 14; i++) {
      const r = await fetch(probe.base + '/api/dashboard/error', { method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ kind: 'error', message: 'flood ' + i }) });
      if (r.status === 429) refused++;
    }
    check(refused >= 5, `the mod rate-limits error reports (${refused} of 14 refused)`);
    const big = await fetch(probe.base + '/api/dashboard/error', { method: 'POST',
      headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ message: 'x'.repeat(5000) }) });
    check([413, 429].includes(big.status), 'an oversized report is refused');

    await page.shot('gear-haptics.png');
  } finally {
    await sleep(100);
  }
});
