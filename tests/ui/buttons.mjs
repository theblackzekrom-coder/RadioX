// Clicks every top-level button on the dashboard with a real mouse click. Fails if
// the click throws, logs a console error, or if the gear button does not open the
// original full options panel (the regression that started this test).
//
//   node tests/ui/buttons.mjs <output-folder>

import { join } from 'node:path';
import { check, run, sleep, out, startProbe, openBrowser } from './harness.mjs';

await run(async () => {
  const probe = await startProbe({ port: 8197, modDir: join(out, 'mod-buttons') });
  const page = await openBrowser(9347);
  try {
    await page.desktop();
    await page.go(probe.base + '/', 3500);
    // Record console.error and unhandled rejections.
    await page.js(`window.__errs = []; const e = console.error;
      console.error = (...a) => { window.__errs.push(a.join(' ')); e(...a); };
      addEventListener('unhandledrejection', (ev) => window.__errs.push('rejection ' + ev.reason));
      addEventListener('error', (ev) => window.__errs.push('error ' + ev.message)); true`);
    const errs = () => page.js(`window.__errs.join(' | ')`);

    check(await page.js(`document.title.length > 0 && !!document.querySelector('main, #app, body > *')`),
      'dashboard page opens');

    // ---- the gear -----------------------------------------------------------
    const gear = `document.querySelector('.options-label')`;
    check(await page.js(`${gear}?.classList.contains('visible') === true`), 'gear button is visible');
    check(await page.clear(gear), 'gear button is on screen and uncovered');
    await page.tap(gear);
    const panel = `document.querySelector('.options-panel')`;
    check(await page.js(`!!${panel}`), 'gear opens the original full options panel');
    check(await page.js(`${panel}?.querySelectorAll('button, select, input').length > 3`),
      'the options panel has its controls');
    await page.shot('buttons-options.png');
    // The new menu-playback choice: keep playing is the default.
    check(await page.js(`!!${panel}?.querySelector('.segmented button.active')`),
      'a menu playback choice is selected');
    await page.js(`document.querySelector('.options-panel button[aria-label="close"], .options-panel .options-close, .options-panel button:last-of-type')?.click(); true`);
    await sleep(500);


    // ---- the gear with each side panel open, on desktop and phone ---------------
    for (const [name, toggle] of [['Car Audio', '.rattle-toggle'], ['HUD', '.hud-toggle'],
      ['Safety', '.safety-toggle']]) {
      for (const size of ['desktop', 'phone']) {
        await (size === 'phone' ? page.phone(390, 760) : page.desktop());
        await page.go(probe.base + '/', 2200);
        await page.tap(`document.querySelector('${toggle}')`, size === 'phone');
        const reachable = await page.clear(gear);
        check(reachable, `gear stays uncovered with the ${name} panel open (${size})`);
        if (reachable) {
          await page.tap(gear, size === 'phone');
          check(await page.js(`!!${panel}`), `gear opens the options with ${name} open (${size})`);
        }
      }
    }
    await page.desktop();
    await page.go(probe.base + '/', 2200);
    // ---- every top-level button ----------------------------------------------
    // Reload between clicks so one panel never hides the next button.
    const count = await page.js(`document.querySelectorAll('button').length`);
    check(count > 5, `found ${count} buttons`);
    // Buttons that act on the real system or that need a second step.
    const skip = /quit|exit|delete|remove|reset|restore|install/i;
    let clicked = 0;
    for (let i = 0; i < count; i++) {
      await page.go(probe.base + '/', 1800);
      await page.js(`window.__errs = []; const e = console.error;
        console.error = (...a) => { window.__errs.push(a.join(' ')); e(...a); };
        addEventListener('unhandledrejection', (ev) => window.__errs.push('rejection ' + ev.reason));
        addEventListener('error', (ev) => window.__errs.push('error ' + ev.message)); true`);
      const info = await page.js(`(() => { const b = [...document.querySelectorAll('button')][${i}];
        if (!b) return null; const r = b.getBoundingClientRect(); const v = getComputedStyle(b);
        return { label: (b.getAttribute('aria-label') || b.innerText || b.className || '').trim().slice(0, 40),
          visible: r.width > 0 && r.height > 0 && v.visibility !== 'hidden' && v.display !== 'none',
          disabled: b.disabled || b.getAttribute('aria-disabled') === 'true',
          x: r.x + r.width / 2, y: r.y + r.height / 2,
          top: document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2) === b ||
               b.contains(document.elementFromPoint(r.x + r.width / 2, r.y + r.height / 2)) }; })()`);
      if (!info || !info.visible || info.disabled || skip.test(info.label)) continue;
      if (!info.top) { check(false, `button "${info.label}" is covered by another element`); continue; }
      for (const type of ['mousePressed', 'mouseReleased']) {
        await page.cdp('Input.dispatchMouseEvent', { type, x: info.x, y: info.y, button: 'left', clickCount: 1 });
      }
      await sleep(500);
      clicked++;
      const e = await errs();
      check(e === '' && page.errors.length === 0, `clicking "${info.label}" raises no errors${e ? ': ' + e : ''}`);
    }
    check(clicked >= 3, `clicked ${clicked} buttons`);
  } finally {
    await probe.kill?.();
  }
});
