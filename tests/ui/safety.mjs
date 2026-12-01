// Version, safe mode, crash detection, LAN access with PIN (desktop and phone)
// and the debug bundle.
import { join } from 'node:path';
import { readFileSync, writeFileSync, rmSync } from 'node:fs';
import { networkInterfaces, userInfo } from 'node:os';
import { check, run, sleep, out, versionInfo, startProbe, stopProbe, openBrowser, raw,
  powershell } from './harness.mjs';

const port = 8191;
const lanIp = Object.values(networkInterfaces()).flat()
  .find((a) => a && a.family === 'IPv4' && !a.internal && !a.address.startsWith('169.254.'))?.address;

await run(async () => {
  const modDir = join(out, 'mod-safety');
  let probe = await startProbe({ port, modDir });
  const base = probe.base;
  const lan = `http://${lanIp}:${port}`;
  const page = await openBrowser(9341);
  const { js, shot } = page;
  const get = async (path) => (await fetch(base + path)).json();
  const post = (url, body, headers = {}) => raw(url, { method: 'POST',
    headers: { 'Content-Type': 'application/json', ...headers }, body });
  const options = () => JSON.parse(readFileSync(join(modDir, 'options.json'), 'utf8'));
  const reachable = async (url) => {
    try { await raw(url + '/api/system'); return true; } catch { return false; }
  };
  const toggle = `document.querySelector('.safety-toggle')`;
  const panel = `document.querySelector('.safety-panel')`;
  const panelText = () => js(`${panel}.innerText`);
  const box = (key) => `document.querySelector('.safety-panel [data-key="${key}"]')`;
  const banner = () => js(`document.querySelector('.safety-banner')?.innerText ?? ''`);

  await page.desktop();
  await page.go(base + '/', 3000);

  // ---- version and layout -----------------------------------------------------
  const system = await get('/api/system');
  check(system.version === versionInfo.version && system.name === versionInfo.name,
    `mod reports ${system.version} from version.json`);
  check(await js(`document.querySelector('.version-label')?.textContent.trim()`) ===
    'v' + versionInfo.version, 'version shown on the dashboard');
  check(system.features.length > 10 && system.features.every((f) => f.ok), 'all features ok');
  check(system.safeMode.active === false && await banner() === '', 'starts out of safe mode');
  check(await page.clear(toggle) && await page.clear(`document.querySelector('.rattle-toggle')`),
    'corner buttons are uncovered');
  check(await page.clear(`document.querySelector('.discord-link')`) &&
    await page.clear(`document.querySelector('.options-label')`),
    'and leave the original corner buttons uncovered');
  await shot('safety-desktop.png');

  // ---- loopback only by default ----------------------------------------------
  check(system.lan.enabled === false && !('pin' in system.lan), 'LAN access off by default');
  if (lanIp) {
    check(!(await reachable(lan)), 'not reachable on the network address while off');
  } else {
    check(false, 'no network adapter found, so LAN checks cannot run');
  }
  check((await raw(base + '/api/system', { headers: { Host: 'evil.example' } })).status === 403,
    'a foreign host name is refused (DNS rebinding)');
  check((await post(base + '/api/transport', '{"action":"next"}',
    { Origin: 'http://evil.example' })).status === 403, 'writes from other websites are refused');
  check((await post(base + '/api/source/switch', '{"source":"vanilla"}',
    { Origin: 'http://evil.example' })).status === 403, 'including the original routes');
  check((await raw(base + '/api/system')).headers['access-control-allow-origin'] === undefined,
    'no CORS header, so other websites cannot read replies');

  // ---- safe mode ---------------------------------------------------------------
  await page.tap(toggle);
  check((await panelText()).includes(versionInfo.version) &&
    (await panelText()).includes('Ctrl+Shift+F12'), 'panel shows version and hotkey');
  await page.tap(box('safeMode'));
  check((await get('/api/system')).safeMode.reason === 'dashboard', 'safe mode switches on');
  let rattle = await get('/api/rattle');
  check(rattle.suppressed === true, 'rattle suppressed');
  await sleep(2200);
  check((await banner()).includes('Safe mode'), 'banner says safe mode');
  check(await page.clear(`document.querySelector('[data-action="next"]')`),
    'banner does not cover the skip buttons');
  await shot('safety-safemode.png');
  await page.tap(toggle);
  await page.tap(`document.querySelector('[data-action="leave-safe-mode"]')`);
  rattle = await get('/api/rattle');
  check((await get('/api/system')).safeMode.active === false && rattle.suppressed === false &&
    rattle.enabled === true, 'banner button leaves safe mode');
  await sleep(2200);
  check(await banner() === '', 'banner gone');

  // ---- LAN access ----------------------------------------------------------------
  await page.tap(toggle);
  await page.tap(box('lan'));
  await sleep(1800);
  const on = await get('/api/system');
  const pin = on.lan.pin;
  check(on.lan.enabled && /^\d{6}$/.test(pin ?? ''), 'turning LAN access on creates a PIN');
  check(options().lanAccess === true && options().lanPin === pin &&
    /^[0-9a-f]{32}$/.test(options().lanToken), 'PIN stored in options.json');
  const api = await get('/api/options');
  check(!('lanPin' in api) && !('lanToken' in api), 'options API leaves the PIN out');
  check((await panelText()).includes(pin) && (await panelText()).includes(`:${port}`) &&
    (await panelText()).includes('not encrypted'), 'local page shows PIN, address and the risk');
  check(on.lan.urls.includes(lan), 'LAN address listed');
  await shot('safety-lan.png');

  if (lanIp) {
    check(await reachable(lan), 'listener restarted on the network without restarting');
    const front = await raw(lan + '/');
    check(front.status === 200 && front.body.includes('Enter the dashboard PIN'),
      'another device gets the PIN page');
    const asset = await raw(lan + '/car-silhouette.webp');
    check(asset.body.includes('Enter the dashboard PIN'), 'dashboard files are withheld');
    for (const path of ['/api/system', '/api/options', '/api/state', '/api/events',
      '/api/debug-bundle']) {
      check((await raw(lan + path)).status === 401, `${path} needs the PIN`);
    }
    check((await post(lan + '/api/transport', '{"action":"next"}')).status === 401,
      'skipping needs the PIN');
    check((await raw(lan + '/api/system', { headers: { Cookie: 'sr_lan=' + '0'.repeat(32) } }))
      .status === 401, 'a made-up cookie is refused');
    const wrong = await post(lan + '/api/lan/login',
      JSON.stringify({ pin: pin === '000000' ? '000001' : '000000' }));
    check(wrong.status === 401 && !wrong.headers['set-cookie'], 'wrong PIN refused');
    const good = await post(lan + '/api/lan/login', JSON.stringify({ pin }));
    const setCookie = good.headers['set-cookie']?.[0] ?? '';
    check(good.status === 200 && /HttpOnly/.test(setCookie) && /SameSite=Strict/.test(setCookie) &&
      /Max-Age=\d{6,}/.test(setCookie), 'right PIN sets a lasting, protected cookie');
    const Cookie = setCookie.split(';')[0];
    const remote = await raw(lan + '/api/system', { headers: { Cookie } });
    const view = JSON.parse(remote.body);
    check(remote.status === 200 && view.local === false && !('pin' in view.lan) &&
      !('urls' in view.lan), 'the phone never sees the PIN');
    check((await raw(lan + '/api/events', { headers: { Cookie } })).status === 200,
      'live updates work with the cookie');
    check((await post(lan + '/api/transport', '{"action":"next"}', { Cookie })).status === 200,
      'skipping works with the cookie');
    check((await post(lan + '/api/lan', '{"enabled":false}', { Cookie })).status === 403,
      'the phone cannot change LAN access');
    check((await raw(lan + '/api/debug-bundle', { headers: { Cookie } })).status === 403,
      'the phone cannot export the debug bundle');
    check((await post(lan + '/api/transport', '{"action":"next"}',
      { Cookie, Origin: 'http://evil.example' })).status === 403,
      'other websites cannot use the phone cookie');

    // The phone itself.
    await page.phone();
    await page.go(lan + '/', 1500);
    check(await js(`!!document.getElementById('pin')`) &&
      await page.clear(`document.querySelector('#login button')`), 'phone: PIN page');
    await shot('safety-phone-pin.png');
    await js(`document.getElementById('pin').value = ${JSON.stringify(pin)}`);
    await page.tap(`document.querySelector('#login button')`, true);
    await sleep(2500);
    check(await js(`!!document.querySelector('[data-action="next"]')`), 'phone: dashboard after PIN');
    const before = (await get('/api/state')).track.title;
    await page.tap(`document.querySelector('[data-action="next"]')`, true);
    check((await get('/api/state')).track.title !== before, 'phone: skip works');
    await page.go(lan + '/', 2500);
    check(await js(`!!document.querySelector('[data-action="next"]')`), 'phone: remembered on reload');
    await page.tap(toggle, true);
    check(await js(`${box('lan')}.disabled`) === true && !(await panelText()).includes(pin) &&
      !(await js(`!!document.querySelector('[data-action="export"]')`)),
      'phone: LAN switch locked, no PIN, no export');
    check(await page.fits(panel), 'phone: safety panel fits and is uncovered');
    await shot('safety-phone.png');
    await page.tap(toggle, true);
    await page.tap(`document.querySelector('.rattle-toggle')`, true);
    check(await page.fits(`document.querySelector('.rattle-panel')`), 'phone: Car Audio fits');

    // Guessing is slowed. Done last: it locks the PIN for a minute.
    const statuses = [];
    for (let i = 0; i < 7; i++) {
      statuses.push((await post(lan + '/api/lan/login', '{"pin":"999999x"}')).status);
    }
    check(statuses.slice(0, 5).every((s) => s === 401) && statuses[6] === 429,
      'repeated wrong PINs are locked out');
  }

  // Turning it off closes the network listener again.
  await page.desktop();
  await page.go(base + '/', 2500);
  await page.tap(toggle);
  await page.tap(box('lan'));
  await sleep(1800);
  check((await get('/api/system')).lan.enabled === false, 'LAN access switches off');
  if (lanIp) check(!(await reachable(lan)), 'network address closed again');
  await page.tap(box('lan'));
  await sleep(1800);
  check((await get('/api/system')).lan.pin === pin, 'the PIN is generated once');

  // ---- debug bundle ------------------------------------------------------------
  check(await page.clear(`document.querySelector('[data-action="export"]')`), 'export button');
  const bundle = await raw(base + '/api/debug-bundle');
  check(bundle.status === 200 && /attachment; filename="radio-debug-/.test(
    bundle.headers['content-disposition']), 'bundle downloads as a zip');
  const zip = join(out, 'debug-bundle.zip');
  const unpacked = join(out, 'debug-bundle');
  rmSync(unpacked, { recursive: true, force: true });
  writeFileSync(zip, bundle.body);
  powershell(`Expand-Archive -LiteralPath '${zip}' -DestinationPath '${unpacked}'`);
  const file = (name) => readFileSync(join(unpacked, name), 'utf8');
  check(file('info.txt').includes(versionInfo.version) && file('info.txt').includes('features:'),
    'bundle: version information (opens with Windows)');
  check(file('logs/spotify-radio.log').includes(versionInfo.version), 'bundle: log with version header');
  check(file('options.json').includes('"lanPin":"(redacted)"') &&
    file('options.json').includes('"lanToken":"(redacted)"'), 'bundle: PIN redacted');
  const all = ['info.txt', 'options.json', 'logs/spotify-radio.log'].map(file).join('\n');
  check(!all.includes(pin) && !all.includes(options().lanToken), 'bundle: no PIN or token anywhere');
  const user = userInfo().username.toLowerCase();
  check(!all.toLowerCase().includes(`users\\${user}`) && !all.toLowerCase().includes(`users/${user}`),
    'bundle: user folder blanked');
  check(page.errors.length === 0, 'no page errors ' + page.errors.join(' | '));

  // ---- crash detection ------------------------------------------------------------
  await stopProbe(probe);  // killed: the session never ends cleanly
  probe = await startProbe({ port, modDir, keep: true });
  const after = await get('/api/system');
  check(after.safeMode.active && after.safeMode.reason === 'crash',
    'after a killed session the mod starts in safe mode');
  check(after.lan.enabled && after.lan.pin === pin, 'settings and PIN survive a restart');
  check((await get('/api/rattle')).suppressed === true, 'rattle off after a crash');
  await page.go(base + '/', 3000);
  check((await banner()).includes('did not end cleanly'), 'dashboard says why');
  await shot('safety-crash.png');
  await stopProbe(probe);

  probe = await startProbe({ port, modDir, keep: true, seconds: 4 });
  await probe.exited;  // ends by itself
  probe = await startProbe({ port, modDir, keep: true });
  check((await get('/api/system')).safeMode.active === false,
    'after a clean exit it starts normally');
});
