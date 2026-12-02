// The Car Audio panel: rattle settings, screen shake opt-in, camera mix and the
// Data Out diagnostic (fed with real UDP packets).
import { join } from 'node:path';
import { createSocket } from 'node:dgram';
import { check, run, sleep, out, startProbe, openBrowser } from './harness.mjs';

await run(async () => {
  const probe = await startProbe({ port: 8192, modDir: join(out, 'mod-car'),
    extra: ['--dataout', '5391'] });
  const base = probe.base;
  const page = await openBrowser(9342);
  const { cdp, js, shot, errors } = page;
  const api = async () => (await fetch(base + '/api/rattle')).json();

  await cdp('Emulation.setDeviceMetricsOverride', { width: 1280, height: 900, deviceScaleFactor: 1, mobile: false });
  await cdp('Page.navigate', { url: base + '/' });
  await sleep(2500);
  check(await js(`!!document.querySelector('.rattle-toggle')`), 'Car Audio button shown');
  await shot('ui-closed.png');
  await js(`document.querySelector('.rattle-toggle').click()`);
  await sleep(600);
  check(await js(`document.querySelectorAll('.rattle-panel li').length`) === 8, 'eight emitters listed');

  let first = await api();
  check(first.enabled === true && first.deadening === 45 && first.shake === false,
    'defaults: rattle on and moderate, screen shake off (experimental)');
  await js(`document.querySelector('.rattle-panel .switch input').click()`);
  await sleep(500);
  check((await api()).enabled === false, 'enable switch reaches the mod');
  await js(`document.querySelector('.rattle-panel .switch input').click()`);
  await sleep(500);
  check((await api()).enabled === true, 'and back on');
  await js(`document.querySelector('.rattle-panel [data-key="shake"]').click()`);
  await sleep(500);
  check((await api()).shake === true, 'screen shake can be switched on');
  await js(`document.querySelector('.rattle-panel [data-key="shake"]').click()`);
  await sleep(500);
  check((await api()).shake === false, 'and off');
  await js(`(() => { const r = document.querySelector('.rattle-panel input[type=range]');
    r.value = 40; r.dispatchEvent(new Event('input', {bubbles:true})); r.dispatchEvent(new Event('change', {bubbles:true})); })()`);
  await sleep(500);
  check((await api()).deadening === 40, 'deadening slider saves');
  const panel = () => js(`document.querySelector('.rattle-panel').innerText`);
  const segment = (i) => js(`[...document.querySelector('.segments').querySelectorAll('button')][${i}].click()`);
  check(await js(`document.querySelector('.segments').querySelectorAll('button').length`) === 3 &&
    (await api()).cameraMode === 'auto', 'camera defaults to Auto, with manual choices');
  check((await panel()).includes('Tracking: Chase (far) (exterior mix)'), 'tracked camera shown');
  await segment(1);
  await sleep(500);
  let s0 = await api();
  check(s0.cameraMode === 'interior' && s0.camera === 'interior', 'manual interior overrides');
  check((await panel()).includes('Manual override'), 'override explained');
  await segment(2);
  await sleep(500);
  check((await api()).camera === 'exterior', 'manual exterior saves');
  await segment(0);
  await sleep(300);
  check((await api()).cameraMode === 'auto', 'back to Auto');

  // ---- Data Out: real UDP packets into the mod's listener -------------------
  const warning = 'No Data Out packets \u2014 check in-game settings (127.0.0.1:5391)';
  check((await panel()).includes(warning), 'warning shown before any packet');
  // ---- the setup card ----------------------------------------------------------
  const card = () => js(`document.querySelector('[data-key="dataout-setup"]')?.innerText ?? ''`);
  const cardText = await card();
  check(cardText.includes('Data Out On') && cardText.includes('127.0.0.1') &&
    cardText.includes('5391') && cardText.includes('Settings > HUD and Gameplay') &&
    cardText.includes('Car Dash'), 'setup card lists every step with the port');
  check(cardText.includes('while you are driving'), 'and says packets only flow while driving');
  check(!(await js(`!!document.querySelector('[data-key="setup-unreadable"]')`)),
    'no unreadable-data message before any datagram');
  const udp = createSocket('udp4');
  // Datagrams too short to read: the card names the length.
  for (let i = 0; i < 6; i++) udp.send(Buffer.alloc(100), 5391, '127.0.0.1');
  await sleep(900);
  check((await js(`document.querySelector('[data-key="setup-unreadable"]')?.innerText ?? ''`)).includes('100 bytes'),
    'unreadable datagrams: the card shows the packet length (100 bytes)');
  let feed;
  const drive = (ordinal, raceOn = 1, carClass = 1, cylinders = 8) => {
    clearInterval(feed);
    const packet = Buffer.alloc(324);
    packet.writeInt32LE(raceOn, 0);
    packet.writeInt32LE(ordinal, 212);
    packet.writeInt32LE(carClass, 216);
    packet.writeInt32LE(cylinders, 228);
    feed = setInterval(() => udp.send(packet, 5391, '127.0.0.1'), 16);
  };
  drive(247);
  await sleep(1800);
  s0 = await api();
  check(s0.dataOut.packetsPerSecond > 20 && !s0.dataOut.stale,
    `packets counted (${s0.dataOut.packetsPerSecond}/s)`);
  check(s0.dataOut.lastCarId === 247, 'last car ID reported');
  check(s0.car.name === '1969 Toyota 2000GT' && s0.car.basis === 'table', 'car looked up');
  check(s0.tracking.gate === 'open', 'camera presses accepted while driving');
  let seenText = await panel();
  check(seenText.includes('1969 Toyota 2000GT') && seenText.includes('Rare Classics'),
    'car name and type on the panel');
  check(!seenText.includes(warning), 'warning cleared');
  check(!(await card()), 'setup card disappears once packets arrive');
  const connected = await js(`document.querySelector('[data-key="dataout-connected"]')?.innerText ?? ''`);
  check(connected.includes('1969 Toyota 2000GT') && connected.includes('Rare Classics') &&
    connected.includes('1969') && connected.includes('Cabin profile: Classic / muscle'),
    'connected line shows car, type, year and the cabin profile');
  check(s0.cabin.profile === 'classic' && s0.cabin.auto === true, 'cabin profile chosen without any configuration');
  check(await js(`document.querySelector('.last-car').textContent`) === '247' &&
    Number(await js(`document.querySelector('.pps').textContent`)) > 20, 'diagnostic values shown');
  await shot('ui-car.png');

  await js(`(() => { const r = document.querySelector('.car-name').parentElement.querySelector('input[type=range]');
    r.value = 25; r.dispatchEvent(new Event('input', {bubbles:true})); r.dispatchEvent(new Event('change', {bubbles:true})); })()`);
  await sleep(500);
  s0 = await api();
  check(s0.car.looseness === 25 && s0.car.basis === 'saved', 'saved looseness overrides the table');
  await js(`document.querySelector('.rattle-panel .link').click()`);
  await sleep(500);
  check((await api()).car.basis === 'table', 'Automatic returns to the table value');

  // ---- controller haptics and cabin controls ---------------------------------------
  const click = (sel) => js(`document.querySelector('${sel}').click()`);
  const range = (sel, value) => js(`(() => { const r = document.querySelector('${sel}'); r.value = ${value};
    r.dispatchEvent(new Event('input', {bubbles:true})); r.dispatchEvent(new Event('change', {bubbles:true})); })()`);
  s0 = await api();
  check(s0.hapticsSettings.enabled === true && s0.hapticsSettings.offInMenus === true &&
    s0.hapticsSettings.intensity === 100, 'haptics default on, off in menus, intensity 100');
  await click('[data-key="haptics-enabled"]');
  await sleep(400);
  check((await api()).hapticsSettings.enabled === false, 'haptics switch reaches the mod');
  await click('[data-key="haptics-enabled"]');
  await range('[data-key="haptics-intensity"]', 140);
  await range('[data-key="haptics-balance"]', 70);
  await range('[data-key="haptics-priority"]', 40);
  await click('[data-key="haptics-mode-kicks"]');
  await click('[data-key="haptics-menus"]');
  await sleep(700);
  s0 = await api();
  check(s0.hapticsSettings.intensity === 140 && s0.hapticsSettings.balance === 70 &&
    s0.hapticsSettings.gamePriority === 40 && s0.hapticsSettings.mode === 'kicks' &&
    s0.hapticsSettings.offInMenus === false && s0.hapticsSettings.enabled === true,
    'intensity, balance, priority, kicks only and menus all save');
  await click('[data-key="haptics-mode-all"]');
  await click('[data-key="haptics-menus"]');
  await range('[data-key="haptics-intensity"]', 100);
  await click('[data-key="haptics-test"]');
  await sleep(600);
  check((await api()).haptics.feelTest === true, 'Feel test button starts the 10 s test');
  check((await js(`document.querySelector('[data-key="haptics"]').innerText`)).includes('battery'),
    'battery note for wireless controllers is shown');
  await shot('ui-haptics.png');
  await js(`document.querySelector('[data-key="cabin-output"]').value = 'headphones';
    document.querySelector('[data-key="cabin-output"]').dispatchEvent(new Event('change', {bubbles:true}))`);
  await click('[data-key="cabin-aftermarket"]');
  await sleep(500);
  s0 = await api();
  check(s0.cabin.output === 'headphones' && s0.cabin.aftermarket === true, 'output preset and aftermarket save');
  await js(`document.querySelector('[data-key="cabin-profile"]').value = 'convertible';
    document.querySelector('[data-key="cabin-profile"]').dispatchEvent(new Event('change', {bubbles:true}))`);
  await sleep(500);
  s0 = await api();
  check(s0.cabin.profile === 'convertible' && s0.cabin.auto === false, 'cabin profile override per car');
  await js(`document.querySelector('[data-key="cabin-profile"]').value = 'auto';
    document.querySelector('[data-key="cabin-profile"]').dispatchEvent(new Event('change', {bubbles:true}))`);
  await js(`document.querySelector('[data-key="cabin-output"]').value = 'tv';
    document.querySelector('[data-key="cabin-output"]').dispatchEvent(new Event('change', {bubbles:true}))`);
  await click('[data-key="cabin-aftermarket"]');
  await range('[data-key="rattle-level-slider"]', 0);
  await sleep(600);
  s0 = await api();
  check(s0.rattleLevelDb === 0 && s0.cabin.output === 'tv' && s0.cabin.aftermarket === false &&
    s0.cabin.auto === true, 'rattle level in dB saves and presets return to defaults');
  await range('[data-key="rattle-level-slider"]', 6);
  await sleep(400);
  check((await panel()).includes('Screen shake (experimental)'), 'screen shake is labelled experimental');
  check((await panel()).includes('Cabin profile: Classic / muscle'), 'chosen cabin profile is shown');

  drive(999999);
  await sleep(700);
  s0 = await api();
  check(s0.car.basis === 'fallback' && s0.car.looseness === 135, 'unknown car uses the fallback');
  check((await panel()).includes('Car #999999'), 'unknown car shown by ID');
  drive(0, 0);
  await sleep(700);
  s0 = await api();
  check(s0.tracking.gate === 'notDriving' && s0.dataOut.lastCarId === 999999,
    'menu packets: presses ignored, last car kept');
  clearInterval(feed);
  await sleep(1500);
  check(!(await panel()).includes(warning), 'no warning after 1.5 s of silence');
  await sleep(2200);
  check((await panel()).includes(warning), 'warning returns after 3 s of silence');
  await shot('ui-warning.png');
  drive(247);
  await sleep(600);
  clearInterval(feed);
  udp.close();

  const options = await (await fetch(base + '/api/options')).json();
  check(options.cameraKey === 'Tab' && options.cameraButton === 'RB' &&
    options.cameraResyncKey === 'F9', 'camera bindings in options.json');
  const saved = await (await fetch(base + '/api/options', { method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ ...options, cameraKey: 'Q' }) })).json();
  check(saved.cameraKey === 'Tab', 'bindings cannot be changed over the network');
  await js(`document.querySelectorAll('.rattle-panel .mute')[7].click()`);
  await sleep(500);
  check((await api()).emitters[7].muted === true, 'per-emitter mute saves');
  await js(`(() => { const r = document.querySelectorAll('.rattle-panel li input[type=range]')[1];
    r.value = 150; r.dispatchEvent(new Event('input', {bubbles:true})); r.dispatchEvent(new Event('change', {bubbles:true})); })()`);
  await sleep(500);
  check((await api()).emitters[1].level === 150, 'per-emitter level saves');

  await js(`document.querySelector('.rattle-panel .test').click()`);
  let seen = 0, testing = false, captured = false;
  for (let i = 0; i < 45; i++) {
    await sleep(200);
    const s = await api();
    testing ||= s.testing;
    seen = Math.max(seen, s.emitters.filter((e) => e.activity > 0.05).length);
    if (!captured && i > 8 && s.emitters.filter((e) => e.activity > 0.2).length >= 2) {
      await sleep(250); await shot('ui-sweep.png'); captured = true;
    }
  }
  check(testing && seen >= 2, `sweep runs and meters move (up to ${seen} at once)`);
  if (!captured) await shot('ui-sweep.png');
  check((await api()).testing === false, 'sweep finishes');

  await cdp('Emulation.setDeviceMetricsOverride', { width: 390, height: 780, deviceScaleFactor: 1, mobile: true });
  await sleep(700);
  await shot('ui-phone.png');
  const bad = await fetch(base + '/api/rattle', { method: 'POST', body: '{"enabled":false}' });
  check(bad.status === 415, 'non-JSON content type rejected');
  check(errors.length === 0, 'no page errors ' + errors.join(' | '));
});
